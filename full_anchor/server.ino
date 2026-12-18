// UDP link to the Python server: each message is one packet holding one line.
//
// UDP rather than TCP: TCP held small messages back and delivered them in clumps
// (100-200 ms gaps), and after a lost packet it held everything for 1-2 s until the
// resend arrived. With UDP each message goes out right away, and a lost one is simply
// skipped; the next orientation message arrives 40 ms later anyway.
//
// The server also sends lines back on this link: gamepad commands, as "shark,..." lines
// (see shark.ino). Since this board sends first, the network lets the server's replies through.

// Jacob's laptop address on the WiFi network (sandbox370)
IPAddress server(SECRET_SERVER_IP);
const int port = 8000;       // server.py listens here
const int localPort = 8002;  // we listen here for messages from the server
WiFiUDP udp;
bool udpStarted = false;
unsigned long udpRetryAt = 0;  // when to try opening the socket again after a failure

// Call every loop. Opens the UDP socket when needed and handles each message the server has sent.
// Never blocks: if the socket can't be opened, it tries again 2 s later.
void updateServer() {
  if (!udpStarted) {
    if ((long)(millis() - udpRetryAt) < 0) return;
    if (!udp.begin(localPort)) {
      Serial.println("Couldn't open UDP socket, retrying in 2s");
      udpRetryAt = millis() + 2000;
      return;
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
}

// Close the socket so updateServer opens a fresh one (after Wi-Fi reconnects).
void restartServer() {
  udp.stop();
  udpStarted = false;
}

// send one message to the server as a single packet
// (the newline isn't needed with UDP, but keeps each packet a complete line)
void sendLine(const char* msg) {
  if (!udpStarted) return;
  char buf[220];  // room for the shark's state reply, the longest message
  int n = snprintf(buf, sizeof(buf), "%s\n", msg);
  udp.beginPacket(server, port);
  udp.write((const uint8_t*)buf, min(n, (int)sizeof(buf) - 1));
  udp.endPacket();
}

void handleLine(const char* msg) {
  if (strncmp(msg, "shark,", 6) == 0) {
    handleSharkPacket(msg + 6);  // gamepad command or heartbeat (shark.ino)
    return;
  }
  Serial.print("got: ");
  Serial.println(msg);
}
