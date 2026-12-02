// WALKASSIST - main firmware (demo version).
//
// Reads both IMUs (handle LSM6DS3, tip MPU-6050) and the grip FSR at 100 Hz, and
// runs the cane's brain (cane_brain.h): step detection, personal baseline, risk
// score, fall / dropped-cane detection. Output: RGB LED + passive buzzer.
//
// Wiring: docs/circuit.svg. Settings for our hardware are just below.
//
// ---- Demo script ----
//  0. Power on with the cane STILL and UPRIGHT for 2 s (gyro offsets + the tip's g-force offset). LED: a green blip every 2 s.
//  1. Grip and walk normally: LED blinks green while it learns your rhythm
//     (DEMO_CALIBRATE_MS, 30 s). Double beep + steady green = done; DOUBLE TAP to accept.
//  2. Walk unsteadily (irregular rhythm): LED amber + soft ticks at your own cadence.
//  3. Keep walking badly: after ~8 s at a high score, LED red + stop-and-rest beeps.
//     Double tap = "I'm OK" (resets the score).
//  4. Let go of the cane so it falls: locator chirps + yellow blinking. Grip to stop.
//  5. Lay the cane down while still gripping it: fall countdown (beeps speed up,
//     red flashing). Double tap cancels; otherwise after 15 s: alarm.
//     (After 4 or 5, stand the cane upright for a second to re-arm.)
//
// ---- Serial Monitor (115200) commands, type a key + Enter ----
//   v  status line every second on/off     r  re-calibrate      x  reset to normal
//   +  /  -  strike threshold up / down (if steps are missed: lower it)
//   ]  /  [  impact threshold up / down    p  print settings     ?  help
//   o  "I'm OK" (same as a double tap)
// Events (calibrated, level changes, falls, drops...) always print.
//
// ---- Phone page (phone.ino) ----
// With PHONE_PAGE = true the cane makes its own WiFi network. On the phone, join
// PHONE_SSID with PHONE_PASSWORD, then open http://192.168.4.1 in Safari: live
// status, walk stats, a risk-score chart, events, and the same buttons as above.
// Set PHONE_PAGE = false if WiFi misbehaves; WiFi also uses more battery.

#include <Wire.h>
#include <cane_imu.h>
#include <cane_touch.h>
#include <cane_output.h>
#include <cane_brain.h>
#include <WiFiNINA.h>       // phone page (phone.ino)
#include "phone_page.h"

// ---- hardware / demo settings ----
const uint8_t GRIP_PIN = A0;
const uint8_t BUZZER_PIN = 4, LED_R = 5, LED_G = 6, LED_B = 9;
const bool COMMON_ANODE = true;        // our RGB LED
const bool PASSIVE_BUZZER = true;      // our buzzer
const uint16_t BUZZER_PITCH = 2700;    // set to the loudest pitch (output_test [ ])
const uint32_t DEMO_CALIBRATE_MS = 30000;  // real use: 300000 (5 min)
const bool PHONE_PAGE = true;              // false: WiFi off, no phone page
const char* const PHONE_SSID = "WALKASSIST";
const char* const PHONE_PASSWORD = "walkassist";   // at least 8 characters

const uint32_t SAMPLE_PERIOD_US = 10000;   // 100 Hz
const uint32_t I2C_CLOCK_HZ = 100000;
const uint8_t TIP_FAILS_BEFORE_LOST = 10;
const uint32_t TIP_RETRY_MS = 1000;

Lsm6ds3 handleImu;
Mpu6050 tipImu;
TouchSensor grip;
CaneOutput out;
CaneBrain brain;

bool handleOk = false, tipOk = false;
float handleBias[3] = {0, 0, 0}, tipBias[3] = {0, 0, 0};
AccelOffsetFix handleFix, tipFix;   // resting g-force error, measured at boot
uint32_t nextSampleUs = 0, lastTipRetryMs = 0, nextStatusMs = 0;
uint8_t tipFailsInRow = 0;
Gesture pendingGesture = GESTURE_NONE;
bool verbose = true;

void logEvent(const char* m) {
  Serial.print("# ");
  Serial.print(millis() / 1000.0, 1);
  Serial.print(" s  ");
  Serial.println(m);
  phoneEvent(m);
}

