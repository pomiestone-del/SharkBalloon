

// =====================================================================
//  Shark motion control
//
//  Tail motor  D3 -> IN1, D5 -> IN2 (OUT1/OUT2)  swings back and forth => swim / turn
//  Body motor  D6 -> IN3, D9 -> IN4 (OUT3/OUT4)  shifts weight forward/back => head down / head up
//
//  Serial (115200), single-letter commands:
//    w = swim forward   a = turn left   d = turn right   x = stop swimming
//    s or space = emergency stop (tail and body motors stop immediately)
//    j = head down one step   u = head up one step   0 = weight back to center
//    + / - = tail power up / down
//    ? = print state   i = show Wi-Fi status and IP   #P200 + Enter = set a parameter
//  You can also call demo() in loop() to run a preset sequence.
//
//  Wi-Fi (Nano 33 IoT): after joining WIFI_SSID the IP is printed on serial; control via:
//    http://<IP>/cmd?c=w        send one or more command letters (same as above)
//    http://<IP>/set?k=P&v=200  set a parameter
//    http://<IP>/state          read state
//    UDP port 4210: channel used by shark_gamepad.py (more reliable)
//  Under remote control, if nothing arrives for WEB_FAILSAFE_MS (page closed / link lost), swimming stops.
// =====================================================================

#include <WiFiNINA.h>
#include "wifi_secrets.h"   // defines SECRET_SSID / SECRET_PASS; gitignored

void printWifi();

// ---------- Wi-Fi (same network as the XIAO camera) ----------
const char* WIFI_SSID = SECRET_SSID;   // set in wifi_secrets.h (not committed)
const char* WIFI_PASS = SECRET_PASS;
const unsigned long WEB_FAILSAFE_MS = 1500;

// ---------- Pins ----------
const int TAIL_A = 3;   // IN1
const int TAIL_B = 5;   // IN2
const int BODY_A = 6;   // IN3
const int BODY_B = 9;   // IN4

// ---------- Tail parameters (swim / turn) ----------
int TAIL_POWER   = 200;   // power 0-255
int PUSH_MS      = 120;   // drive time per tail stroke
int REST_MS      = 400;   // pause after each stroke (smaller = faster swinging)
int TURN_PUSH_MS   = 100; // turning: drive time from center out to "far left/right"
int TURN_SWING_MS  = 70;  // turning: drive time from "far left" back to "slightly left" (bigger = bigger later swings; must be < TURN_PUSH_MS)
int TURN_OUT_EXTRA_MS = 30; // extra time when pushing from "slightly left" back to "far left": makes up for start-up loss so every swing reaches far left
int TURN_REST_MS   = 200;// pause after each swing while turning
bool SWAP_LEFT_RIGHT = false;  // set to true if left and right are swapped

// ---------- Body parameters (head up / down) ----------
int BODY_POWER   = 80;    // power 0-255 (lowered from 120 to reduce brownouts)
int PITCH_STEP_MS = 200;  // how long the motor runs per "step" (shortened from 300)
int PITCH_MAX_STEPS = 3;  // max steps forward/back, so it doesn't hit the end
bool SWAP_UP_DOWN = false;     // set to true if head up and head down are swapped

// =====================================================================
//  Low level: motor drive
// =====================================================================
// dir: 1 = forward, -1 = reverse, 0 = stop
void driveMotor(int pinA, int pinB, int dir, int power) {
  if (dir > 0)      { analogWrite(pinA, power); analogWrite(pinB, 0); }
  else if (dir < 0) { analogWrite(pinA, 0);     analogWrite(pinB, power); }
  else              { analogWrite(pinA, 0);     analogWrite(pinB, 0); }
}

// ---------- Soft start ----------
// When a motor turns on, power ramps from 0 to target over SOFT_START_MS ms to cut the start-up current spike
// (the spike drops the voltage / disturbs ground and makes the Nano reset). Stop and reverse cut power first, then ramp up again.
// 0 = soft start off. Adjust with #A<ms> over serial / network.
int SOFT_START_MS = 25;

const int MOTOR_PIN_A[2] = {TAIL_A, BODY_A};
const int MOTOR_PIN_B[2] = {TAIL_B, BODY_B};
int motorTarget[2]  = {0, 0};   // -255..255
int motorCurrent[2] = {0, 0};
unsigned long lastRampMs = 0;

