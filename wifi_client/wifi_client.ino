#include <SPI.h>
#include <WiFiNINA.h>
#include <Arduino_LSM6DS3.h>  // the Nano 33 IoT's built-in gyroscope + accelerometer
#include <MadgwickAHRS.h>     // combines gyro + accel into a stable orientation
#include <avr/dtostrf.h>      // float to text (snprintf can't print floats on this board)
#include "wifi_secrets.h"

char ssid[] = SECRET_SSID;    // your WPA2 enterprise network SSID (name)
char user[] = SECRET_USER;    // your WPA2 enterprise username
char pass[] = SECRET_PASS;    // your WPA2 enterprise password
int status = WL_IDLE_STATUS;  // the WiFi radio's status
IPAddress server(10, 20, 123, 75);
const int port = 8000;
WiFiClient client;

char line[64];  // incoming line from the server, longest line you expect plus 1
size_t len = 0;

char serialLine[64];  // line typed into the Serial Monitor, to forward to the server
size_t serialLen = 0;

Madgwick filter;
const float IMU_RATE = 104.0;             // Hz, the LSM6DS3 library's sample rate
const unsigned long SEND_INTERVAL = 40;   // ms between orientation messages (25 per second)
float gyroBias[3] = { 0, 0, 0 };          // gyro reading while still, subtracted from every sample
unsigned long lastSend = 0;               // when we last sent an orientation message

void setup() {
  //Initialize serial and wait up to 3 s for the Serial Monitor,
  //so the board still starts when it's running on battery with no computer attached
  Serial.begin(9600);
  while (!Serial && millis() < 3000)
    ;

  if (!IMU.begin()) {
    Serial.println("Failed to initialize IMU!");
    while (true)
      ;
  }
  calibrateGyro();
  filter.begin(IMU_RATE);

  Serial.println("Starting WiFi connection attempt");

  // check for the WiFi module:
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("Communication with WiFi module failed!");
    // don't continue
    while (true)
      ;
  }

  String fv = WiFi.firmwareVersion();
  if (fv < WIFI_FIRMWARE_LATEST_VERSION) {
    Serial.print("Firmware: ");
    Serial.println(fv);
    Serial.println("Please upgrade the firmware");
  }

  // is eduroam visible, and how strong is it? (scan before connecting so it can't disrupt the connection)
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    if (strcmp(WiFi.SSID(i), ssid) == 0) {
      Serial.print("Found ");
      Serial.print(ssid);
      Serial.print(", RSSI: ");
      Serial.println(WiFi.RSSI(i));
    }
  }

  unsigned long backoff = 5000;
  // attempt to connect to WiFi network:
  while (status != WL_CONNECTED) {
    Serial.print("Attempting to connect to WPA SSID: ");
    Serial.println(ssid);
    WiFi.beginEnterprise(ssid, user, pass);

    // poll for up to 20 seconds, printing every status change
    unsigned long start = millis();
    int lastStatus = -1;
    do {
      delay(500);
      status = WiFi.status();
      if (status != lastStatus) {
        Serial.print("  t=");
        Serial.print(millis() - start);
        Serial.print("ms status=");
        Serial.print(status);
        Serial.print(" reason=");
        Serial.println(WiFi.reasonCode());
        lastStatus = status;
      }
    } while (status != WL_CONNECTED && millis() - start < 20000);

    if (status != WL_CONNECTED) {
      Serial.print("Failed, reason=");
      Serial.println(WiFi.reasonCode());
      WiFi.disconnect();
      delay(backoff);
      backoff = min(backoff * 2, 60000UL);  // 5s, 10s, 20s, 40s, 60s...
    }
  }

  // you're connected now, so print out the data:
  Serial.print("You're connected to the network");
  printCurrentNet();
  printWifiData();
}