// ------------------------------------------------------------------ setup --
void setup() {
  Serial.begin(115200);
  uint32_t start = millis();
  while (!Serial && millis() - start < 3000) {}   // don't hang on battery

  Wire.begin();
  Wire.setClock(I2C_CLOCK_HZ);
  grip.begin(GRIP_PIN);
  out.begin(BUZZER_PIN, LED_R, LED_G, LED_B, COMMON_ANODE, PASSIVE_BUZZER);
  out.setPitch(BUZZER_PITCH);

  handleOk = handleImu.begin();
  tipOk = tipImu.begin();
  Serial.println("WALKASSIST demo firmware");
  Serial.print("handle IMU: "); Serial.println(handleOk ? "OK" : "NOT FOUND");
  Serial.print("tip IMU:    "); Serial.println(tipOk ? "OK" : "NOT FOUND (steps from the handle IMU)");

  out.setLight(Light::YELLOW);
  out.update();
  calibrateGyroBias();

  brain.log = logEvent;
  brain.cfg.calibrateMs = DEMO_CALIBRATE_MS;
  brain.begin(&out, millis());
  phoneBegin();
  printHelp();
  nextSampleUs = micros();
}

// ------------------------------------------------------------------- loop --
void loop() {
  handleSerialCommands();
  phoneUpdate();

  // Grip and gestures every pass (tap timing); LED + buzzer every pass (smooth sound).
  Gesture g = grip.update();
  if (g != GESTURE_NONE) {
    pendingGesture = g;
    logEvent(g == GESTURE_DOUBLE_TAP ? "gesture: double tap" : "gesture: triple tap");
  }
  out.update();

  if ((int32_t)(micros() - nextSampleUs) < 0) return;
  nextSampleUs += SAMPLE_PERIOD_US;
  if ((int32_t)(micros() - nextSampleUs) > (int32_t)SAMPLE_PERIOD_US) nextSampleUs = micros() + SAMPLE_PERIOD_US;
  uint32_t now = millis();

  ImuSample h = {0, 0, 0, 0, 0, 0}, t = {0, 0, 0, 0, 0, 0};
  bool hRead = handleOk && handleImu.read(h);
  bool tRead = tipOk && tipImu.read(t);
  trackTipHealth(tRead);
  if (hRead) { removeBias(h, handleBias); handleFix.apply(h); }
  if (tRead) { removeBias(t, tipBias); tipFix.apply(t); }

  brain.update(now, h, hRead, t, tRead, grip.touched(), pendingGesture);
  pendingGesture = GESTURE_NONE;

  if (verbose && (int32_t)(now - nextStatusMs) >= 0) {
    printStatus();
    nextStatusMs = now + 1000;
  }
}

// ----------------------------------------------------------------- status --
void printStatus() {
  Serial.print(stateName(brain.state()));
  if (brain.state() == CaneState::ACTIVE) {
    Serial.print(" | "); Serial.print(levelName(brain.level()));
    Serial.print(" | score "); Serial.print(brain.score(), 0);
  }
  if (brain.state() == CaneState::CALIBRATING) {
    Serial.print(" | "); Serial.print(brain.calSteps()); Serial.print(" strides");
  }
  Serial.print(" | "); Serial.print(brain.walking() ? "walking" : "not walking");
  Serial.print(" | steps "); Serial.print(brain.steps());
  Serial.print(" | stride "); Serial.print(brain.strideMs(), 0);
  Serial.print(" ms cv "); Serial.print(brain.strideCv(), 2);
  if (brain.hasBaseline()) {
    Serial.print(" (base "); Serial.print(brain.baseStrideMs(), 0);
    Serial.print(" ms cv "); Serial.print(brain.baseCv(), 2); Serial.print(")");
  }
  Serial.print(" | tilt "); Serial.print(brain.tiltDeg(), 0);
  Serial.print(" | grip "); Serial.print(grip.pressure());
  Serial.print(grip.touched() ? " held" : " free");
  Serial.print(" | tip "); Serial.println(tipOk ? "ok" : "MISSING");
}

void printSettings() {
  Serial.print("# strike threshold "); Serial.print(brain.cfg.strikeG, 2);
  Serial.print(" g, impact threshold "); Serial.print(brain.cfg.impactG, 2);
  Serial.print(" g, flat > "); Serial.print(brain.cfg.flatDeg, 0);
  Serial.print(" deg, calibration "); Serial.print(brain.cfg.calibrateMs / 1000);
  Serial.print(" s, grip threshold "); Serial.print(TouchSensor::PRESS_THRESHOLD);
  Serial.print(", buzzer pitch "); Serial.println(BUZZER_PITCH);
  Serial.print("# g-force offsets removed: handle "); Serial.print(handleFix.offsetG, 2);
  Serial.print(" g, tip "); Serial.print(tipFix.offsetG, 2); Serial.println(" g");
  phonePrintStatus();
}

