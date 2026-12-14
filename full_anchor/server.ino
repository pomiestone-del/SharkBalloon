// UDP link to the Python server: each message is one packet holding one line.
//
// UDP rather than TCP: TCP held small messages back and delivered them in clumps
// (100-200 ms gaps), and after a lost packet it held everything for 1-2 s until the
// resend arrived. With UDP each message goes out right away, and a lost one is simply
// skipped; the next orientation message arrives 40 ms later anyway.

// Jacob's laptop address on eduroam
IPAddress server(SECRET_SERVER_IP);
const int port = 8000;       // server.py listens here
const int localPort = 8002;  // we listen here for messages from the server
WiFiUDP udp;
bool udpStarted = false;

LineBuffer monitorLine;  // line typed into the Serial Monitor, to forward to the server

// Call every loop. Opens the UDP socket the first time, handles each message the server
// has sent, and forwards lines typed into the Serial Monitor.
// Returns false if the socket couldn't be opened yet.
bool updateServer() {
  if (!udpStarted) {
    if (!udp.begin(localPort)) {
      Serial.println("Couldn't open UDP socket, retrying in 2s");
      delay(2000);
      return false;
    }
    udpStarted = true;
    Serial.println("UDP ready");
    sendLine("hello from arduino");
  }

  // receive: each packet from the server is one line
  while (udp.parsePacket() > 0) {
    char text[64];
    int n = udp.read((unsigned char*)text, sizeof(text) - 1);  // longer packets are cut off
    if (n < 0) n = 0;
    while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r')) n--;  // drop line ending
    text[n] = '\0';
    if (n > 0) handleLine(text);
  }

  // forward each line typed into the Serial Monitor to the server
  // (set the Serial Monitor's line ending to "Newline")
  while (readLine(Serial, monitorLine)) {
    sendLine(monitorLine.text);
  }

  return true;
}

// send one message to the server as a single packet
// (the newline isn't needed with UDP, but keeps each packet a complete line)
void sendLine(const char* msg) {
  if (!udpStarted) return;
  char buf[80];
  int n = snprintf(buf, sizeof(buf), "%s\n", msg);
  udp.beginPacket(server, port);
  udp.write((const uint8_t*)buf, min(n, (int)sizeof(buf) - 1));
  udp.endPacket();
}

void handleLine(const char* msg) {
  Serial.print("got: ");
  Serial.println(msg);
}
