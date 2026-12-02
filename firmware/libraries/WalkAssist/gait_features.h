// WALKASSIST - shared 100 Hz 5-feature gait extractor and per-user z-score baseline.
// Shared by ml_data_collector.ino and walkassist.ino to prevent train/serve mismatch.

#pragma once
#include <Arduino.h>
#include <math.h>
#include "cane_imu.h"

static const int GAIT_NUM_FEATURES = 5;
static const int GAIT_WINDOW_SAMPLES = 100;   // 1.0 s at 100 Hz
static const int GAIT_MAX_STRIKES = 6;
static const uint32_t GAIT_MIN_STRIKE_MS = 300;
static const uint32_t GAIT_MAX_STRIDE_MS = 2500;

struct GaitExtractorConfig {
  float tipStrikeG = 1.8f;       // matches BrainConfig::strikeG
  float tipRearmG = 1.3f;        // matches BrainConfig::rearmG
  float handleScale = 0.6f;      // fallback scale when tip IMU missing
  uint8_t pitchAxis = 1;         // 0=gx, 1=gy, 2=gz (forward swing axis)
  uint8_t rollAxis = 0;          // 0=gx, 1=gy, 2=gz (lateral sway axis)
};

struct GaitFeatureExtractor {
  GaitExtractorConfig cfg;

  // Running accumulators for current 1-second window
  int sampleCount = 0;
  float sumPitchSq = 0.0f;
  float sumRollSq = 0.0f;
  float maxJolt = 0.0f;

  // Ring buffer of recent tip-strike timestamps (ms)
  uint32_t strikeTimes[GAIT_MAX_STRIKES] = {0};
  int strikeCount = 0;
  int strikeIdx = 0;
  uint32_t lastStrikeMs = 0;
  bool strikeArmed = true;

  void resetWindow() {
    sampleCount = 0;
    sumPitchSq = 0.0f;
    sumRollSq = 0.0f;
    maxJolt = 0.0f;
  }

  static float axisVal(const ImuSample& s, uint8_t axis) {
    if (axis == 0) return s.gx;
    if (axis == 1) return s.gy;
    return s.gz;
  }

  // Feed one 100 Hz sample pair. Returns true every 1.0 s when featuresOut[5] is ready.
  // Feature order: [0]=cadence, [1]=stride_var, [2]=swing_amp, [3]=lateral_sway, [4]=peak_jolt
  bool update(uint32_t now, const ImuSample& h, bool hOk, const ImuSample& t, bool tOk,
              float featuresOut[GAIT_NUM_FEATURES]) {
    float hMag = hOk ? sqrtf(h.ax * h.ax + h.ay * h.ay + h.az * h.az) : 1.0f;
    float tMag = tOk ? sqrtf(t.ax * t.ax + t.ay * t.ay + t.az * t.az) : 1.0f;

    float jolt = hOk ? fabsf(hMag - 1.0f) : 0.0f;
    if (tOk) {
      float tipJolt = fabsf(tMag - 1.0f);
      if (tipJolt > jolt) jolt = tipJolt;
    }
    if (jolt > maxJolt) maxJolt = jolt;

    if (hOk) {
      float pitch = axisVal(h, cfg.pitchAxis);
      float roll = axisVal(h, cfg.rollAxis);
      sumPitchSq += pitch * pitch;
      sumRollSq += roll * roll;
    }

    // Rising-edge strike detector (tip IMU primary, handle IMU fallback)
    if (tOk || hOk) {
      bool useTip = tOk;
      float aMag = useTip ? tMag : hMag;
      float thr = useTip ? cfg.tipStrikeG : (1.0f + (cfg.tipStrikeG - 1.0f) * cfg.handleScale);
      float rearm = useTip ? cfg.tipRearmG : (1.0f + (cfg.tipRearmG - 1.0f) * cfg.handleScale);
      if (aMag < rearm) strikeArmed = true;
      if (strikeArmed && aMag > thr && (strikeCount == 0 || (now - lastStrikeMs) >= GAIT_MIN_STRIKE_MS)) {
        strikeArmed = false;
        lastStrikeMs = now;
        strikeTimes[strikeIdx] = now;
        strikeIdx = (strikeIdx + 1) % GAIT_MAX_STRIKES;
        if (strikeCount < GAIT_MAX_STRIKES) strikeCount++;
      }
    }

    sampleCount++;
    if (sampleCount < GAIT_WINDOW_SAMPLES) return false;

    // --- Compute 5 features ---
    float cadence = 0.0f;
    float strideVar = 0.0f;
    float intervals[GAIT_MAX_STRIKES];
    int nInt = 0;

    if (strikeCount >= 2 && (now - lastStrikeMs < 3000)) {
      int oldest = (strikeCount == GAIT_MAX_STRIKES) ? strikeIdx : 0;
      for (int i = 0; i < strikeCount - 1; i++) {
        int i1 = (oldest + i) % GAIT_MAX_STRIKES;
        int i2 = (oldest + i + 1) % GAIT_MAX_STRIKES;
        uint32_t dt = strikeTimes[i2] - strikeTimes[i1];
        if (dt >= GAIT_MIN_STRIKE_MS && dt <= GAIT_MAX_STRIDE_MS) {
          intervals[nInt++] = (float)dt;
        }
      }
    }

    if (nInt > 0) {
      float meanDt = 0.0f;
      for (int i = 0; i < nInt; i++) meanDt += intervals[i];
      meanDt /= nInt;
      cadence = 60000.0f / meanDt;  // strikes per minute
      if (nInt >= 2) {
        float varSum = 0.0f;
        for (int i = 0; i < nInt; i++) {
          float diff = intervals[i] - meanDt;
          varSum += diff * diff;
        }
        strideVar = sqrtf(varSum / nInt);  // stride-time std dev (ms)
      }
    }

    featuresOut[0] = cadence;
    featuresOut[1] = strideVar;
    featuresOut[2] = sqrtf(sumPitchSq / sampleCount);  // swing_amp (RMS pitch deg/s)
    featuresOut[3] = sqrtf(sumRollSq / sampleCount);   // lateral_sway (RMS roll deg/s)
    featuresOut[4] = maxJolt;                          // peak_jolt (g deviation from 1g)

    resetWindow();
    return true;
  }
};

