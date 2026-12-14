// Main tab. The Arduino IDE joins every .ino in this folder into one file before compiling:
// this one first, then the others in alphabetical order (gyro, server, shark, uwb, wifi).
// So: all #includes and shared types live here, and each tab's globals are only used
// by functions in that same tab. Functions can be called from any tab.
#include <RYUW122.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include "wifi_secrets.h"
#include <Arduino_LSM6DS3.h>  // the Nano 33 IoT's built-in gyroscope + accelerometer
#include <MadgwickAHRS.h>     // combines gyro + accel into a stable orientation

void setup() {
  startShark();           // first, so the motors are held off while everything else starts
  Serial.begin(9600);     // for communicating from arduino to computer through usb
  Serial1.begin(115200);  // for writing data to UWB

  delay(1000);
  // wait until Serial Monitor connects or 3 seconds have passed
  while (!Serial && millis() < 3000);

  printSharkHelp();
  startUwb();
  startGyro();
  connectWifi();
}

void loop() {
  updateShark();   // first, and never skipped: the motor timing must keep running
  updateWifi();
  updateServer();
  updateUwb();
  updateGyro();
}
