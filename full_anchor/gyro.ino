Madgwick filter;
const float IMU_RATE = 104.0;            // Hz, the LSM6DS3 library's sample rate
const unsigned long GYRO_SEND_INTERVAL = 40;  // ms between orientation messages (25 per second)
float gyroBias[3] = { 0, 0, 0 };         // gyro reading while still, subtracted from every sample
unsigned long gyroLastSend = 0;              // when we last sent an orientation message

void startGyro() {
  if (!IMU.begin()) {
    Serial.println("Failed to initialize IMU!");
    while (true);
  }
  calibrateGyro();
  filter.begin(IMU_RATE);
}

void updateGyro() {
  updateOrientation();
  
  if (millis() - gyroLastSend >= GYRO_SEND_INTERVAL) {
    gyroLastSend = millis();
    sendOrientation();
  }
}

// average the gyro for ~2 s while the board is still, to cancel its built-in offset
// (without this, the shark slowly spins on its own)
void calibrateGyro() {
  Serial.println("Calibrating gyroscope, keep the board still...");
  const int samples = 200;
  float sum[3] = { 0, 0, 0 };
  int n = 0;
  while (n < samples) {
    if (IMU.gyroscopeAvailable()) {
      float x, y, z;
      IMU.readGyroscope(x, y, z);
      sum[0] += x;
      sum[1] += y;
      sum[2] += z;
      n++;
    }
  }
  for (int i = 0; i < 3; i++) gyroBias[i] = sum[i] / samples;
  Serial.println("  done");
}

// feed every new IMU sample into the filter; call this as often as possible
void updateOrientation() {
  if (IMU.gyroscopeAvailable()) {
    float gx, gy, gz, ax, ay, az;
    IMU.readGyroscope(gx, gy, gz);     // degrees per second
    IMU.readAcceleration(ax, ay, az);  // g
    filter.updateIMU(gx - gyroBias[0], gy - gyroBias[1], gz - gyroBias[2], ax, ay, az);
  }
}


// send "rpy,<roll>,<pitch>,<yaw>" in degrees, the format the web app expects
void sendOrientation() {
  char msg[40];
  snprintf(msg, sizeof(msg), "rpy,%.1f,%.1f,%.1f",
    filter.getRoll(), filter.getPitch(), filter.getYaw() - 180);
  sendLine(msg);
}
