// TCP connection to the Python server: connecting, receiving lines, sending lines.

// Jacob's laptop address on eduroam
IPAddress server(SECRET_SERVER_IP);
WiFiClient client;
// local python server
const int port = 8000;

LineBuffer serverLine;   // incoming line from the server
LineBuffer monitorLine;  // line typed into the Serial Monitor, to forward to the server

// Call every loop. Connects (or reconnects) to the server, handles each line the server
// has sent, and forwards lines typed into the Serial Monitor.
// Returns false if there is no connection yet.
bool updateServer() {
  if (!client.connected()) {
    client.stop();
    Serial.println("Connecting to server...");
    if (!client.connect(server, port)) {
      Serial.println("  failed, retrying in 2s");
      delay(2000);
      return false;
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

  return true;
}

// send one message to the server; the server splits messages on newlines
// (one write per message: println would send the text and the newline as two tiny packets,
// which TCP can hold back and deliver in bursts)
// void sendLine(const char* msg) {
//   if (client.connected()) {
//     char buf[80];
//     int n = snprintf(buf, sizeof(buf), "%s\n", msg);
//     client.write((const uint8_t*)buf, min(n, (int)sizeof(buf) - 1));
//   }
// }
void sendLine(const char* msg) {
  if (client.connected()) {
    char buf[80];
    int n = snprintf(buf, sizeof(buf), "%s\n", msg);
    unsigned long t = millis();
    client.write((const uint8_t*)buf, min(n, (int)sizeof(buf) - 1));
    unsigned long took = millis() - t;
    if (took > 20) {
      Serial.print("slow write: ");
      Serial.print(took);
      Serial.println(" ms");
    }
  }
}

void handleLine(const char* msg) {
  Serial.print("got: ");
  Serial.println(msg);
}