void writeMotor(int m, int v) {
  driveMotor(MOTOR_PIN_A[m], MOTOR_PIN_B[m], (v > 0) - (v < 0), abs(v));
}

void setMotor(int m, int v) {
  motorTarget[m] = v;
  // stop or reverse: cut power immediately (stopping causes no surge), then ramp up from 0
  if (v == 0 || (long)v * motorCurrent[m] < 0) motorCurrent[m] = 0;
  if (SOFT_START_MS <= 0) motorCurrent[m] = v;
  writeMotor(m, motorCurrent[m]);
}

void updateRamps() {
  unsigned long now = millis();
  if (now == lastRampMs) return;
  unsigned long dt = now - lastRampMs;
  lastRampMs = now;
  int step = (SOFT_START_MS > 0) ? max(1, (int)(255UL * dt / SOFT_START_MS)) : 255;
  for (int m = 0; m < 2; m++) {
    int d = motorTarget[m] - motorCurrent[m];
    if (d == 0) continue;
    motorCurrent[m] += constrain(d, -step, step);
    writeMotor(m, motorCurrent[m]);
  }
}

void tail(int dir) { setMotor(0, dir * TAIL_POWER); }
void body(int dir) { setMotor(1, dir * BODY_POWER); }

// =====================================================================
//  Tail: non-blocking state machine (so serial commands and pitch still work while swinging)
// =====================================================================
enum SwimMode { SWIM_STOP, SWIM_FORWARD, SWIM_LEFT, SWIM_RIGHT };
SwimMode swimMode = SWIM_STOP;

// One tail cycle has 4 phases:
//   forward: push one side -> pause -> push other side -> pause
//   turning: first swing from center to "far left", then far left -> slightly left -> far left -> ... never back to center
//            (to slightly left = push back for TURN_SWING_MS, to far left = push out again)
//   On a mode change or x, the tail first returns to center, then starts the new mode.
//
// tailPos estimates how far the tail is off center, in powered ms: + is the forward side, - is the reverse side.
int tailPhase = 0;
unsigned long tailPhaseStart = 0;
long tailPos = 0;
int  tailDir = 0;            // which way the motor is pushing in this phase
SwimMode pendingMode = SWIM_STOP;   // mode to switch to after recentering
const int PHASE_RECENTER = 4;       // special phase: return to center

bool isTurning() { return swimMode == SWIM_LEFT || swimMode == SWIM_RIGHT; }

// side to turn toward (forward or reverse); the first forward stroke is always forward
int sideDir() {
  if (!isTurning()) return 1;
  bool left = (swimMode == SWIM_LEFT);
  if (SWAP_LEFT_RIGHT) left = !left;
  return left ? 1 : -1;
}

unsigned long tailPhaseDuration(int phase) {
  if (phase == PHASE_RECENTER) return labs(tailPos);
  if (isTurning()) {
    if (phase == 0) {
      // push out to "far left": first time from center uses TURN_PUSH_MS; afterwards TURN_SWING_MS + start-up compensation
      if (tailPos == 0) return TURN_PUSH_MS;
      return TURN_SWING_MS + TURN_OUT_EXTRA_MS;
    }
    if (phase == 2) return TURN_SWING_MS;   // pull back to "slightly left"
    return TURN_REST_MS;
  }
  return (phase == 0 || phase == 2) ? PUSH_MS : REST_MS;
}

void applyTailPhase() {
  if (tailPhase == PHASE_RECENTER) tailDir = (tailPos > 0) ? -1 : 1;
  else if (tailPhase == 0)         tailDir = sideDir();
  else if (tailPhase == 2)         tailDir = -sideDir();
  else                             tailDir = 0;
  tail(tailDir);
}

// add the time pushed in this phase to tailPos (an interrupted half phase counts too)
void accountTailPush() {
  if (tailDir != 0) tailPos += tailDir * (long)(millis() - tailPhaseStart);
  // the extra compensation makes the estimate drift; clamp at "far left/right"
  if (isTurning()) tailPos = constrain(tailPos, -(long)TURN_PUSH_MS, (long)TURN_PUSH_MS);
  tailDir = 0;
}

