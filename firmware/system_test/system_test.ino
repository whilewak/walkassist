// WALKASSIST - whole-system test, with everything wired up and in the box.
//
// Runs every part through a check, one after another, then prints a PASS / FAIL
// summary and stays in a live mode. Open the Serial Monitor at 115200 and follow
// the prompts. Steps that need you to do something wait up to ~10 s each.
//
//   1. I2C bus       both IMUs answer (0x68 tip, 0x6A handle)
//   2. Handle IMU    reads, gyro quiet, resting g-force close to 1 g (keep the cane STILL,
//                    hands off). An offset up to 0.35 g is corrected in software, like walkassist.
//   3. Tip IMU       same
//   4. FSR idle      reads ~0 and steady when not touched (not floating)
//   5. FSR squeeze   squeeze the grip, then let go
//   6. Double tap    double tap the grip (the gesture the demo uses)
//   7. LED           red, green, yellow            -> answer: squeeze grip or y = yes
//   8. Buzzer        tone sweep + double beep      -> answer: squeeze grip or y = yes
//   9. Tip strike    tap the cane tip on the floor (> strike threshold)
//  10. Tilt          lay the cane flat
//
// Yes/no questions: squeeze the grip (or type y + Enter) = yes; type n or wait 8 s = no.
// Type s + Enter to skip a waiting step.
//
// Live mode after the summary: LED green while gripped, a chirp on every tip strike,
// one status line every 0.5 s. Type r + Enter to run all the tests again.

#include <Wire.h>
#include <math.h>
#include <cane_imu.h>
#include <cane_touch.h>
#include <cane_output.h>

// ---- settings: same as walkassist.ino ----
const uint8_t GRIP_PIN = A0;
const uint8_t BUZZER_PIN = 4, LED_R = 5, LED_G = 6, LED_B = 9;
const bool COMMON_ANODE = true;
const bool PASSIVE_BUZZER = true;
const uint16_t BUZZER_PITCH = 2700;
const float STRIKE_G = 1.8f;           // cane_brain.h's step threshold
const float FLAT_DEG = 60.0f;          // cane_brain.h's "lying flat" angle

Lsm6ds3 handleImu;
Mpu6050 tipImu;
TouchSensor grip;
CaneOutput out;

enum { T_I2C, T_HANDLE, T_TIP, T_FSR_IDLE, T_FSR_PRESS, T_TAP, T_LED, T_BUZZER, T_STRIKE, T_TILT, N_TESTS };
const char* const TEST_NAMES[N_TESTS] = {
  "I2C bus (0x68 + 0x6A)", "Handle IMU", "Tip IMU", "FSR idle", "FSR squeeze + release",
  "Double tap", "LED colours", "Buzzer", "Tip strike", "Tilt flat"};
enum Result : uint8_t { NOT_RUN, PASS, FAIL, SKIPPED };
Result results[N_TESTS];

bool handleOk = false, tipOk = false;
float upRef[3] = {0, 0, 1};            // handle gravity direction with the cane upright
AccelOffsetFix handleFix, tipFix;      // resting g-force error, measured in tests 2 and 3
bool skipRequested = false;

// ------------------------------------------------------------------ helpers --
float mag(const ImuSample& s) { return sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az); }

// Keep the LED/buzzer patterns and the grip running while we wait.
void service() {
  out.update();
  grip.update();
}

void pause(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) service();
}

// Reads y / n / s / r from the Serial Monitor; returns 0 if nothing typed.
char readKey() {
  while (Serial.available()) {
    char c = tolower(Serial.read());
    if (c == 'y' || c == 'n' || c == 's' || c == 'r') return c;
  }
  return 0;
}

// Wait until done() is true, the time runs out, or s is typed. Returns true if done.
template <typename F>
bool waitUntil(uint32_t ms, F done) {
  uint32_t t0 = millis();
  skipRequested = false;
  while (millis() - t0 < ms) {
    service();
    if (done()) return true;
    if (readKey() == 's') { skipRequested = true; return false; }
    delay(2);
  }
  return false;
}

// Yes = squeeze the grip or type y. No = type n or wait 8 s.
bool askYes(const char* question) {
  Serial.print("   ? "); Serial.print(question);
  Serial.println("  (squeeze grip / y = yes, n or wait = no)");
  waitUntil(3000, [] { return !grip.touched(); });     // let go first
  uint32_t t0 = millis();
  while (millis() - t0 < 8000) {
    service();
    if (grip.touched()) { out.playBeep(Beep::ACK); return true; }
    char k = readKey();
    if (k == 'y') return true;
    if (k == 'n') return false;
    delay(2);
  }
  return false;
}

