#include <SPI.h>
#include <WiFiNINA.h>
#include "wifi_secrets.h"

char ssid[] = SECRET_SSID;    // your WPA2 enterprise network SSID (name)
char user[] = SECRET_USER;    // your WPA2 enterprise username
char pass[] = SECRET_PASS;    // your WPA2 enterprise password
int status = WL_IDLE_STATUS;  // the WiFi radio's status
WiFiServer server(80);

void setup() {
  //Initialize serial and wait for port to open:
  Serial.begin(9600);
  pinMode(9, OUTPUT);  // set the LED pin mode

  while (!Serial) {
    ;  // wait for serial port to connect. Needed for native USB port only
  }

  // check for the WiFi module:
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("Communication with WiFi module failed!");
    // don't continue
    while (true);
  }

  String fv = WiFi.firmwareVersion();
  if (fv < WIFI_FIRMWARE_LATEST_VERSION) {
    Serial.println("Please upgrade the firmware");
  }

  // // attempt to connect to WiFi network:
  // while (status != WL_CONNECTED) {
  //   Serial.print("Attempting to connect to WPA SSID: ");
  //   Serial.println(ssid);
  //   WiFi.beginEnterprise(ssid, user, pass);
  //
  //   // poll for up to 20 seconds instead of blindly waiting
  //   unsigned long start = millis();
  //   do {
  //     delay(500);
  //     status = WiFi.status();
  //   } while (status != WL_CONNECTED && millis() - start < 20000);
  //
  //   Serial.print("Status: ");
  //   Serial.println(status);
  //
  //   if (status != WL_CONNECTED) {
  //     WiFi.disconnect();  // clear the failed attempt
  //     WiFi.end();         // reset the NINA module
  //     delay(5000);        // back off so the auth server doesn't throttle us
  //   }
  // }
  Serial.print("Firmware: ");
  Serial.println(fv);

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

  while (status != WL_CONNECTED) {
    Serial.print("Attempting to connect to WPA SSID: ");
    Serial.println(ssid);
    WiFi.beginEnterprise(ssid, user, pass);

    // poll for up to 20 seconds instead of blindly waiting
    unsigned long start = millis();
    do {
      delay(500);
      status = WiFi.status();
    } while (status != WL_CONNECTED && millis() - start < 20000);

    Serial.print("Status: ");
    Serial.println(status);

    if (status != WL_CONNECTED) {
      WiFi.disconnect();  // clear the failed attempt
      WiFi.end();         // reset the NINA module
      delay(5000);        // back off so the auth server doesn't throttle us
    }
  }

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
      delay(5000);  // back off so the auth server doesn't throttle us
    }
  }
  // while (status != WL_CONNECTED) {
  //   Serial.print("Attempting to connect to WPA SSID: ");
  //   Serial.println(ssid);
  //   // Connect to WPA2 enterprise network:
  //   // - You can optionally provide additional identity and CA cert (string) parameters if your network requires them:
  //   //      WiFi.beginEnterprise(ssid, user, pass, identity, caCert)
  //   status = WiFi.beginEnterprise(ssid, user, pass);
  //
  //   // wait 10 seconds for connection:
  //   delay(10000);
  //   Serial.println(status);
  // }

  // you're connected now, so print out the data:
  Serial.print("You're connected to the network");
  server.begin();  // start the web server on port 80
  printCurrentNet();
  printWifiData();
}

void loop() {
  static unsigned long lastCheck = 0;
  static unsigned long lastReconnect = 0;
  if (millis() - lastCheck > 5000) {  // check the connection every 5 seconds
    lastCheck = millis();
    int prevStatus = status;
    status = WiFi.status();
    Serial.print("status=");
    Serial.print(status);
    Serial.print(" reason=");
    Serial.print(WiFi.reasonCode());
    Serial.print(" RSSI=");
    Serial.println(WiFi.RSSI());

    if (status == WL_CONNECTED && prevStatus != WL_CONNECTED) {
      Serial.println("WiFi reconnected");
      printWifiData();  // IP may have changed
    } else if (status != WL_CONNECTED && millis() - lastReconnect > 30000) {
      // only retry every 30s so we don't interrupt an attempt that's still in progress
      lastReconnect = millis();
      Serial.println("WiFi lost, reconnecting...");
      WiFi.beginEnterprise(ssid, user, pass);
    }
  }

  WiFiClient client = server.available();  // listen for incoming clients
  if (client) {                            // if you get a client,
    Serial.println("new client");          // print a message out the serial port
    String currentLine = "";               // make a String to hold incoming data from the client
    while (client.connected()) {           // loop while the client's connected
      if (client.available()) {            // if there's bytes to read from the client,
        char c = client.read();            // read a byte, then
        Serial.write(c);                   // print it out to the serial monitor
        if (c == '\n') {                   // if the byte is a newline character

          // if the current line is blank, you got two newline characters in a row.
          // that's the end of the client HTTP request, so send a response:
          if (currentLine.length() == 0) {
            // HTTP headers always start with a response code (e.g. HTTP/1.1 200 OK)
            // and a content-type so the client knows what's coming, then a blank line:
            client.println("HTTP/1.1 200 OK");
            client.println("Content-type:text/html");
            client.println();

            // the content of the HTTP response follows the header:
            client.print("Click <a href=\"/H\">here</a> turn the LED on pin 9 on<br>");
            client.print("Click <a href=\"/L\">here</a> turn the LED on pin 9 off<br>");

            // The HTTP response ends with another blank line:
            client.println();
            // break out of the while loop:
            break;
          } else {  // if you got a newline, then clear currentLine:
            currentLine = "";
          }
        } else if (c != '\r') {  // if you got anything else but a carriage return character,
          currentLine += c;      // add it to the end of the currentLine
        }

        // Check to see if the client request was "GET /H" or "GET /L":
        if (currentLine.endsWith("GET /H")) {
          digitalWrite(9, HIGH);  // GET /H turns the LED on
        }
        if (currentLine.endsWith("GET /L")) {
          digitalWrite(9, LOW);  // GET /L turns the LED off
        }
      }
    }
    // close the connection:
    client.stop();
    Serial.println("client disconnected");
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
