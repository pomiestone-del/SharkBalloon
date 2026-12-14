// Joining the WPA2 enterprise WiFi network (eduroam), reconnecting if it drops, and printing connection info.
// The onboard orange L LED is on while connected.

char ssid[] = SECRET_SSID;    // your WPA2 enterprise network SSID (name)
char user[] = SECRET_USER;    // your WPA2 enterprise username
char pass[] = SECRET_PASS;    // your WPA2 enterprise password
int status = WL_IDLE_STATUS;  // the WiFi radio's status
unsigned long wifiLastCheck = 0;

// Wi-Fi power-save mode: lower average current, which leaves headroom for motor surges
// (fewer brownout resets), at the cost of slightly slower replies to the server
const bool WIFI_LOW_POWER = true;

// Call once from setup(). Blocks until connected, retrying with backoff.
void connectWifi() {
  Serial.println("Starting WiFi connection attempt");
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  status = WiFi.status();  // may be called again after the connection dropped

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
    if (WIFI_LOW_POWER) WiFi.lowPowerMode();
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
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.print("You're connected to the network");
  printCurrentNet();
  printWifiData();
}

// Call every loop. Checks the connection once a second; if it dropped, stops the motors
// (reconnecting blocks the loop, so the motor timing can't run) and reconnects.
void updateWifi() {
  if (millis() - wifiLastCheck < 1000) return;
  wifiLastCheck = millis();
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.println("WiFi connection lost, stopping motors and reconnecting");
  stopAll();
  restartServer();
  WiFi.disconnect();
  connectWifi();
}

// For the Serial Monitor's i command
void printWifiStatus() {
  if (WiFi.status() == WL_CONNECTED) {
    printCurrentNet();
    printWifiData();
  } else {
    Serial.print("WiFi not connected (status ");
    Serial.print(WiFi.status());
    Serial.print("), target network: ");
    Serial.println(ssid);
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