void loop() {
  updateOrientation();

  if (!client.connected()) {
    client.stop();
    Serial.println("Connecting to server...");
    if (!client.connect(server, port)) {
      Serial.println("  failed, retrying in 2s");
      delay(2000);
      return;
    }
    Serial.println("  connected");
    len = 0;
    sendLine("hello from arduino");
  }

  // receive: read whatever the server has sent, one line at a time
  while (client.available()) {
    char c = client.read();
    if (c == '\n') {
      line[len] = '\0';
      handleLine(line);
      len = 0;
    } else if (len < sizeof(line) - 1) {
      line[len++] = c;
    }
  }

  // forward anything typed into the Serial Monitor
  // (set the Serial Monitor's line ending to "Newline")
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialLen > 0) {
        serialLine[serialLen] = '\0';
        sendLine(serialLine);
        serialLen = 0;
      }
    } else if (serialLen < sizeof(serialLine) - 1) {
      serialLine[serialLen++] = c;
    }
  }

  // send the orientation regularly, without blocking the receive loop
  if (millis() - lastSend >= SEND_INTERVAL) {
    lastSend = millis();
    sendOrientation();
  }
}

// average the gyro for ~2 s while the board is still, to cancel its built-in offset
// (without this, the shark slowly spins on its own)
void calibrateGyro() {
  Serial.println("Calibrating gyroscope, keep the board still...");
  const int samples = 200;
  float sum[3] = { 0, 0, 0 };
  int n = 0;
  while (n < samples) {
    if (IMU.gyroscopeAvailable()) {
      float x, y, z;
      IMU.readGyroscope(x, y, z);
      sum[0] += x;
      sum[1] += y;
      sum[2] += z;
      n++;
    }
  }
  for (int i = 0; i < 3; i++) gyroBias[i] = sum[i] / samples;
  Serial.println("  done");
}

// feed every new IMU sample into the filter; call this as often as possible
void updateOrientation() {
  if (IMU.gyroscopeAvailable()) {
    float gx, gy, gz, ax, ay, az;
    IMU.readGyroscope(gx, gy, gz);     // degrees per second
    IMU.readAcceleration(ax, ay, az);  // g
    filter.updateIMU(gx - gyroBias[0], gy - gyroBias[1], gz - gyroBias[2], ax, ay, az);
  }
}

// send "rpy,<roll>,<pitch>,<yaw>" in degrees, the format the web app expects
void sendOrientation() {
  char roll[10], pitch[10], yaw[10], msg[40];
  dtostrf(filter.getRoll(), 1, 1, roll);
  dtostrf(filter.getPitch(), 1, 1, pitch);
  dtostrf(filter.getYaw() - 180, 1, 1, yaw);  // library adds 180; remove it so the start heading is 0
  snprintf(msg, sizeof(msg), "rpy,%s,%s,%s", roll, pitch, yaw);
  sendLine(msg);
}

void handleLine(const char* msg) {
  Serial.print("got: ");
  Serial.println(msg);
}

// send one message to the server; the server splits messages on newlines
void sendLine(const char* msg) {
  if (client.connected()) {
    client.println(msg);
  }
}

void printWifiData() {
  // print your board's IP address:
  IPAddress ip = WiFi.localIP();
  Serial.print("IP Address: ");
  Serial.println(ip);

  // print your MAC address:
  byte mac[6];
  WiFi.macAddress(mac);
  Serial.print("MAC address: ");
  printMacAddress(mac);
}

void printCurrentNet() {
  // print the SSID of the network you're attached to:
  Serial.print("SSID: ");
  Serial.println(WiFi.SSID());

  // print the MAC address of the router you're attached to:
  byte bssid[6];
  WiFi.BSSID(bssid);
  Serial.print("BSSID: ");
  printMacAddress(bssid);

  // print the received signal strength:
  long rssi = WiFi.RSSI();
  Serial.print("signal strength (RSSI):");
  Serial.println(rssi);

  // print the encryption type:
  byte encryption = WiFi.encryptionType();
  Serial.print("Encryption Type:");
  Serial.println(encryption, HEX);
  Serial.println();
}

void printMacAddress(byte mac[]) {
  for (int i = 5; i >= 0; i--) {
    if (mac[i] < 16) {
      Serial.print("0");
    }
    Serial.print(mac[i], HEX);
    if (i > 0) {
      Serial.print(":");
    }
  }
  Serial.println();
}