void report(uint8_t t, bool ok, const String& detail = "") {
  results[t] = skipRequested ? SKIPPED : (ok ? PASS : FAIL);
  Serial.print(results[t] == PASS ? "   PASS  " : results[t] == SKIPPED ? "   SKIP  " : "   FAIL  ");
  Serial.print(TEST_NAMES[t]);
  if (detail.length()) { Serial.print(" - "); Serial.print(detail); }
  Serial.println();
  skipRequested = false;
}

void heading(uint8_t t, const char* instruction) {
  Serial.println();
  Serial.print(t + 1); Serial.print(". "); Serial.println(TEST_NAMES[t]);
  if (instruction) { Serial.print("   "); Serial.println(instruction); }
}

// --------------------------------------------------------------------- tests --
bool i2cAnswers(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void testI2c() {
  heading(T_I2C, nullptr);
  Serial.print("   found:");
  int n = 0;
  for (uint8_t a = 0x08; a < 0x78; a++)
    if (i2cAnswers(a)) { Serial.print(" 0x"); Serial.print(a, HEX); n++; }
  Serial.println(n ? "" : " nothing");
  bool tip = i2cAnswers(0x68), handle = i2cAnswers(0x6A);
  if (!tip) Serial.println("   0x68 missing: tip IMU wiring (VCC 3V3, GND, SDA A4, SCL A5; SDA/SCL swapped?)");
  if (!handle) Serial.println("   0x6A missing: the Nano's own IMU should always be there - check for a short on A4/A5");
  report(T_I2C, tip && handle);
}

// Read 100 samples over ~1 s with the cane still.
void testImu(uint8_t t, bool& ok, bool isHandle) {
  heading(t, "keep the cane STILL and UPRIGHT - lean it on something and let go...");
  AccelOffsetFix& fix = isHandle ? handleFix : tipFix;
  fix.offsetG = 0;
  ok = isHandle ? handleImu.begin() : tipImu.begin();
  if (!ok) { report(t, false, "does not start (not found / wrong chip)"); return; }

  int good = 0;
  float sum = 0, sx = 0, sy = 0, sz = 0;
  float gMin[3] = {1e9, 1e9, 1e9}, gMax[3] = {-1e9, -1e9, -1e9};
  for (int i = 0; i < 100; i++) {
    ImuSample s;
    if (isHandle ? handleImu.read(s) : tipImu.read(s)) {
      good++;
      sum += mag(s); sx += s.ax; sy += s.ay; sz += s.az;
      float g[3] = {s.gx, s.gy, s.gz};
      for (int k = 0; k < 3; k++) { gMin[k] = min(gMin[k], g[k]); gMax[k] = max(gMax[k], g[k]); }
    }
    pause(10);
  }
  if (good < 95) {
    report(t, false, "only " + String(good) + " of 100 reads worked: loose wire?");
    ok = good > 0; return;
  }
  float g = sum / good;
  float spread = 0;
  for (int k = 0; k < 3; k++) spread = max(spread, gMax[k] - gMin[k]);
  if (isHandle) {                       // remember "upright" for the tilt test
    float n = sqrtf(sx * sx + sy * sy + sz * sz);
    upRef[0] = sx / n; upRef[1] = sy / n; upRef[2] = sz / n;
  }
  bool still = spread < 10.0f;
  bool fixable = still && fix.begin(g);
  if (!still) fix.offsetG = 0;
  report(t, fixable, "at rest " + String(g, 2) + " g, gyro jitter " + String(spread, 1) +
                     " deg/s (expect < 10)");
  if (!still) Serial.println("   (gyro moved: was the cane still? run again with r)");
  else if (!fixable) Serial.println("   more than 0.35 g off 1 g: not a normal sensor offset - check the board");
  else if (fabsf(fix.offsetG) >= 0.05f) {
    Serial.print("   offset of "); Serial.print(fix.offsetG, 2);
    Serial.println(" g: corrected in software (walkassist does the same at power-on)");
  }
}

void testFsrIdle() {
  heading(T_FSR_IDLE, "don't touch the grip...");
  waitUntil(4000, [] { return !grip.touched(); });
  int lo = 1023, hi = 0;
  for (int i = 0; i < 100; i++) {
    int v = analogRead(GRIP_PIN);
    lo = min(lo, v); hi = max(hi, v);
    pause(5);
  }
  bool pass = hi < (int)TouchSensor::RELEASE_THRESHOLD && hi - lo < 40;
  report(T_FSR_IDLE, pass, "reads " + String(lo) + "-" + String(hi) + " (expect under 100, steady)");
  if (hi - lo >= 40) Serial.println("   jumping around = A0 floating: check the 10 k from row 16 to GND and the jumper to A0");
  else if (hi >= (int)TouchSensor::RELEASE_THRESHOLD) Serial.println("   high with no touch: FSR pressed by the tape/mount, or a short to 3V3");
}

void testFsrPress() {
  heading(T_FSR_PRESS, "SQUEEZE the grip like walking with the cane...");
  uint16_t peak = 0;
  bool pressed = waitUntil(10000, [&peak] {
    peak = max(peak, grip.pressure());
    return grip.touched();
  });
  if (!pressed) {
    report(T_FSR_PRESS, false, "peak " + String(peak) + ", never above " + String(TouchSensor::PRESS_THRESHOLD));
    return;
  }
  out.playBeep(Beep::ACK);
  pause(500);
  peak = max(peak, grip.pressure());
  Serial.println("   now LET GO...");
  bool released = waitUntil(5000, [] { return !grip.touched(); });
  report(T_FSR_PRESS, released, "peak " + String(peak) + " (threshold " + String(TouchSensor::PRESS_THRESHOLD) +
                                ")" + (released ? "" : ", but it never released"));
}

void testDoubleTap() {
  heading(T_TAP, "DOUBLE TAP the grip (two quick taps)...");
  waitUntil(3000, [] { return !grip.touched(); });
  Gesture got = GESTURE_NONE;
  uint32_t t0 = millis();
  skipRequested = false;
  while (millis() - t0 < 10000 && got != GESTURE_DOUBLE_TAP) {
    out.update();
    Gesture g = grip.update();
    if (g != GESTURE_NONE) {
      got = g;
      Serial.println(g == GESTURE_DOUBLE_TAP ? "   heard a double tap" : "   heard a triple tap (try two)");
    }
    if (readKey() == 's') { skipRequested = true; break; }
  }
  if (got == GESTURE_DOUBLE_TAP) out.playBeep(Beep::CONFIRM);
  report(T_TAP, got == GESTURE_DOUBLE_TAP,
         got == GESTURE_DOUBLE_TAP ? "" : "taps must be short (< 0.35 s) and close (< 0.45 s apart)");
}

void testLed() {
  heading(T_LED, "watch the LED: red, green, yellow");
  const Light colours[] = {Light::RED, Light::GREEN, Light::YELLOW};
  const char* names[] = {"red", "green", "yellow"};
  for (int i = 0; i < 3; i++) {
    Serial.print("   "); Serial.println(names[i]);
    out.setLight(colours[i]);
    pause(1000);
  }
  out.setLight(Light::OFF);
  bool ok = askYes("did all three colours show, in that order?");
  report(T_LED, ok, ok ? "" : "wrong colour = swapped wires on D5/D6/D9; none = common leg not on 3V3");
}

void testBuzzer() {
  heading(T_BUZZER, "listen: rising sweep, then a double beep");
  for (uint16_t hz = 1000; hz <= 4000; hz += 250) {
    if (PASSIVE_BUZZER) tone(BUZZER_PIN, hz); else digitalWrite(BUZZER_PIN, HIGH);
    delay(120);
  }
  if (PASSIVE_BUZZER) noTone(BUZZER_PIN); else digitalWrite(BUZZER_PIN, LOW);
  pause(300);
  out.playBeep(Beep::CONFIRM);
  pause(800);
  bool ok = askYes("did you hear both?");
  report(T_BUZZER, ok, ok ? "" : "silent = check S8050 (E GND, B 1k D4, C buzzer -) and buzzer + on 3V3");
}

void testStrike() {
  heading(T_STRIKE, "TAP the cane tip on the floor, like a firm step...");
  if (!tipOk) Serial.println("   (tip IMU not working: using the handle IMU)");
  float peak = 0;
  bool hit = waitUntil(10000, [&peak] {
    ImuSample s;
    bool r = tipOk ? tipImu.read(s) : (handleOk && handleImu.read(s));
    if (r) { (tipOk ? tipFix : handleFix).apply(s); peak = max(peak, mag(s)); }
    return peak > STRIKE_G;
  });
  if (hit) out.playBeep(Beep::ACK);
  report(T_STRIKE, hit, "peak " + String(peak, 2) + " g (step threshold " + String(STRIKE_G, 1) + " g)");
  if (!hit && peak > 1.3f) Serial.println("   close: a harder tap, or lower the strike threshold in walkassist (- key)");
  else if (!hit) Serial.println("   no jolt: is the tip IMU mounted rigidly?");
}

void testTilt() {
  heading(T_TILT, "LAY the cane down flat...");
  if (!handleOk) { report(T_TILT, false, "needs the handle IMU"); return; }
  float deg = 0;
  bool flat = waitUntil(10000, [&deg] {
    ImuSample s;
    if (!handleImu.read(s)) return false;
    handleFix.apply(s);
    float m = mag(s);
    if (m < 0.5f) return false;
    float c = (s.ax * upRef[0] + s.ay * upRef[1] + s.az * upRef[2]) / m;
    deg = acosf(constrain(c, -1.0f, 1.0f)) * 180.0f / PI;
    return deg > FLAT_DEG;
  });
  report(T_TILT, flat, "tilt " + String(deg, 0) + " deg (flat > " + String(FLAT_DEG, 0) + ")");
  if (flat) Serial.println("   stand it back up");
}

void runAll() {
  for (int i = 0; i < N_TESTS; i++) results[i] = NOT_RUN;
  out.silence();
  out.setLight(Light::GREEN_BLINK);
  Serial.println();
  Serial.println("==== WALKASSIST system test ====");
  Serial.println("Stand the cane UPRIGHT and keep it STILL. Starting in 3 s.");
  pause(3000);

  testI2c();
  testImu(T_HANDLE, handleOk, true);
  testImu(T_TIP, tipOk, false);
  testFsrIdle();
  testFsrPress();
  testDoubleTap();
  testLed();
  testBuzzer();
  testStrike();
  testTilt();

  int passed = 0, failed = 0;
  Serial.println();
  Serial.println("==== summary ====");
  for (int i = 0; i < N_TESTS; i++) {
    Serial.print(results[i] == PASS ? "  PASS  " : results[i] == SKIPPED ? "  SKIP  " : "  FAIL  ");
    Serial.println(TEST_NAMES[i]);
    if (results[i] == PASS) passed++;
    if (results[i] == FAIL) failed++;
  }
  Serial.print(passed); Serial.print(" of "); Serial.print(N_TESTS); Serial.println(" passed.");
  Serial.println(failed ? "Fix the FAIL lines above, then type r to run again." : "Everything works - ready for walkassist.");
  Serial.println("Live mode: LED green while gripped, chirp on each tip strike. r = run again.");
  out.setLight(failed ? Light::RED : Light::GREEN);
  out.playBeep(failed ? Beep::NEAR_FALL : Beep::CONFIRM);
  pause(1500);
}

// ------------------------------------------------------------- setup / loop --
void setup() {
  Serial.begin(115200);
  uint32_t start = millis();
  while (!Serial && millis() - start < 5000) {}
  Wire.begin();
  Wire.setClock(100000);
  grip.begin(GRIP_PIN);
  out.begin(BUZZER_PIN, LED_R, LED_G, LED_B, COMMON_ANODE, PASSIVE_BUZZER);
  out.setPitch(BUZZER_PITCH);
  runAll();
}

void loop() {
  static uint32_t nextPrint = 0, lastStrike = 0;
  static bool armed = true;
  service();
  if (readKey() == 'r') { runAll(); return; }

  ImuSample h = {0, 0, 0, 0, 0, 0}, t = {0, 0, 0, 0, 0, 0};
  bool hr = handleOk && handleImu.read(h);
  bool tr = tipOk && tipImu.read(t);
  if (hr) handleFix.apply(h);
  if (tr) tipFix.apply(t);
  float strikeMag = tr ? mag(t) : (hr ? mag(h) : 0);

  // chirp once per strike (re-arm when it settles)
  if (armed && strikeMag > STRIKE_G && millis() - lastStrike > 250) {
    out.playBeep(Beep::ACK);
    lastStrike = millis();
    armed = false;
  } else if (strikeMag < 1.3f) {
    armed = true;
  }
  out.setLight(grip.touched() ? Light::GREEN : Light::OFF);

  if ((int32_t)(millis() - nextPrint) >= 0) {
    nextPrint = millis() + 500;
    Serial.print("handle |a| "); Serial.print(hr ? mag(h) : 0, 2);
    Serial.print(hr ? " g" : " g (NO DATA)");
    Serial.print(" | tip |a| "); Serial.print(tr ? mag(t) : 0, 2);
    Serial.print(tr ? " g" : " g (NO DATA)");
    Serial.print(" | grip "); Serial.print(grip.pressure());
    Serial.println(grip.touched() ? " held" : " free");
  }
  delay(10);
}
