/*
 * SparkFun Thing Plus - ESP32 WROOM (USB-C): battery percentage on a web page
 *
 * No wiring needed: the board's built-in MAX17048 fuel gauge already watches the battery port.
 * Do NOT jump VBAT to A1: a full LiPo is 4.2 V and the ESP32's pins only take about 3.3 V.
 *
 * CHARGING: this board charges at 500 mA whenever USB is connected, far too much for a 105 mAh
 * cell (aim for 105 mA or less). Don't have that battery and USB plugged in at the same time.
 *
 * wifi_secrets.h is a link to ../full_anchor/wifi_secrets.h. Board: "SparkFun ESP32 Thing Plus C".
 * The page address is printed on the Serial Monitor (115200).
 * (http://sharkbattery.local is set up too, but did not resolve on eduroam.)
 */
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include "wifi_secrets.h"

const uint8_t GAUGE = 0x36;  // MAX17048 I2C address
const uint8_t REG_VOLTAGE = 0x02, REG_PERCENT = 0x04;

WebServer server(80);

const char PAGE[] = R"(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width"><title>Battery</title><style>
body{margin:0;height:100vh;display:grid;place-content:center;text-align:center;
font-family:system-ui;background:#111;color:#eee}
#pct{font-size:25vmin;font-weight:600}#info,#msg{color:#999}
</style></head><body><div id="pct">--</div><div id="info">connecting...</div>
<p id="msg"></p><script>
let audio,full=false,silenced=false;
function beep(){
  for(let i=0;i<3;i++){
    const o=audio.createOscillator(),g=audio.createGain(),t=audio.currentTime+i*0.3;
    g.gain.value=0.4;o.frequency.value=880;o.connect(g).connect(audio.destination);
    o.start(t);o.stop(t+0.15);
  }
}
function show(){
  document.body.style.background=full?'#063':'';
  msg.textContent=(full?'98% reached, unplug the charger. ':'')+
    (!audio?'Click anywhere to turn on the beep':full&&!silenced?'Click to stop the beeping':'Beep is on');
}
// browsers block sound until the page is clicked: the first click turns it on, with a test beep
document.onclick=()=>{
  if(!audio){audio=new AudioContext();beep();}
  else{audio.resume();if(full)silenced=true;}
  show();
};
show();
async function update(){
  try{
    const r=await fetch('/battery',{signal:AbortSignal.timeout(4000)});
    if(!r.ok)throw Error(await r.text());
    const b=await r.json();
    pct.textContent=Math.round(b.percent)+'%';info.textContent=b.volts.toFixed(2)+' V';
    full=b.percent>=98;
    if(b.percent<95)silenced=false;  // ready for the next charge
    if(full&&audio&&!silenced)beep();
    show();
  }catch(e){pct.textContent='--';info.textContent=e.message||'board not responding';}
  setTimeout(update,5000);
}
update();
</script></body></html>)";

// Read one 16-bit gauge register. Returns false if the gauge doesn't answer.
bool readGauge(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(GAUGE);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(GAUGE, (uint8_t)2) != 2) return false;
  value = Wire.read() << 8;
  value |= Wire.read();
  return true;
}

bool readBattery(float &percent, float &volts) {
  uint16_t p, v;
  if (!readGauge(REG_PERCENT, p) || !readGauge(REG_VOLTAGE, v)) return false;
  percent = constrain(p / 256.0f, 0.0f, 100.0f);
  volts = v * 78.125e-6f;
  return true;
}

void sendBattery() {
  float percent, volts;
  if (!readBattery(percent, volts)) {
    server.send(503, "text/plain", "no battery found");  // the gauge is powered by the battery
    return;
  }
  char json[48];
  snprintf(json, sizeof(json), "{\"percent\":%.1f,\"volts\":%.3f}", percent, volts);
  server.send(200, "application/json", json);
}

void setup() {
  Serial.begin(115200);
  Wire.begin();  // SDA 21, SCL 22

  WiFi.mode(WIFI_STA);
  while (WiFi.status() != WL_CONNECTED) {
    Serial.println("Connecting to WiFi...");
    WiFi.begin(SECRET_SSID, WPA2_AUTH_PEAP, "", SECRET_USER, SECRET_PASS);
    if (WiFi.waitForConnectResult(30000) != WL_CONNECTED) WiFi.disconnect();
  }
  MDNS.begin("sharkbattery");

  server.on("/", [] { server.send(200, "text/html", PAGE); });
  server.on("/battery", sendBattery);
  server.begin();
}

void loop() {
  server.handleClient();

  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 5000) {
    lastPrint = millis();
    float percent, volts;
    if (readBattery(percent, volts)) Serial.printf("%.1f%%  %.3f V", percent, volts);
    else Serial.print("no battery found");
    Serial.printf("  page: http://%s/\n", WiFi.localIP().toString().c_str());
  }
  delay(2);
}