void startMode(int m) {
  swimMode = (SwimMode)m;
  tailPhase = 0;
  tailPhaseStart = millis();
  if (m == SWIM_STOP) tail(0);
  else applyTailPhase();
}

void setSwim(int m) {   // int, not SwimMode: Arduino's auto-generated prototypes don't know SwimMode yet
  if (m == swimMode && tailPhase != PHASE_RECENTER) return;   // same mode pressed again: don't break the rhythm
  accountTailPush();
  pendingMode = (SwimMode)m;
  if (tailPos != 0) {                 // tail not centered: recenter first
    tailPhase = PHASE_RECENTER;
    tailPhaseStart = millis();
    applyTailPhase();
  } else {
    startMode(pendingMode);
  }
}

// For emergency stop: cut power now, no recentering (the next mode recenters first)
void hardStopTail() {
  accountTailPush();
  tail(0);
  swimMode = SWIM_STOP;
  tailPhase = 0;
}

void updateTail() {
  if (swimMode == SWIM_STOP && tailPhase != PHASE_RECENTER) return;
  if (millis() - tailPhaseStart >= tailPhaseDuration(tailPhase)) {
    if (tailPhase == PHASE_RECENTER) {
      tail(0);
      tailDir = 0;
      tailPos = 0;
      startMode(pendingMode);
      return;
    }
    accountTailPush();
    if (!isTurning() && tailPhase == 3) tailPos = 0;   // one full forward cycle returns to start; clear accumulated timing error
    tailPhase = (tailPhase + 1) % 4;
    tailPhaseStart = millis();
    applyTailPhase();
  }
}

// =====================================================================
//  Body: shift weight forward/back (non-blocking, counted in "steps")
//  pitchLevel > 0 = weight forward (head down), < 0 = weight back (head up)
// =====================================================================
int pitchLevel = 0;
int pitchTarget = 0;
bool bodyMoving = false;
unsigned long bodyMoveStart = 0;
int bodyMoveDir = 0;

void setPitch(int target) {
  pitchTarget = constrain(target, -PITCH_MAX_STEPS, PITCH_MAX_STEPS);
}

void updateBody() {
  if (bodyMoving) {
    if (millis() - bodyMoveStart >= (unsigned long)PITCH_STEP_MS) {
      body(0);
      bodyMoving = false;
      pitchLevel += bodyMoveDir;
    }
    return;
  }
  if (pitchLevel != pitchTarget) {
    bodyMoveDir = (pitchTarget > pitchLevel) ? 1 : -1;   // +1 = weight forward
    body(SWAP_UP_DOWN ? -bodyMoveDir : bodyMoveDir);
    bodyMoving = true;
    bodyMoveStart = millis();
  }
}

// =====================================================================
//  Actions (the interface you call directly)
// =====================================================================
void swimForward() { setSwim(SWIM_FORWARD); }
void turnLeft()    { setSwim(SWIM_LEFT); }
void turnRight()   { setSwim(SWIM_RIGHT); }
void stopSwim()    { setSwim(SWIM_STOP); }
void headDown()    { setPitch(pitchLevel + 1); }   // weight forward => head down
void headUp()      { setPitch(pitchLevel - 1); }   // weight back => head up
void levelOut()    { setPitch(0); }                // weight back to center
// Emergency stop: cut both motors now and cancel any unfinished pitch move
void stopAll() {
  hardStopTail();
  body(0);
  if (bodyMoving) {
    bodyMoving = false;
    pitchLevel += bodyMoveDir;   // count a half step as a full step so it doesn't drift over time
  }
  pitchTarget = pitchLevel;
}

// "wait" that keeps the state machines running during actions; use instead of delay()
void wait(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) { updateTail(); updateBody(); updateRamps(); }
}

// Example preset sequence: forward -> head down (dive) -> left -> head up -> right -> stop
void demo() {
  swimForward();            wait(6000);
  setPitch(2);              wait(4000);   // dive
  turnLeft();               wait(6000);
  setPitch(-2);             wait(4000);   // surface
  turnRight();              wait(6000);
  levelOut(); stopSwim();   wait(3000);
}

// =====================================================================
//  Serial commands
// =====================================================================
void printStatus() {
  const char* names[] = {"Stop", "Forward", "Left", "Right"};
  Serial.print("Mode: ");    Serial.print(names[swimMode]);
  Serial.print(" | Pitch: "); Serial.print(pitchTarget);
  Serial.print(" | Tail power: "); Serial.println(TAIL_POWER);
}