// Per-user 5-feature baseline (calibration + z-score + slow online adaptation)
struct GaitBaseline {
  // Fallback defaults before first calibration
  float mean[GAIT_NUM_FEATURES] = {80.0f, 35.0f, 45.0f, 18.0f, 0.55f};
  float stdDev[GAIT_NUM_FEATURES] = {12.0f, 15.0f, 15.0f, 8.0f, 0.25f};
  // Minimum std floors prevent divide-by-zero on very steady walks
  const float minStd[GAIT_NUM_FEATURES] = {2.0f, 5.0f, 3.0f, 2.0f, 0.05f};

  float calSum[GAIT_NUM_FEATURES] = {0};
  float calSumSq[GAIT_NUM_FEATURES] = {0};
  int calCount = 0;
  bool valid = false;

  void beginCalibration() {
    calCount = 0;
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      calSum[i] = 0.0f;
      calSumSq[i] = 0.0f;
    }
  }

  void addCalibrationWindow(const float f[GAIT_NUM_FEATURES]) {
    if (f[0] < 10.0f) return;  // ignore stationary windows
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      calSum[i] += f[i];
      calSumSq[i] += f[i] * f[i];
    }
    calCount++;
  }

  bool finishCalibration(int minWindows = 5) {
    if (calCount < minWindows) return false;
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      mean[i] = calSum[i] / calCount;
      float var = (calSumSq[i] / calCount) - (mean[i] * mean[i]);
      float sd = (var > 0.0f) ? sqrtf(var) : 0.0f;
      stdDev[i] = (sd > minStd[i]) ? sd : minStd[i];
    }
    valid = true;
    return true;
  }

  void computeZScores(const float f[GAIT_NUM_FEATURES], float zOut[GAIT_NUM_FEATURES]) const {
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      float z = (f[i] - mean[i]) / stdDev[i];
      if (z > 6.0f) z = 6.0f;
      if (z < -6.0f) z = -6.0f;
      zOut[i] = z;
    }
  }

  // Slow online adaptation during confirmed stable walking
  void adapt(const float f[GAIT_NUM_FEATURES], float alpha = 0.02f) {
    if (!valid || f[0] < 10.0f) return;
    for (int i = 0; i < GAIT_NUM_FEATURES; i++) {
      mean[i] = (1.0f - alpha) * mean[i] + alpha * f[i];
    }
  }
};
