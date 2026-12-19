// Shark motion: the tail motor swims / turns, the body motor shifts a weight to tip the head.
//
//   Tail motor  D3 -> IN1, D5 -> IN2 (OUT1/OUT2)  swings back and forth => swim / turn
//   Body motor  D6 -> IN3, D9 -> IN4 (OUT3/OUT4)  shifts weight forward/back => head down / head up
//
// Single-letter commands, typed into the Serial Monitor or sent by the gamepad:
//   w = swim forward   a = turn left   d = turn right   x = stop swimming
//   s or space = emergency stop (tail and body motors stop immediately)
//   j = head down one step   u = head up one step
//   + / - = tail power up / down
//   ] / [ = swim more to the right / left (changes RIGHT_PUSH_PERCENT by 5)
// Serial Monitor only:  ? = print state   i = show Wi-Fi status and IP   #P200 + Enter = set a parameter
//
// The gamepad (shark_gamepad.py) talks to server.py, which relays its packets here as lines
// starting with "shark," over the same UDP link as everything else (see server.ino):
//   "shark,?"              heartbeat / read state
//   "shark,N<seq>:<cmds>"  e.g. "shark,N12:w"; each seq runs only once (the gamepad script resends if no ack)
//   "shark,#P200"          set a parameter
// Each gets the reply "shark,<state>,a=<last seq>", which server.py passes back to the gamepad script.
// If gamepad control goes quiet for REMOTE_FAILSAFE_MS (script closed / link lost), swimming stops.

const unsigned long REMOTE_FAILSAFE_MS = 1500;

// ---------- Pins ----------
const int TAIL_A = 3;   // IN1
const int TAIL_B = 5;   // IN2
const int BODY_A = 6;   // IN3
const int BODY_B = 9;   // IN4

// ---------- Tail parameters (swim / turn) ----------
int TAIL_POWER   = 200;   // power 0-255
int PUSH_MS      = 120;   // drive time per tail stroke
int RIGHT_PUSH_PERCENT = 120; // swimming forward: how long right pushes last compared to left ones. The tail moves more easily to
                              // the left, so equal pushes drift left. 100 = equal, bigger = more to the right
int REST_MS      = 400;   // pause after each stroke (smaller = faster swinging)
int TURN_PUSH_MS   = 100; // turning: drive time from center out to "far left/right"
int TURN_SWING_MS  = 70;  // turning: drive time from "far left" back to "slightly left" (bigger = bigger later swings; must be < TURN_PUSH_MS)
int TURN_OUT_EXTRA_MS = 30; // extra time when pushing from "slightly left" back to "far left": makes up for start-up loss so every swing reaches far left
int TURN_REST_MS   = 100;// pause after each swing while turning
bool SWAP_LEFT_RIGHT = false;  // set to true if left and right are swapped

// ---------- Body parameters (head up / down) ----------
int BODY_POWER   = 80;    // power 0-255 (lowered from 120 to reduce brownouts)
int PITCH_STEP_MS = 200;  // how long the motor runs per "step" (shortened from 300)
int PITCH_MAX_STEPS = 3;  // max steps forward/back, so it doesn't hit the end
bool SWAP_UP_DOWN = false;     // set to true if head up and head down are swapped

// Call first thing in setup(), so the motor pins are driven low (motors off) right away.
void startShark() {
  pinMode(TAIL_A, OUTPUT); pinMode(TAIL_B, OUTPUT);
  pinMode(BODY_A, OUTPUT); pinMode(BODY_B, OUTPUT);
  tail(0); body(0);
  readResetCause();
}

// Call every loop.
void updateShark() {
  handleSharkSerial();
  checkRemoteFailsafe();
  updateTail();
  updateBody();
  updateRamps();
}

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
// 0 = soft start off. Adjust with #A<ms> over serial / the gamepad link.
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
//  Tail: non-blocking state machine (so commands, pitch, UWB and gyro keep running while swinging)
// =====================================================================
enum SwimMode { SWIM_STOP, SWIM_FORWARD, SWIM_LEFT, SWIM_RIGHT };
SwimMode swimMode = SWIM_STOP;

// One tail cycle has 4 phases:
//   forward: push one side -> pause -> push other side -> pause
//            the first push from center is a half stroke, so the full strokes after it swing evenly to both sides
//   turning: first swing from center to "far left", then far left -> slightly left -> far left -> ... never back to center
//            (to slightly left = push back for TURN_SWING_MS, to far left = push out again)
//   On a mode change or x, the tail finishes its stroke and pause, returns to center, pauses again, then starts the new mode.
//
// tailPos estimates how far the tail is off center, in powered ms: + is the forward side, - is the reverse side.
// (right pushes are longer but count the same as left ones, see RIGHT_PUSH_PERCENT)
int tailPhase = 0;
unsigned long tailPhaseStart = 0;
long tailPos = 0;
int  tailDir = 0;            // which way the motor is pushing in this phase
SwimMode pendingMode = SWIM_STOP;   // the newest command; takes over once the current stroke and pause are done
const int PHASE_RECENTER = 4;       // special phase: return to center
const int PHASE_COOLDOWN = 5;       // special phase: pause after returning to center