// Why the board last reset (SAMD21 reset cause register):
//   BOD33 / BOD12 = voltage dropped too low (power problem)   POR = normal power-on   EXT = reset button   SYST = software reset after upload
const char* resetCause = "?";
void readResetCause() {
  uint8_t rc = PM->RCAUSE.reg;
  if      (rc & PM_RCAUSE_BOD33) resetCause = "BOD33";
  else if (rc & PM_RCAUSE_BOD12) resetCause = "BOD12";
  else if (rc & PM_RCAUSE_POR)   resetCause = "POR";
  else if (rc & PM_RCAUSE_EXT)   resetCause = "EXT";
  else if (rc & PM_RCAUSE_WDT)   resetCause = "WDT";
  else if (rc & PM_RCAUSE_SYST)  resetCause = "SYST";
}

// Machine-readable state: m=mode pt=target step pl=current step, then parameters; u=uptime (s) rc=last reset cause
void stateString(char* buf, size_t n) {
  snprintf(buf, n, "m=%d,pt=%d,pl=%d,P=%d,H=%d,R=%d,T=%d,S=%d,Q=%d,B=%d,G=%d,X=%d,u=%lu,rc=%s",
           (int)swimMode, pitchTarget, pitchLevel, TAIL_POWER, PUSH_MS, REST_MS,
           TURN_PUSH_MS, TURN_SWING_MS, TURN_REST_MS, BODY_POWER, PITCH_STEP_MS, PITCH_MAX_STEPS,
           millis() / 1000, resetCause);
}

void printState() {
  char buf[180];
  stateString(buf, sizeof buf);
  Serial.print('@');
  Serial.println(buf);
}

// Parameter command: #<letter><number> + Enter, e.g. "#P200" sets tail power to 200
//   P tail power   H forward stroke time   R forward pause   T turn big swing   S turn small swing   E turn start-up compensation   Q turn pause
//   B body power   G time per pitch step   X max steps   A soft start ms (0 = off)
void applyParam(char key, long v) {
  switch (key) {
    case 'P': TAIL_POWER    = constrain(v, 0, 255);  break;
    case 'H': PUSH_MS       = constrain(v, 0, 2000); break;
    case 'R': REST_MS       = constrain(v, 0, 5000); break;
    case 'T': TURN_PUSH_MS  = constrain(v, 0, 2000); break;
    case 'S': TURN_SWING_MS = constrain(v, 0, 2000); break;
    case 'E': TURN_OUT_EXTRA_MS = constrain(v, 0, 500); break;
    case 'Q': TURN_REST_MS  = constrain(v, 0, 5000); break;
    case 'B': BODY_POWER    = constrain(v, 0, 255);  break;
    case 'G': PITCH_STEP_MS = constrain(v, 0, 5000); break;
    case 'X': PITCH_MAX_STEPS = constrain(v, 0, 10); break;
    case 'A': SOFT_START_MS = constrain(v, 0, 200); break;
  }
  if (TURN_SWING_MS > TURN_PUSH_MS) TURN_SWING_MS = TURN_PUSH_MS;   // small swing can't exceed big swing, or it would pass center
}

// Run one command letter; returns true if known (shared by serial and network)
bool runCommand(char c) {
  switch (c) {
    case 'w': swimForward(); break;
    case 'a': turnLeft();    break;
    case 'd': turnRight();   break;
    case 'x': stopSwim();    break;
    case 's':
    case ' ': stopAll();     break;
    case 'j': headDown();    break;
    case 'u': headUp();      break;
    case '0': levelOut();    break;
    case '+': TAIL_POWER = min(255, TAIL_POWER + 10); break;
    case '-': TAIL_POWER = max(0,   TAIL_POWER - 10); break;
    default: return false;
  }
  return true;
}

