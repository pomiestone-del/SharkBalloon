// Main tab. The Arduino IDE joins every .ino in this folder into one file before compiling:
// this one first, then the others in alphabetical order (lines, server, uwb, wifi).
// So: all #includes and shared types live here, and each tab's globals are only used
// by functions in that same tab. Functions can be called from any tab.
#include <RYUW122.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include "wifi_secrets.h"
#include <Arduino_LSM6DS3.h>  // the Nano 33 IoT's built-in gyroscope + accelerometer
#include <MadgwickAHRS.h>     // combines gyro + accel into a stable orientation

// A line being built up from a stream, one character at a time (see readLine in lines.ino).
// Each stream needs its own, so a half-finished line from one can't mix with another.
// (Defined here rather than in lines.ino because function prototypes that use it are
// placed before setup(), so the type has to exist by then.)
struct LineBuffer {
  char text[64];  // longest line you expect plus 1
  size_t len = 0;
};

void setup() {
  Serial.begin(9600);     // for communicating from arduino to computer through usb
  Serial1.begin(115200);  // for writing data to UWB

  delay(1000);
  // wait until Serial Monitor connects or 3 seconds have passed
  while (!Serial && millis() < 3000);

  startUwb();
  startGyro();
  connectWifi();
}

void loop() {
  if (!updateServer()) {
    return;  // not connected to the server yet; try again next loop
  }
  updateUwb();
  updateGyro();
}