void printHelp() {
  Serial.println("# commands: v status on/off, r re-calibrate, x reset, +/- strike threshold,");
  Serial.println("#           ]/[ impact threshold, o I'm OK, p settings, ? help");
  printSettings();
}

void handleSerialCommands() {
  while (Serial.available()) runCommand(Serial.read(), "serial");
}

// One command key, from the Serial Monitor or the phone page. Returns false if unknown.
bool runCommand(char c, const char* from) {
  uint32_t now = millis();
  bool fromPhone = from[0] == 'p';
  switch (c) {
    case 'v': verbose = !verbose; break;
    case 'r': brain.recalibrate(now); if (fromPhone) logEvent("phone: re-calibrate"); break;
    case 'x': brain.reset(now); logEvent(fromPhone ? "phone: reset" : "reset"); break;
    case 'o': pendingGesture = GESTURE_DOUBLE_TAP; logEvent(fromPhone ? "phone: I'm OK" : "I'm OK"); break;
    case '+': brain.cfg.strikeG += 0.1f; printSettings(); break;
    case '-': if (brain.cfg.strikeG > 1.3f) brain.cfg.strikeG -= 0.1f; printSettings(); break;
    case ']': brain.cfg.impactG += 0.25f; printSettings(); break;
    case '[': if (brain.cfg.impactG > 1.5f) brain.cfg.impactG -= 0.25f; printSettings(); break;
    case 'p': printSettings(); break;
    case '?': printHelp(); break;
    default: return false;
  }
  return true;
}

// ------------------------------------------------------- IMU housekeeping --
void trackTipHealth(bool tRead) {
  if (tipOk) {
    if (tRead) tipFailsInRow = 0;
    else if (++tipFailsInRow >= TIP_FAILS_BEFORE_LOST) {
      tipOk = false;
      logEvent("tip IMU lost: using the handle IMU for steps, retrying");
    }
  } else if (millis() - lastTipRetryMs > TIP_RETRY_MS) {
    lastTipRetryMs = millis();
    if (tipImu.begin()) { tipOk = true; tipFailsInRow = 0; logEvent("tip IMU reconnected"); }
  }
}

// Average 2 s of still readings to remove each gyro's resting offset, and each
// accelerometer's resting g-force error (cheap MPU-6050s often read ~1.2 g at rest).
void calibrateGyroBias() {
  Serial.println("# keep the cane still and upright for 2 s...");
  float hs[3] = {0, 0, 0}, ts[3] = {0, 0, 0}, hg = 0, tg = 0;
  float hMax = 0, tMax = 0;        // biggest rotation seen: was it really still?
  int hn = 0, tn = 0;
  for (int i = 0; i < 200; i++) {
    ImuSample s;
    if (handleOk && handleImu.read(s)) {
      hs[0] += s.gx; hs[1] += s.gy; hs[2] += s.gz; hn++;
      hg += sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
      hMax = max(hMax, max(fabsf(s.gx), max(fabsf(s.gy), fabsf(s.gz))));
    }
    if (tipOk && tipImu.read(s)) {
      ts[0] += s.gx; ts[1] += s.gy; ts[2] += s.gz; tn++;
      tg += sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
      tMax = max(tMax, max(fabsf(s.gx), max(fabsf(s.gy), fabsf(s.gz))));
    }
    out.update();
    delay(10);
  }
  for (int k = 0; k < 3; k++) {
    if (hn) handleBias[k] = hs[k] / hn;
    if (tn) tipBias[k] = ts[k] / tn;
  }
  // Only trust the g-force offsets if the cane was still (gyro offsets are a few deg/s at most).
  const float STILL_DPS = 15;
  if (hn) fixOffset("handle", handleFix, hg / hn, hMax < STILL_DPS);
  if (tn) fixOffset("tip", tipFix, tg / tn, tMax < STILL_DPS);
}

void fixOffset(const char* name, AccelOffsetFix& fix, float restG, bool wasStill) {
  Serial.print("# "); Serial.print(name); Serial.print(" IMU at rest: ");
  Serial.print(restG, 2); Serial.print(" g");
  if (!wasStill) {
    fix.offsetG = 0;
    Serial.println(" - cane moved, offset NOT corrected (restart with the cane still)");
  } else if (!fix.begin(restG)) {
    Serial.println(" - too far from 1 g to be a sensor offset, NOT corrected");
  } else {
    Serial.print(" -> removing "); Serial.print(fix.offsetG, 2); Serial.println(" g");
  }
}

void removeBias(ImuSample& s, const float b[3]) {
  s.gx -= b[0]; s.gy -= b[1]; s.gz -= b[2];
}