char paramBuf[12];
int  paramLen = -1;   // -1 = not reading a parameter
bool webControl = false;          // whether the current action came from the network (failsafe only applies to network control)
unsigned long lastWebMs = 0;

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();

    if (paramLen >= 0) {                       // reading a #parameter line
      if (c == '\n' || c == '\r') {
        paramBuf[paramLen] = 0;
        if (paramLen >= 2) applyParam(paramBuf[0], atol(paramBuf + 1));
        paramLen = -1;
        printState();
      } else if (paramLen < (int)sizeof(paramBuf) - 1) {
        paramBuf[paramLen++] = c;
      }
      continue;
    }

    if (c == '#') { paramLen = 0; continue; }
    if (c == '?') { printState(); continue; }
    if (c == 'i') { printWifi(); continue; }
    if (runCommand(c)) {
      webControl = false;                      // serial takes over, no failsafe
      printStatus();
      printState();
    }
  }
}

// =====================================================================
//  Wi-Fi network interface
// =====================================================================
WiFiServer server(80);
WiFiUDP udp;
const unsigned int UDP_PORT = 4210;   // gamepad script sends commands over UDP: more reliable and lower latency than HTTP
bool serverStarted = false;
unsigned long lastWifiTry = 0;

void connectWifi(unsigned long timeoutMs) {
  Serial.print("Connecting to Wi-Fi: "); Serial.println(WIFI_SSID);
  unsigned long t0 = millis();
  WiFi.lowPowerMode();     // Wi-Fi power-save mode: lower average current, leaves headroom for motor surges (slightly more latency)
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) delay(200);
  if (WiFi.status() == WL_CONNECTED) {
    server.begin();
    udp.begin(UDP_PORT);
    serverStarted = true;
    Serial.println("========================================");
    Serial.print("Wi-Fi connected, Nano IP: "); Serial.println(WiFi.localIP());
    Serial.println("Use this IP in the gamepad script: python shark_gamepad.py <IP>");
    Serial.println("========================================");
  } else {
    Serial.println("Wi-Fi not connected; serial control only for now (will retry automatically)");
  }
}

// Serial i: show Wi-Fi status and IP
void printWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi connected: "); Serial.print(WIFI_SSID);
    Serial.print(", IP: "); Serial.print(WiFi.localIP());
    Serial.print(", RSSI "); Serial.print(WiFi.RSSI()); Serial.println(" dBm");
  } else {
    Serial.print("Wi-Fi not connected (status "); Serial.print(WiFi.status());
    Serial.print("), target network: "); Serial.println(WIFI_SSID);
  }
}

