// RYUW122 UWB module (on Serial1): asks the tag for its distance and sends it to the server.
//
// Non-blocking: updateUwb() sends the query and returns right away. Later calls read the
// module's reply line by line as it arrives, so the gyro keeps running while we wait.

RYUW122 uwb(&Serial1);
const char UWB_TAG[] = "TAG00001";  // address set on the tag with AT+ADDRESS
const char UWB_PAYLOAD[] = "H";

const unsigned long UWB_SEND_INTERVAL = 500;  // ms between queries
const unsigned long UWB_TIMEOUT = 400;        // ms to wait for the tag before giving up

unsigned long uwbLastSend = 0;  // when the current/last query was sent
bool uwbWaiting = false;        // true while a query is out and we haven't heard back

LineBuffer uwbLine;  // incoming line from the RYUW122

// Call once from setup(), after Serial1.begin(). Halts if the module doesn't respond.
void startUwb() {
  if (!uwb.begin()) {
    Serial.println("UWB Initialization failed!");
    while (1);
  }
}

// Call every loop. Never waits: each call does whichever of these is due.
void updateUwb() {
  // 1. handle every line the module has sent since the last call
  while (readLine(Serial1, uwbLine)) {
    if (uwbWaiting) handleUwbLine(uwbLine.text);
  }

  // 2. give up on the tag if it hasn't answered in time
  if (uwbWaiting && millis() - uwbLastSend >= UWB_TIMEOUT) {
    sendUwbDistance(-1);
  }

  // 3. send the next query when it's time
  if (!uwbWaiting && millis() - uwbLastSend >= UWB_SEND_INTERVAL) {
    char cmd[48];
    snprintf(cmd, sizeof(cmd), "AT+ANCHOR_SEND=%s,%d,%s", UWB_TAG, (int)strlen(UWB_PAYLOAD), UWB_PAYLOAD);
    Serial1.println(cmd);
    uwbLastSend = millis();
    uwbWaiting = true;
  }
}

// One line from the module. The one we want looks like
//   +ANCHOR_RCV=<tag>,<payload length>,<payload>,<distance>,<rssi>
// "+OK" only means the module accepted the command, so it's ignored.
void handleUwbLine(const char* line) {
  if (strncmp(line, "+ERR", 4) == 0) {  // module rejected the command
    sendUwbDistance(-1);
    return;
  }
  if (strncmp(line, "+ANCHOR_RCV=", 12) != 0) return;

  const char* p = line + 12;
  size_t tagLen = strlen(UWB_TAG);
  if (strncmp(p, UWB_TAG, tagLen) != 0 || p[tagLen] != ',') return;  // a different tag

  // skip the tag, payload length and payload fields to reach the distance
  for (int i = 0; i < 3; i++) {
    p = strchr(p, ',');
    if (!p) return;  // malformed line
    p++;
  }
  sendUwbDistance(atoi(p));  // atoi stops at any unit text after the number
}

// Send "uwb,<tag>,<cm>" to the server, or "uwb,<tag>,none" if cm is negative,
// and mark the query as finished.
void sendUwbDistance(int cm) {
  char msg[32];
  if (cm >= 0) {
    snprintf(msg, sizeof(msg), "uwb,%s,%d", UWB_TAG, cm);
  } else {
    snprintf(msg, sizeof(msg), "uwb,%s,none", UWB_TAG);
  }
  sendLine(msg);
  uwbWaiting = false;
}
