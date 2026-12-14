// RYUW122 UWB module (on Serial1): asks the tag for its distance and sends it to the server.

RYUW122 uwb(&Serial1);
const String UWB_TAG = "TAG00001";  // address set on the tag with AT+ADDRESS
const String UWB_PAYLOAD = "H";

unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 500;

LineBuffer uwbLine;  // incoming line from the RYUW122

// Call once from setup(), after Serial1.begin(). Halts if the module doesn't respond.
void startUwb() {
  if (!uwb.begin()) {
    Serial.println("UWB Initialization failed!");
    while (1);
  }
}

// Call every loop. Every SEND_INTERVAL ms, queries the tag and sends the distance in inches.
void updateUwb() {
  if (millis() - lastSend >= SEND_INTERVAL) {
    // the github shows a simpler override of this method, but only this version seems to work, which requires these params
    char reply[13];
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
}
