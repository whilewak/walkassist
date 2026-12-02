// WALKASSIST - 100 Hz dual-IMU + FSR 1 Hz gait feature streamer for ML training.
// Uses the exact same gait_features.h math as walkassist.ino to prevent train/serve mismatch.
//
// CSV columns:
//   gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok
//
// Serial commands:
//   c  re-measure gyro bias (hold cane still for 2 s)
//   h  reprint CSV header

#include <Wire.h>
#include <cane_imu.h>
#include <cane_touch.h>
#include <gait_features.h>

const uint8_t GRIP_PIN = A0;
const uint32_t SAMPLE_PERIOD_US = 10000;  // 100 Hz
const uint32_t I2C_CLOCK_HZ = 100000;
const uint8_t TIP_FAILS_BEFORE_LOST = 10;
const uint32_t TIP_RETRY_MS = 1000;

Lsm6ds3 handleImu;
Mpu6050 tipImu;
TouchSensor grip;
GaitFeatureExtractor extractor;

bool handleOk = false, tipOk = false;
float handleBias[3] = {0, 0, 0}, tipBias[3] = {0, 0, 0};
uint32_t nextSampleUs = 0, lastTipRetryMs = 0;
uint8_t tipFails = 0;

void printHeader() {
  Serial.println("gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok");
}

void calibrateGyroBias() {
  Serial.println("# keep cane still for 2 s...");
  float hs[3] = {0, 0, 0}, ts[3] = {0, 0, 0};
  int hn = 0, tn = 0;
  for (int i = 0; i < 200; i++) {
    ImuSample s;
    if (handleOk && handleImu.read(s)) { hs[0] += s.gx; hs[1] += s.gy; hs[2] += s.gz; hn++; }
    if (tipOk && tipImu.read(s)) { ts[0] += s.gx; ts[1] += s.gy; ts[2] += s.gz; tn++; }
    delay(10);
  }
  for (int k = 0; k < 3; k++) {
    if (hn) handleBias[k] = hs[k] / hn;
    if (tn) tipBias[k] = ts[k] / tn;
  }
}

void handleSerialCommands() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'c') {
      calibrateGyroBias();
      nextSampleUs = micros();
    } else if (c == 'h') {
      printHeader();
    }
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}

  Wire.begin();
  Wire.setClock(I2C_CLOCK_HZ);
  grip.begin(GRIP_PIN);
  pinMode(LED_BUILTIN, OUTPUT);

  handleOk = handleImu.begin();
  tipOk = tipImu.begin();
  if (!handleOk) {
    Serial.println("# ERR:HANDLE_IMU_FAIL");
    while (1) {}
  }
  calibrateGyroBias();
  Serial.println("# READY");
  printHeader();
  nextSampleUs = micros();
}

void loop() {
  handleSerialCommands();
  grip.update();
  digitalWrite(LED_BUILTIN, grip.touched() ? HIGH : LOW);

  if ((int32_t)(micros() - nextSampleUs) < 0) return;
  nextSampleUs += SAMPLE_PERIOD_US;
  if ((int32_t)(micros() - nextSampleUs) > (int32_t)SAMPLE_PERIOD_US) {
    nextSampleUs = micros() + SAMPLE_PERIOD_US;
  }

  ImuSample h = {0, 0, 0, 0, 0, 0}, t = {0, 0, 0, 0, 0, 0};
  bool hRead = handleOk && handleImu.read(h);
  bool tRead = tipOk && tipImu.read(t);

  if (tipOk) {
    if (tRead) tipFails = 0;
    else if (++tipFails >= TIP_FAILS_BEFORE_LOST) tipOk = false;
  } else if (millis() - lastTipRetryMs > TIP_RETRY_MS) {
    lastTipRetryMs = millis();
    if (tipImu.begin()) { tipOk = true; tipFails = 0; }
  }

  if (hRead) { h.gx -= handleBias[0]; h.gy -= handleBias[1]; h.gz -= handleBias[2]; }
  if (tRead) { t.gx -= tipBias[0]; t.gy -= tipBias[1]; t.gz -= tipBias[2]; }

  float feats[GAIT_NUM_FEATURES];
  if (extractor.update(millis(), h, hRead, t, tRead, feats)) {
    Serial.print(grip.touched() ? 1 : 0); Serial.print(',');
    Serial.print(grip.pressure()); Serial.print(',');
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      Serial.print(feats[i], 3);
      Serial.print(',');
    }
    Serial.println(tRead ? 1 : 0);
  }
}