bool isTurning() { return swimMode == SWIM_LEFT || swimMode == SWIM_RIGHT; }

int forwardSide = -1;         // side the first forward stroke goes to; swaps every time, so tapping w is even too
bool halfStroke = false;      // the last forward stroke was only half as long, so its pause is too

// side to push toward first (forward or reverse)
int sideDir() {
  if (!isTurning()) return forwardSide;
  bool left = (swimMode == SWIM_LEFT);
  if (SWAP_LEFT_RIGHT) left = !left;
  return left ? 1 : -1;
}

// Pause after each stroke. When switching between forward and turning, the shorter of the two pauses.
unsigned long pauseDuration() {
  bool turning = isTurning() || pendingMode == SWIM_LEFT || pendingMode == SWIM_RIGHT;
  int forwardRest = halfStroke ? REST_MS / 2 : REST_MS;
  return turning ? min(TURN_REST_MS, forwardRest) : forwardRest;
}

// RIGHT_PUSH_PERCENT while pushing right, otherwise 100. Not used for turning, which doesn't need to be even.
long pushPercent() {
  int rightDir = SWAP_LEFT_RIGHT ? 1 : -1;
  return (tailDir == rightDir && !isTurning()) ? RIGHT_PUSH_PERCENT : 100;
}

unsigned long tailPhaseDuration(int phase) {
  if (phase == PHASE_RECENTER) return labs(tailPos) * pushPercent() / 100;
  if (isTurning()) {
    if (phase == 0) {
      // push out to "far left": first time from center uses TURN_PUSH_MS; afterwards TURN_SWING_MS + start-up compensation
      if (tailPos == 0) return TURN_PUSH_MS;
      return TURN_SWING_MS + TURN_OUT_EXTRA_MS;
    }
    if (phase == 2) return TURN_SWING_MS;   // pull back to "slightly left"
    return pauseDuration();
  }
  if (phase == 0 || phase == 2) return (halfStroke ? PUSH_MS / 2 : PUSH_MS) * pushPercent() / 100;
  return pauseDuration();
}

void applyTailPhase() {
  // out from center, or back to it
  if (tailPhase == 0 || tailPhase == 2) halfStroke = (tailPos == 0);
  if (tailPhase == PHASE_RECENTER) halfStroke = true;
  if (tailPhase == PHASE_RECENTER) tailDir = (tailPos > 0) ? -1 : 1;
  else if (tailPhase == 0)         tailDir = sideDir();
  else if (tailPhase == 2)         tailDir = -sideDir();
  else                             tailDir = 0;
  tail(tailDir);
}

// add the time pushed in this phase to tailPos (an interrupted half phase counts too)
void accountTailPush() {
  if (tailDir != 0) tailPos += tailDir * (long)(millis() - tailPhaseStart) * 100 / pushPercent();
  // the extra compensation makes the estimate drift; clamp at "far left/right"
  if (isTurning()) tailPos = constrain(tailPos, -(long)TURN_PUSH_MS, (long)TURN_PUSH_MS);
  tailDir = 0;
}

void startMode(int m) {
  swimMode = (SwimMode)m;
  if (m == SWIM_FORWARD) forwardSide = -forwardSide;
  tailPhase = 0;
  tailPhaseStart = millis();
  if (m == SWIM_STOP) tail(0);
  else applyTailPhase();
}

// Never interrupts a stroke: the tail finishes it and its pause (the cooldown), then updateTail
// switches to the newest command. So tapping a button can't flap the tail faster than holding it.
void setSwim(int m) {   // int, not SwimMode: Arduino's auto-generated prototypes don't know SwimMode yet
  bool idle = (swimMode == SWIM_STOP && tailPhase == 0);
  pendingMode = (SwimMode)m;
  if (idle && m != SWIM_STOP) startPending();
}

