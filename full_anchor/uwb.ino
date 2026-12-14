// RYUW122 UWB module (on Serial1): asks the tag for its distance and sends it to the server.
//
// Non-blocking, using the library's asynchronous pieces instead of anchorSendDataSync
// (which waits up to 2 s for the tag and stalls the gyro meanwhile):
//   uwb.anchorSendData()   sends the query; waits only for the module's quick "+OK"
//   uwb.loop()             reads the module's replies as they arrive, and for each
//                          +ANCHOR_RCV calls onUwbReply (registered in startUwb)

RYUW122 uwb(&Serial1);
const char UWB_TAG[] = "TAG00001";  // address set on the tag with AT+ADDRESS
const char UWB_PAYLOAD[] = "H";

const unsigned long UWB_SEND_INTERVAL = 500;   // ms between queries
const unsigned long UWB_TIMEOUT = 400;         // ms to wait for the tag before giving up
const unsigned long UWB_RETRY_INTERVAL = 5000; // ms before trying again if the module didn't answer

unsigned long uwbLastSend = 0;                     // when the current/last query was sent
unsigned long uwbNextDelay = UWB_SEND_INTERVAL;    // how long after uwbLastSend to send the next one
bool uwbWaiting = false;  // true while a query is out and we haven't heard back

// Call once from setup(), after Serial1.begin(). Halts if the module doesn't respond.
void startUwb() {
  if (!uwb.begin()) {
    Serial.println("UWB Initialization failed!");
    while (1);
  }
  uwb.onAnchorReceive(onUwbReply);
}

// Call every loop. Never waits for the tag: each call does whichever of these is due.
void updateUwb() {
  // 1. let the library read any reply that has arrived (calls onUwbReply)
  uwb.loop();

  // 2. give up on the tag if it hasn't answered in time
  if (uwbWaiting && millis() - uwbLastSend >= UWB_TIMEOUT) {
    sendUwbDistance(-1);
  }

  // 3. send the next query when it's time
  if (!uwbWaiting && millis() - uwbLastSend >= uwbNextDelay) {
    uwbLastSend = millis();
    if (uwb.anchorSendData(UWB_TAG, strlen(UWB_PAYLOAD), UWB_PAYLOAD)) {
      uwbWaiting = true;
      uwbNextDelay = UWB_SEND_INTERVAL;
    } else {
      // the module itself didn't answer (unplugged, unpowered, stuck). anchorSendData
      // has just waited the library's 2 s for "+OK" (that limit can't be changed from
      // here), so back off instead of losing 2 s of gyro time on every query
      Serial.println("UWB module not answering, retrying in 5 s");
      sendUwbDistance(-1);
      uwbNextDelay = UWB_RETRY_INTERVAL;
    }
  }
}

// Called by uwb.loop() for each +ANCHOR_RCV line: a tag answered a query.
// (the library decides these parameters; we only use the tag address and distance)
void onUwbReply(const char* tagAddress, int payloadLength, const char* tagData, int distanceCm, int rssi) {
  if (!uwbWaiting || strcmp(tagAddress, UWB_TAG) != 0) return;  // late, or another tag
  sendUwbDistance(distanceCm);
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