// %XX decoding
int hexVal(char h) {
  if (h >= '0' && h <= '9') return h - '0';
  if (h >= 'a' && h <= 'f') return h - 'a' + 10;
  if (h >= 'A' && h <= 'F') return h - 'A' + 10;
  return -1;
}
String urlDecode(const String& in) {
  String out;
  for (unsigned int i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '%' && i + 2 < in.length() + 0 && hexVal(in[i + 1]) >= 0 && hexVal(in[i + 2]) >= 0) {
      out += (char)(hexVal(in[i + 1]) * 16 + hexVal(in[i + 2]));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

// get one parameter from "a=1&b=2"
String queryArg(const String& query, const char* name) {
  String key = String(name) + "=";
  int start = 0;
  while (start < (int)query.length()) {
    int amp = query.indexOf('&', start);
    if (amp < 0) amp = query.length();
    if (query.startsWith(key, start)) return urlDecode(query.substring(start + key.length(), amp));
    start = amp + 1;
  }
  return "";
}

void handleWeb() {
  if (!serverStarted) return;
  WiFiClient client = server.available();
  if (!client) return;

  // read the first line: GET /cmd?c=w HTTP/1.1
  String line;
  unsigned long t0 = millis();
  while (client.connected() && millis() - t0 < 300) {
    if (!client.available()) continue;
    char c = client.read();
    if (c == '\n') break;
    if (c != '\r' && line.length() < 120) line += c;
  }
  // the remaining headers aren't needed; drain them
  while (client.available()) client.read();

  int sp1 = line.indexOf(' '), sp2 = line.indexOf(' ', sp1 + 1);
  String target = (sp1 > 0 && sp2 > sp1) ? line.substring(sp1 + 1, sp2) : "/";
  int q = target.indexOf('?');
  String path  = q >= 0 ? target.substring(0, q) : target;
  String query = q >= 0 ? target.substring(q + 1) : "";

  int status = 200;
  lastWebMs = millis();                         // any request counts as "remote still alive"
  if (path == "/cmd") {
    String cmds = queryArg(query, "c");
    for (unsigned int i = 0; i < cmds.length(); i++) {
      if (runCommand(cmds[i])) webControl = true;
    }
  } else if (path == "/set") {
    String k = queryArg(query, "k"), v = queryArg(query, "v");
    if (k.length() == 1 && v.length() > 0) applyParam(k[0], v.toInt());
    else status = 400;
  } else if (path != "/state" && path != "/") {
    status = 404;
  }

  char buf[180];
  stateString(buf, sizeof buf);
  client.print("HTTP/1.1 ");
  client.print(status);
  client.println(status == 200 ? " OK" : " Error");
  client.println("Content-Type: text/plain");
  client.println("Access-Control-Allow-Origin: *");   // allow cross-origin access (e.g. from the XIAO page)
  client.println("Cache-Control: no-store");
  client.println("Connection: close");
  client.println();
  client.println(buf);
  delay(1);
  client.stop();
}

// UDP command packets:
//   "?"              heartbeat / read state
//   "N<seq>:<cmds>"  e.g. "N12:w"; each seq runs only once (the gamepad script resends if no ack)
//   "#P200"          set a parameter
// Every packet gets a state line back, including the last executed seq as a=<seq>
long lastUdpSeq = -1;

void handleUdp() {
  if (!serverStarted) return;
  int n = udp.parsePacket();
  if (n <= 0) return;
  char buf[40];
  int len = udp.read(buf, sizeof(buf) - 1);
  if (len < 0) len = 0;
  buf[len] = 0;
  lastWebMs = millis();                         // any packet counts as a heartbeat

  if (buf[0] == 'N') {
    char* colon = strchr(buf, ':');
    if (colon) {
      long seq = atol(buf + 1);
      if (seq != lastUdpSeq) {                  // resent packets are not executed twice
        lastUdpSeq = seq;
        for (char* c = colon + 1; *c; c++) {
          if (runCommand(*c)) webControl = true;
        }
      }
    }
  } else if (buf[0] == '#' && len >= 3) {
    applyParam(buf[1], atol(buf + 2));
  }

  char state[180];
  stateString(state, sizeof state);
  char out[200];
  snprintf(out, sizeof out, "%s,a=%ld", state, lastUdpSeq);
  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write((const uint8_t*)out, strlen(out));
  udp.endPacket();
}

// Onboard orange L LED shows Wi-Fi: solid = connected, fast blink = not connected
void updateWifiLed() {
  bool on = (WiFi.status() == WL_CONNECTED) ? true : ((millis() / 150) % 2);
  digitalWrite(LED_BUILTIN, on);
}

void checkWebFailsafe() {
  if (webControl && millis() - lastWebMs > WEB_FAILSAFE_MS) {
    webControl = false;
    if (swimMode != SWIM_STOP) {
      stopSwim();
      Serial.println("Remote control lost, stopping swim (failsafe)");
    }
  }
  // Wi-Fi lost: retry every 5 s while not swimming (reconnecting blocks for a few seconds; remote-controlled actions have already stopped via failsafe)
  if (WiFi.status() != WL_CONNECTED && swimMode == SWIM_STOP && millis() - lastWifiTry > 5000) {
    lastWifiTry = millis();
    serverStarted = false;
    connectWifi(8000);
  }
}

// =====================================================================
void setup() {
  pinMode(TAIL_A, OUTPUT); pinMode(TAIL_B, OUTPUT);
  pinMode(BODY_A, OUTPUT); pinMode(BODY_B, OUTPUT);
  tail(0); body(0);

  Serial.begin(115200);   // set the Serial Monitor to 115200 too
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 2000) {}   // Nano 33 IoT has native USB: wait briefly for the Serial Monitor (won't hang without a PC)
  Serial.println("Shark ready: w forward, a left, d right, x stop, s E-stop | j head down, u head up, 0 level | +/- power");

  pinMode(LED_BUILTIN, OUTPUT);
  readResetCause();
  Serial.print("Last reset cause: "); Serial.println(resetCause);
  connectWifi(15000);
  lastWifiTry = millis();
  printState();
}

void loop() {
  handleSerial();
  handleWeb();
  handleUdp();
  updateWifiLed();
  checkWebFailsafe();
  updateTail();
  updateBody();
  updateRamps();

  // To run the preset sequence automatically, uncomment the line below (and comment out the lines above):
  // demo();
}