// Start the newest command, returning the tail to center first if needed
void startPending() {
  if (tailPos != 0) {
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
  pendingMode = SWIM_STOP;
  tailPhase = 0;
}

void updateTail() {
  if (swimMode == SWIM_STOP && tailPhase == 0) return;   // idle
  if (millis() - tailPhaseStart < tailPhaseDuration(tailPhase)) return;

  if (tailPhase == PHASE_COOLDOWN) {
    startMode(pendingMode);
    return;
  }
  accountTailPush();
  if (tailPhase == PHASE_RECENTER) {
    tailPos = 0;
    tailPhase = PHASE_COOLDOWN;
  } else {
    if (!isTurning() && tailPhase == 3) tailPos = -sideDir() * (PUSH_MS / 2);   // a forward cycle always ends half a stroke off center; clear accumulated timing error
    bool pauseDone = (tailPhase == 1 || tailPhase == 3);
    if (pauseDone && pendingMode != swimMode) {
      startPending();
      return;
    }
    tailPhase = (tailPhase + 1) % 4;
  }
  tailPhaseStart = millis();
  applyTailPhase();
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
//  Actions
// =====================================================================
void swimForward() { setSwim(SWIM_FORWARD); }
void turnLeft()    { setSwim(SWIM_LEFT); }
void turnRight()   { setSwim(SWIM_RIGHT); }
void stopSwim()    { setSwim(SWIM_STOP); }
void headDown()    { setPitch(pitchLevel + 1); }   // weight forward => head down
void headUp()      { setPitch(pitchLevel - 1); }   // weight back => head up
// Emergency stop: cut both motors now and cancel any unfinished pitch move.
// Also called before anything that blocks the loop (e.g. reconnecting Wi-Fi).
void stopAll() {
  hardStopTail();
  body(0);
  if (bodyMoving) {
    bodyMoving = false;
    pitchLevel += bodyMoveDir;   // count a half step as a full step so it doesn't drift over time
  }
  pitchTarget = pitchLevel;
}

// =====================================================================
//  State and parameters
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

// Call once Serial is up, to show the commands and why the board last reset.
void printSharkHelp() {
  Serial.println("Shark ready: w forward, a left, d right, x stop, s E-stop | j head down, u head up | +/- power");
  Serial.print("Last reset cause: "); Serial.println(resetCause);
}

// Machine-readable state: m=mode pt=target step pl=current step, then parameters; u=uptime (s) rc=last reset cause
void stateString(char* buf, size_t n) {
  snprintf(buf, n, "m=%d,pt=%d,pl=%d,P=%d,L=%d,H=%d,R=%d,T=%d,S=%d,Q=%d,B=%d,G=%d,X=%d,u=%lu,rc=%s",
           (int)swimMode, pitchTarget, pitchLevel, TAIL_POWER, RIGHT_PUSH_PERCENT, PUSH_MS, REST_MS,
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
//   P tail power   L right push percent   H forward stroke time   R forward pause   T turn big swing   S turn small swing   E turn start-up compensation   Q turn pause
//   B body power   G time per pitch step   X max steps   A soft start ms (0 = off)
void applyParam(char key, long v) {
  switch (key) {
    case 'P': TAIL_POWER    = constrain(v, 0, 255);  break;
    case 'L': RIGHT_PUSH_PERCENT = constrain(v, 50, 250); break;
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

// Run one command letter; returns true if known (shared by the Serial Monitor and the gamepad)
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
    case '+': TAIL_POWER = min(255, TAIL_POWER + 10); break;
    case '-': TAIL_POWER = max(0,   TAIL_POWER - 10); break;
    case ']': RIGHT_PUSH_PERCENT = min(250, RIGHT_PUSH_PERCENT + 5); break;
    case '[': RIGHT_PUSH_PERCENT = max(50,  RIGHT_PUSH_PERCENT - 5); break;
    default: return false;
  }
  return true;
}

// =====================================================================
//  Serial Monitor commands
// =====================================================================
char paramBuf[12];
int  paramLen = -1;   // -1 = not reading a parameter
bool remoteControl = false;       // whether the current action came from the gamepad (failsafe only applies to gamepad control)
unsigned long lastRemoteMs = 0;

void handleSharkSerial() {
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
    if (c == 'i') { printWifiStatus(); continue; }
    if (runCommand(c)) {
      remoteControl = false;                   // serial takes over, no failsafe
      printStatus();
      printState();
    }
  }
}

// =====================================================================
//  Gamepad packets (relayed by server.py; called from handleLine in server.ino)
// =====================================================================
long lastRemoteSeq = -1;

// p is the line with its "shark," prefix already removed
void handleSharkPacket(const char* p) {
  lastRemoteMs = millis();                     // any packet counts as a heartbeat

  if (p[0] == 'N') {
    const char* colon = strchr(p, ':');
    if (colon) {
      long seq = atol(p + 1);
      if (seq != lastRemoteSeq) {              // resent packets are not executed twice
        lastRemoteSeq = seq;
        for (const char* c = colon + 1; *c; c++) {
          if (runCommand(*c)) remoteControl = true;
        }
      }
    }
  } else if (p[0] == '#' && strlen(p) >= 3) {
    applyParam(p[1], atol(p + 2));
  }

  char state[180];
  stateString(state, sizeof state);
  char out[200];
  snprintf(out, sizeof out, "shark,%s,a=%ld", state, lastRemoteSeq);
  sendLine(out);
}

void checkRemoteFailsafe() {
  if (remoteControl && millis() - lastRemoteMs > REMOTE_FAILSAFE_MS) {
    remoteControl = false;
    if (swimMode != SWIM_STOP || pendingMode != SWIM_STOP) {
      stopSwim();
      Serial.println("Gamepad control lost, stopping swim (failsafe)");
    }
  }
}
