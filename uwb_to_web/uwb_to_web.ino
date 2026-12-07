#include <RYUW122.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include "wifi_secrets.h"

// UWB
RYUW122 uwb(&Serial1);
const String UWB_TAG = "TAG00001";  // address set on the tag with AT+ADDRESS
const String UWB_PAYLOAD = "H";

unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 500;

// WiFi
char ssid[] = SECRET_SSID;    // your WPA2 enterprise network SSID (name)
char user[] = SECRET_USER;    // your WPA2 enterprise username
char pass[] = SECRET_PASS;    // your WPA2 enterprise password
int status = WL_IDLE_STATUS;  // the WiFi radio's status
// Jacob's laptop address on eduroam
IPAddress server(10, 20, 123, 75);
WiFiClient client;
// local python server
const int port = 8000;

// A line being built up from a stream, one character at a time (see readLine).
// Each stream needs its own, so a half-finished line from one can't mix with another.
struct LineBuffer {
  char text[64];  // longest line you expect plus 1
  size_t len = 0;
};

LineBuffer serverLine;   // incoming line from the server
LineBuffer monitorLine;  // line typed into the Serial Monitor, to forward to the server
LineBuffer uwbLine;      // incoming line from the RYUW122

void setup() {
  Serial.begin(9600);     // for communicating from arduino to computer through usb
  Serial1.begin(115200);  // for writing data to UWB

  delay(1000);
  // wait until Serial Monitor connects or 3 seconds have passed
  while (!Serial && millis() < 3000);

  // Start UWB module
  if (!uwb.begin()) {
    Serial.println("UWB Initialization failed!");
    while (1);
  }

  Serial.println("Starting WiFi connection attempt");

  // check for the WiFi module:
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("Communication with WiFi module failed!");
    // don't continue
    while (true);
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

  if (!client.connected()) {
    client.stop();
    Serial.println("Connecting to server...");
    if (!client.connect(server, port)) {
      Serial.println("  failed, retrying in 2s");
      delay(2000);
      return;
    }
    Serial.println("  connected");
    serverLine.len = 0;  // drop any half-line left from the old connection
    sendLine("hello from arduino");
  }

  // receive: handle each line the server has sent
  while (readLine(client, serverLine)) {
    handleLine(serverLine.text);
  }

  // forward each line typed into the Serial Monitor to the server
  // (set the Serial Monitor's line ending to "Newline")
  while (readLine(Serial, monitorLine)) {
    sendLine(monitorLine.text);
  }

  // wait for send interval then send query to tag
  if (millis() - lastSend >= SEND_INTERVAL) {
    // String anchorMessage = "AT+ANCHOR_SEND=" + UWB_TAG + "," + String(UWB_PAYLOAD.length()) + "," + UWB_PAYLOAD;
    // Serial1.println(anchorMessage);
    // float distance = uwb.getDistanceFrom(UWB_TAG.c_str(), MeasureUnit::INCHES);
    // format to string and send to python server
    // char arrayStr[12];
    // sprintf_P(arrayStr, "%f", distance);
    // sendLine(arrayStr);
    // (the library also declares a version returning an AnchorResponse struct, but never implements it)
    char reply[13];  // tag's reply payload: up to 12 chars + '\0'
    int distanceCm = 0;
    int rssi = 0;
    if (uwb.anchorSendDataSync(UWB_TAG.c_str(), UWB_PAYLOAD.length(), UWB_PAYLOAD.c_str(),
                               reply, &distanceCm, &rssi)) {
      char msg[16];
      snprintf(msg, sizeof(msg), "%.1f", distanceCm / 2.54);  // module reports cm; send inches
      sendLine(msg);
    } else {
      sendLine("anchor response failed");
    }
    // reset counter
    lastSend = millis();
  }

  // // show each line from the UWB module, and forward it to the server
  // while (readLine(Serial1, uwbLine)) {
  //   Serial.println(uwbLine.text);
  //   sendLine(uwbLine.text.c_str());
  // }
}

// Read characters from `in` into `buf` until a line is complete.
// Returns true when buf.text holds a whole line (line ending removed); call again for the next one.
// Returns false once `in` has nothing more to read; a half-finished line stays in `buf` for next time.
// Works with anything that reads like a stream: Serial, Serial1, or the WiFi client.
bool readLine(Stream& in, LineBuffer& buf) {
  while (in.available()) {
    char c = in.read();
    if (c == '\n' || c == '\r') {
      if (buf.len > 0) {  // skip empty lines (e.g. the \n after a \r)
        buf.text[buf.len] = '\0';
        buf.len = 0;  // start fresh next call; text keeps this line until then
        return true;
      }
    } else if (buf.len < sizeof(buf.text) - 1) {  // leave room for the '\0'; drop extra chars
      buf.text[buf.len++] = c;
    }
  }
  return false;
}

// send one message to the server; the server splits messages on newlines
// (one write per message: println would send the text and the newline as two tiny packets,
// which TCP can hold back and deliver in bursts)
void sendLine(const char* msg) {
  if (client.connected()) {
    char buf[80];
    int n = snprintf(buf, sizeof(buf), "%s\n", msg);
    client.write((const uint8_t*)buf, min(n, (int)sizeof(buf) - 1));
  }
}

void handleLine(const char* msg) {
  Serial.print("got: ");
  Serial.println(msg);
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
