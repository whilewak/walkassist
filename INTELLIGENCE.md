# WALKASSIST — Side-by-Side Intelligence Plan (`INTELLIGENCE.md`)

This document audits the current `walkassist` repository against [`intelligent-cane-plan.pdf`](intelligent-cane-plan.pdf) and [`new_proposal.pdf`](new_proposal.pdf), and defines a unified architecture + complete script specifications to develop the **on-device ML pipeline** side-by-side with the **existing statistical mean/variance z-score engine**.

---

## 1. Specification Audit: Current Repo vs. `intelligent-cane-plan.pdf`

**Verdict: Partial conceptual match, significant hardware & software divergence.**  
Both plans target the same core goal (100/104 Hz on-device gait monitoring on the Arduino Nano 33 IoT within 32 KB SRAM, personalized via per-user z-scores against a calibration baseline). However, the current `walkassist` repository has evolved through real bench testing and **does not match `intelligent-cane-plan.pdf`'s code assumptions** in several critical areas:

| Dimension | `intelligent-cane-plan.pdf` | Current `walkassist` Repo (`README.md` + `firmware/`) | `new_proposal.pdf` |
|---|---|---|---|
| **Grip Sensor & Controls** | Capacitive touch on **D2** (`HIGH = gripped`) + physical push-button on **D8** (`PIN_CAL_BTN`) for calibration/cancel. | **Round FSR** on **A0** (`cane_touch.h`, analog 0–1023, hysteresis 150/100, smoothed `pressure()`). **No physical button**: uses **double tap** (accept/cancel/"I'm OK") and **triple tap** (re-calibrate). AT42QT1010 was dropped due to ~20 s auto-timeout. | Capacitive touch (planned update to FSR). |
| **IMU Drivers & Sample Rate** | `Arduino_LSM6DS3` library at **104 Hz** (`WINDOW_SAMPLES = 104`), handle IMU only (optional `tipJolt` hook). No gyro bias calibration. | Custom register-level I2C drivers (`cane_imu.h`: `Lsm6ds3` @ `0x6A`, `Mpu6050` @ `0x68`, ±8 g, ±500 °/s, **no external IMU library**) at fixed **100 Hz** (`SAMPLE_PERIOD_US = 10000`), 2 s startup gyro-bias removal, tip dropout detection + auto-reconnect (`t_ok`). | 2 IMUs (handle LSM6DS3 + tip IMU over I2C). |
| **Output Modalities** | Vibration motor on **D3** (PWM, blocking `delay()`), buzzer on **D4**, 3 separate LEDs on **D5/D6/D7**. | **No vibration motor** (dropped). **Passive buzzer** on **D4** (S8050 NPN) + **Common-anode RGB LED** on **D5 (R) / D6 (G) / D9 (B)**, driven by non-blocking `CaneOutput` (`cane_output.h`). | Vibration motor + LED + buzzer (motor later dropped). |
| **Phone Connectivity** | **BLE** (`ArduinoBLE`, `statusChar` notify) via LightBlue / nRF Connect. | **WiFi AP** (`WiFiNINA`, `http://192.168.4.1`, Phase 8 — not yet implemented). Note: Nano 33 IoT cannot run WiFi and BLE simultaneously. | BLE alerts (later changed to WiFi AP in `README.md`). |
| **Gait Scoring ("Intelligence")** | **On-device ML** on 1 s windows of 5 z-scored features (`cadence`, `stride_var`, `swing_amp`, `lateral_sway`, `peak_jolt`): **Logistic Regression** (0–100 risk) + **Depth-3 Decision Tree** (4 states: `Stable`, `Unsteady`, `Fatigue`, `Stumble/Slip`) in `walkassist_model.h`. | **Pure mean/variance z-score** ("No ML" in `cane_brain.h`). Currently uses only **2 step-based features** (stride mean + stride CV over a 10-step ring buffer `RING = 10`) with hand-tuned weights (`20*zv + 8*(|zc|-1)`), EMA smoothing, and a simple fatigue rule (`zc > 2.5 && zv < 1`). Missing swing amplitude, lateral sway, shuffling, tip slip, and slow online baseline adaptation. | Per-step mean/variance z-scores against 5-min baseline (weighted sum → 0–100 score; Green <30, Amber 30–60, Red >60 sustained) + slow baseline adaptation. |
| **Data Collection** | `1_data_collector.ino` streams 1 Hz pre-computed 5-feature CSV; `2_log_data.py` appends fixed-duration trials to one `gait_dataset.csv`. | `imu_logger.ino` streams **raw 100 Hz** dual-IMU + FSR + gesture CSV; `tools/log_serial.py` writes `data/<label>_<timestamp>.csv` with live Enter markers (`mark`). | Raw 100 Hz logging → prototype in Python → port to C++. |
| **Fall / Drop State Machine** | 4 modes (`NORMAL`, `FALL_COUNTDOWN`, `FALL_CONFIRMED`, `DROPPED`); hardcodes `\|az\| < 0.35` for flat; no `PARKED` laydown distinction, no 5 s `REGRIP_WAIT`, no `CONFIRM` state; 20 s calibration; 3 s red streak. | Full 9-state machine in `cane_brain.h` (`WAIT`, `CALIBRATING`, `CONFIRM`, `ACTIVE`, `PARKED`, `DROPPED`, `REGRIP_WAIT`, `FALL_COUNTDOWN`, `FALL_ALARM`); mounting-agnostic gravity reference `ref_[3]` (`flatDeg = 60°`); hysteresis (`amberOn/Off = 30/20`, `redOn/Off = 60/40`, `redHoldMs = 8000`); upright re-arm. | Full grip+motion table including `PARKED`, `CARRIED`, `DROPPED`, `REGRIP_WAIT` (5 s), `FALL_COUNTDOWN` (15 s). |

### Key Takeaway
Do **not** copy `intelligent-cane-plan.pdf`'s sketches verbatim — doing so would break the FSR grip sensor, drop the tip IMU, re-introduce blocking `delay()` calls into the 100 Hz loop, conflict with the RGB LED / passive buzzer wiring, and lose the superior 9-state fall/drop machine in `cane_brain.h`.  
Instead, **port `intelligent-cane-plan.pdf`'s 5-feature extractor and ML pipeline onto the repo's existing `WalkAssist` driver stack and run it side-by-side with `CaneBrain`'s mean/variance z-score checker.**

---

## 2. General Side-by-Side Architecture

Both intelligence engines share the exact same hardware drivers, 100 Hz sensor stream, calibration lifecycle, deterministic safety state machine, and non-blocking outputs. Only the **gait risk scoring & classification layer** runs in parallel.

```
                   100 Hz Fixed Loop (micros(), cane_imu.h + cane_touch.h)
           ┌──────────────────────────────────────────────────────────────────┐
           │ Handle IMU (LSM6DS3) + Tip IMU (MPU-6050) + FSR Grip + Gestures  │
           └───────────────────────────────┬──────────────────────────────────┘
                                           │
               ┌───────────────────────────┴───────────────────────────┐
               ▼                                                       ▼
┌─────────────────────────────────────┐         ┌─────────────────────────────────────┐
│  Shared Safety & State Machine      │         │  Shared Feature Extractor           │
│  (cane_brain.h — 9 States)          │         │  (gait_features.h — 1.0 s @ 100 Hz) │
│  • WAIT → CALIBRATING → CONFIRM     │         │  5 features:                        │
│  • ACTIVE / PARKED / DROPPED        │         │   [0] cadence      (strikes/min)    │
│  • REGRIP_WAIT (5 s)                │         │   [1] stride_var   (std ms)         │
│  • FALL_COUNTDOWN (15 s) → ALARM    │         │   [2] swing_amp    (RMS pitch °/s)  │
│  • Upright gravity ref_[3]          │         │   [3] lateral_sway (RMS roll °/s)   │
└──────────────────┬──────────────────┘         │   [4] peak_jolt    (max |a|-1g)     │
                   │                            └──────────────────┬──────────────────┘
                   │ (only when ACTIVE & gripped & walking)        │
                   │                              ┌────────────────┴────────────────┐
                   │                              ▼                                 ▼
                   │               ┌──────────────────────────────┐  ┌──────────────────────────────┐
                   │               │ Engine A: Statistical Z-Score│  │ Engine B: On-Device ML       │
                   │               │ (new_proposal.pdf /          │  │ (intelligent-cane-plan.pdf / │
                   │               │  cane_brain.h)               │  │  walkassist_model.h)         │
                   │               │ • Per-step stride mean & CV  │  │ • 5-feature z-score vector   │
                   │               │   z-scores (+ 5-feat z-sum)  │  │   against shared baseline    │
                   │               │ • Hand-weighted 0–100 score  │  │ • LogisticRegression → 0–100 │
                   │               │ • Fatigue rule (zc>2.5)      │  │ • Depth-3 Tree → 4 states:   │
                   │               └──────────────┬───────────────┘  │   STABLE/UNSTEADY/FATIGUE/   │
                   │                              │                  │   STUMBLE_SLIP               │
                   │                              │                  └──────────────┬───────────────┘
                   │                              └────────────────┬────────────────┘
                   │                                               ▼
                   │                              ┌─────────────────────────────────┐
                   │                              │ Runtime Arbiter (ScoringMode)   │
                   │                              │ • STAT_ONLY  (Engine A drives)  │
                   │                              │ • ML_ONLY    (Engine B drives)  │
                   │                              │ • HYBRID     (max/blend + tree) │
                   │                              │ Always logs BOTH scores @ 1 Hz  │
                   │                              └────────────────┬────────────────┘
                   └───────────────────────────────────────────────┼────────────────┐
                                                                   ▼                ▼
                                                    CaneOutput (cane_output.h)   Telemetry
                                                    • RGB LED (D5/D6/D9)         • USB Serial (1 Hz)
                                                    • Passive Buzzer (D4)        • WiFi AP Status Page
```

### Key Design Rules
1. **Zero Train/Serve Mismatch**: `firmware/libraries/WalkAssist/gait_features.h` is shared by both the live feature collector (`ml_data_collector.ino`) and the main app (`walkassist.ino`). `tools/extract_features.py` mirrors the exact same math in Python so existing 100 Hz raw logs from `imu_logger.ino` can also generate training data.
2. **Lockstep Calibration & Slow Baseline Adaptation**:
   - When `CaneBrain` is in `CALIBRATING` (30 s demo / 300 s real use), both `CaneBrain`'s per-step baseline and `GaitBaseline`'s 5-feature `(baseMean[5], baseStd[5])` accumulate simultaneously.
   - When the user double-taps in `CONFIRM`, both baselines lock in.
   - During `ACTIVE` walking, whenever **both** engines agree the walk is stable (`statScore < 25` and `mlScore < 25` and `mlState == 0`), `GaitBaseline` slowly adapts (`baseMean[i] = 0.98f * baseMean[i] + 0.02f * feats[i]`), fulfilling `new_proposal.pdf` Slide 5 and `intelligent-cane-plan.pdf` Section 4.
3. **Deterministic Safety Always Wins**: Fall detection (`FALL_COUNTDOWN` / `FALL_ALARM`), `DROPPED`, `REGRIP_WAIT`, and `PARKED` are always owned by `CaneBrain`'s 100 Hz deterministic state machine — never delayed by the 1 Hz ML window.
4. **Hysteresis & Non-Blocking Outputs**: Both engines feed the same hysteresis (`amberOn=30 / amberOff=20`, `redOn=60 / redOff=40`, `redHoldMs=8000`) and drive `CaneOutput` (`cane_output.h`) with zero `delay()` calls.
   - `STABLE` → `Light::GREEN`, `Beep::OFF`
   - `UNSTEADY` (amber) → `Light::AMBER`, `out.setRhythm(baseStrideMs)`
   - `FATIGUE` (amber) → `Light::AMBER`, `Beep::REST`
   - `STUMBLE_SLIP` → one-shot `out.playBeep(Beep::NEAR_FALL)` + `out.flashLight(Light::AMBER_FLASH, 800)`
   - `RED` (sustained >60) → `Light::RED`, `Beep::STOP_REST`
5. **Memory & Radio Budget (SAMD21: 32 KB SRAM, 256 KB Flash)**:
   - `GaitFeatureExtractor` + `GaitBaseline` + `walkassist_model.h` adds **< 220 bytes SRAM** and **< 2 KB Flash**.
   - Keep **WiFiNINA** as the phone link per `README.md` (do not compile `ArduinoBLE` alongside `WiFiNINA`).

---

## 3. Repository File Map (Existing + New Scripts)

| File | Status | Role |
|---|---|---|
| `firmware/libraries/WalkAssist/gait_features.h` | **New** | Shared 100 Hz 5-feature extractor (`GaitFeatureExtractor`) + per-user z-score normalizer & baseline (`GaitBaseline`). |
| `firmware/libraries/WalkAssist/walkassist_model.h` | **New (auto-generated)** | Trained Logistic Regression weights + Depth-3 Decision Tree C++ functions (`computeRiskScore`, `classifyGaitState`). Ships with a safe fallback stub before training. |
| `firmware/libraries/WalkAssist/cane_brain.h` | **Modified (minimal)** | Keep existing mean/variance `CaneBrain` intact; add `ScoringMode` (`STAT_ONLY`, `ML_ONLY`, `HYBRID`) and side-by-side `GaitFeatureExtractor` + `GaitBaseline` hooks. |
| `firmware/ml_data_collector/ml_data_collector.ino` | **New** | Adapted `1_data_collector.ino`: uses `cane_imu.h` + `cane_touch.h` (FSR on A0) + `gait_features.h` to stream 1 Hz feature rows over USB. |
| `firmware/imu_logger/imu_logger.ino` | **Existing (unchanged)** | Raw 100 Hz dual-IMU + FSR logger (still usable for both Phase 4 prototyping and ML training via `extract_features.py`). |
| `firmware/walkassist/walkassist.ino` | **Modified** | Adds `m` Serial command to toggle `STAT_ONLY` / `ML_ONLY` / `HYBRID`, and prints both `stat` and `ml` scores + `mlState` on every 1 s status line. |
| `tools/log_gait_features.py` | **New** | Adapted `2_log_data.py`: records 1 Hz trials from `ml_data_collector.ino` into `data/gait_dataset.csv` with auto-port detection, `--user`, `--label`. |
| `tools/extract_features.py` | **New** | Converts raw 100 Hz CSVs (from `imu_logger.ino` + `tools/log_serial.py`) into the exact same `data/gait_dataset.csv` schema as `gait_features.h`. |
| `tools/train_and_export.py` | **New** | Adapted `3_train_and_export.py`: runs Leave-One-User-Out CV comparing **Statistical Z-Score vs. ML (LR + DT)** side-by-side, and exports `firmware/libraries/WalkAssist/walkassist_model.h`. |
| `tools/compare_models.py` | **New** | Offline side-by-side replay & matplotlib comparison of `statScore` vs `mlScore` on any raw 100 Hz session CSV (checks false alarms on normal walks + response on unsteady/stumble). |
| `tools/requirements.txt` | **Modified** | Add `pandas` and `scikit-learn`. |

---

## 4. Detailed Specifications & Reference Code

### 4.1 Shared Feature Extractor & Baseline (`firmware/libraries/WalkAssist/gait_features.h`)

**Spec:**
- Runs at **100 Hz** (`WINDOW_SAMPLES = 100` → 1.0 s window), matching `SAMPLE_PERIOD_US = 10000` in `imu_logger.ino` and `walkassist.ino`.
- Accepts both handle IMU (`h`, `hOk`) and tip IMU (`t`, `tOk`) from `cane_imu.h`.
- Uses tip IMU for strike detection (`tipStrikeG = 1.8f`, `tipRearmG = 1.3f`) with automatic handle-IMU fallback (`handleStrikeG = 1.48f`, `handleRearmG = 1.18f`), matching `cane_brain.h`.
- Computes `peak_jolt = max(|a_handle| - 1.0, |a_tip| - 1.0)` across the 1 s window.
- Configurable axis mapping (`pitchAxis`, `rollAxis`: `0=X, 1=Y, 2=Z`) so shaft mounting orientation can be set once after Phase 2 without editing math.
- Includes `GaitBaseline` for calibration accumulation, z-score computation (clipped to `[-6.0, 6.0]`), and slow EMA online adaptation.

```cpp
// firmware/libraries/WalkAssist/gait_features.h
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
```

---

### 4.2 On-Device ML Model Header (`firmware/libraries/WalkAssist/walkassist_model.h`)

**Spec:**
- Auto-generated by `tools/train_and_export.py`.
- Before the first training run, commit a **safe stub** (below) so `walkassist.ino` always compiles out-of-the-box. `WALKASSIST_MODEL_TRAINED` is `0` for the stub and `1` once generated by `train_and_export.py`.

```cpp
// firmware/libraries/WalkAssist/walkassist_model.h
#pragma once
#include <math.h>

// Set to 1 automatically by tools/train_and_export.py
#define WALKASSIST_MODEL_TRAINED 0

// Feature order: [cadence, stride_var, swing_amp, lateral_sway, peak_jolt] (z-scored)
// Stub weights approximate new_proposal.pdf's clinical priors until trained on real data.
static const float LR_INTERCEPT = -1.50000f;
static const float LR_WEIGHTS[5] = {-0.35000f, 0.90000f, -0.40000f, 0.65000f, 0.85000f};

// Returns calibrated 0-100 risk score
inline float computeRiskScore(const float z[5]) {
  float logit = LR_INTERCEPT;
  for (int i = 0; i < 5; i++) {
    logit += LR_WEIGHTS[i] * z[i];
  }
  float prob = 1.0f / (1.0f + expf(-logit));
  return prob * 100.0f;
}

// Returns 0=STABLE, 1=UNSTEADY, 2=FATIGUE, 3=STUMBLE_SLIP
inline int classifyGaitState(const float z[5]) {
  if (z[4] > 2.5f) return 3;                     // Stumble/Slip (peak jolt)
  if (z[0] < -1.8f && z[2] < -1.0f) return 2;    // Fatigue (low cadence + low swing)
  if (z[1] > 1.5f || z[3] > 1.8f) return 1;      // Unsteady (stride var or lateral sway)
  return 0;                                       // Stable
}

inline const char* mlStateName(int s) {
  switch (s) {
    case 0: return "STABLE";
    case 1: return "UNSTEADY";
    case 2: return "FATIGUE";
    case 3: return "STUMBLE";
    default: return "?";
  }
}
```

---

### 4.3 Arduino Feature Streamer (`firmware/ml_data_collector/ml_data_collector.ino`)

**Spec:**
- Replaces `1_data_collector.ino` from `intelligent-cane-plan.pdf` using the repo's actual hardware: `Lsm6ds3` + `Mpu6050` at 100 Hz (with 2 s gyro bias removal and tip reconnect), `TouchSensor` FSR on `A0`, and `GaitFeatureExtractor` from `gait_features.h`.
- Streams one CSV line per second:
  `gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok`
- Lives alongside `firmware/imu_logger/imu_logger.ino` (use `imu_logger` when you want full 100 Hz raw waveforms; use `ml_data_collector` for quick 1 Hz ML trials).

```cpp
// firmware/ml_data_collector/ml_data_collector.ino
#include <Wire.h>
#include <cane_imu.h>
#include <cane_touch.h>
#include <gait_features.h>

const uint8_t GRIP_PIN = A0;
const uint32_t SAMPLE_PERIOD_US = 10000;  // 100 Hz
const uint32_t I2C_CLOCK_HZ = 100000;

Lsm6ds3 handleImu;
Mpu6050 tipImu;
TouchSensor grip;
GaitFeatureExtractor extractor;

bool handleOk = false, tipOk = false;
float handleBias[3] = {0, 0, 0}, tipBias[3] = {0, 0, 0};
uint32_t nextSampleUs = 0, lastTipRetryMs = 0;
uint8_t tipFails = 0;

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
  Serial.println("gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok");
  nextSampleUs = micros();
}

void loop() {
  grip.update();
  digitalWrite(LED_BUILTIN, grip.touched() ? HIGH : LOW);

  if ((int32_t)(micros() - nextSampleUs) < 0) return;
  nextSampleUs += SAMPLE_PERIOD_US;
  if ((int32_t)(micros() - nextSampleUs) > (int32_t)SAMPLE_PERIOD_US) {
    nextSampleUs = micros() + SAMPLE_PERIOD_US;
  }

  ImuSample h = {0}, t = {0};
  bool hRead = handleOk && handleImu.read(h);
  bool tRead = tipOk && tipImu.read(t);

  if (tipOk) {
    if (tRead) tipFails = 0;
    else if (++tipFails >= 10) tipOk = false;
  } else if (millis() - lastTipRetryMs > 1000) {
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
```

---

### 4.4 Python Feature Logger (`tools/log_gait_features.py`)

**Spec:**
- Adapted from `2_log_data.py` with auto-port detection (`ARDUINO_VID = 0x2341`, matching `tools/log_serial.py`).
- Appends gripped 1 s windows to `data/gait_dataset.csv`.
- Labels: `0 = Normal`, `1 = Unsteady/Sway`, `2 = Fatigue/Shuffling`, `3 = Stumble/Slip`.

```python
#!/usr/bin/env python3
"""Record 1 Hz gait feature windows from ml_data_collector.ino to data/gait_dataset.csv.

Usage:
    python3 tools/log_gait_features.py --user sharabh --label 0 --seconds 120
    python3 tools/log_gait_features.py --user kyle --label 1 --seconds 60
"""

import argparse
import csv
import os
import sys
import time
from pathlib import Path

import serial
from serial.tools import list_ports

ARDUINO_VID = 0x2341
COLUMNS = [
    "user", "label", "gripped", "grip_pressure",
    "cadence", "stride_var", "swing_amp", "lateral_sway", "peak_jolt", "t_ok",
]


def find_port():
    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == ARDUINO_VID:
            return p.device
    names = ", ".join(p.device for p in ports) or "none"
    sys.exit(f"No Arduino found. Ports seen: {names}. Pass --port.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", help="Serial port (auto-detected if omitted)")
    parser.add_argument("--user", required=True, help="Participant name, e.g. sharabh or kyle")
    parser.add_argument("--label", type=int, required=True, choices=[0, 1, 2, 3],
                        help="0=Normal, 1=Unsteady/Sway, 2=Fatigue/Shuffling, 3=Stumble/Slip")
    parser.add_argument("--seconds", type=int, default=90, help="Recording duration (s)")
    parser.add_argument("--out", default="data/gait_dataset.csv")
    args = parser.parse_args()

    port = args.port or find_port()
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    file_exists = out_path.is_file() and out_path.stat().st_size > 0

    ser = serial.Serial(port, 115200, timeout=2)
    time.sleep(2)
    ser.reset_input_buffer()

    print(f"Recording user={args.user}, label={args.label} for {args.seconds}s on {port}... Start walking!")
    start = time.time()
    rows = 0

    try:
        with open(out_path, "a", newline="") as f:
            writer = csv.writer(f)
            if not file_exists:
                writer.writerow(COLUMNS)
            while time.time() - start < args.seconds:
                line = ser.readline().decode("utf-8", errors="ignore").strip()
                if not line or line.startswith("#") or line.startswith("gripped,"):
                    continue
                parts = line.split(",")
                if len(parts) != 8:
                    continue
                try:
                    vals = [float(p) for p in parts]
                    if int(vals[0]) == 1:  # keep gripped windows only
                        writer.writerow([args.user, args.label] + vals)
                        rows += 1
                        print(f"[{rows:03d}] cad={vals[2]:.1f} var={vals[3]:.1f} "
                              f"swg={vals[4]:.1f} swy={vals[5]:.1f} jolt={vals[6]:.2f} tip={int(vals[7])}")
                except ValueError:
                    continue
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()

    print(f"Done. Saved {rows} gripped windows to {out_path}.")


if __name__ == "__main__":
    main()
```

---

### 4.5 Raw 100 Hz → Feature Bridge (`tools/extract_features.py`)

**Spec:**
- Lets you train and evaluate using **already-recorded 100 Hz CSVs** from `imu_logger.ino` + `tools/log_serial.py` (`data/<label>_<timestamp>.csv`).
- Implements the **exact** `GaitFeatureExtractor` algorithm from `gait_features.h` (100-sample windows, same strike hysteresis, same tip/handle fallback, same RMS gyro and peak jolt).
- Appends extracted rows to `data/gait_dataset.csv` so raw logs and live feature logs are interchangeable.

```python
#!/usr/bin/env python3
"""Replay raw 100 Hz imu_logger CSVs through the exact gait_features.h math
and append 1 s feature windows to data/gait_dataset.csv.

Usage:
    python3 tools/extract_features.py data/normal_walk_*.csv --user sharabh --label 0
    python3 tools/extract_features.py data/unsteady_*.csv --user sharabh --label 1
"""

import argparse
import csv
import math
from pathlib import Path

import pandas as pd

WINDOW_SAMPLES = 100
MAX_STRIKES = 6
MIN_STRIKE_MS = 300
MAX_STRIDE_MS = 2500
TIP_STRIKE_G = 1.8
TIP_REARM_G = 1.3
HANDLE_SCALE = 0.6

COLUMNS = [
    "user", "label", "gripped", "grip_pressure",
    "cadence", "stride_var", "swing_amp", "lateral_sway", "peak_jolt", "t_ok",
]


class PyGaitFeatureExtractor:
    """Bit-faithful Python mirror of GaitFeatureExtractor in gait_features.h."""

    def __init__(self, pitch_col="h_gy", roll_col="h_gx"):
        self.pitch_col = pitch_col
        self.roll_col = roll_col
        self.reset_window()
        self.strike_times = []
        self.last_strike_ms = 0
        self.strike_armed = True

    def reset_window(self):
        self.sample_count = 0
        self.sum_pitch_sq = 0.0
        self.sum_roll_sq = 0.0
        self.max_jolt = 0.0

    def update(self, row):
        now = float(row["t_ms"])
        h_ok = int(row.get("h_ok", 1)) == 1
        t_ok = int(row.get("t_ok", 0)) == 1

        h_mag = math.sqrt(row["h_ax"]**2 + row["h_ay"]**2 + row["h_az"]**2) if h_ok else 1.0
        t_mag = math.sqrt(row["t_ax"]**2 + row["t_ay"]**2 + row["t_az"]**2) if t_ok else 1.0

        jolt = abs(h_mag - 1.0) if h_ok else 0.0
        if t_ok:
            jolt = max(jolt, abs(t_mag - 1.0))
        self.max_jolt = max(self.max_jolt, jolt)

        if h_ok:
            p = float(row[self.pitch_col])
            r = float(row[self.roll_col])
            self.sum_pitch_sq += p * p
            self.sum_roll_sq += r * r

        if t_ok or h_ok:
            a_mag = t_mag if t_ok else h_mag
            thr = TIP_STRIKE_G if t_ok else 1.0 + (TIP_STRIKE_G - 1.0) * HANDLE_SCALE
            rearm = TIP_REARM_G if t_ok else 1.0 + (TIP_REARM_G - 1.0) * HANDLE_SCALE
            if a_mag < rearm:
                self.strike_armed = True
            if self.strike_armed and a_mag > thr and (
                not self.strike_times or (now - self.last_strike_ms) >= MIN_STRIKE_MS
            ):
                self.strike_armed = False
                self.last_strike_ms = now
                self.strike_times.append(now)
                if len(self.strike_times) > MAX_STRIKES:
                    self.strike_times.pop(0)

        self.sample_count += 1
        if self.sample_count < WINDOW_SAMPLES:
            return None

        cadence, stride_var = 0.0, 0.0
        intervals = []
        if len(self.strike_times) >= 2 and (now - self.last_strike_ms < 3000):
            for i in range(len(self.strike_times) - 1):
                dt = self.strike_times[i + 1] - self.strike_times[i]
                if MIN_STRIKE_MS <= dt <= MAX_STRIDE_MS:
                    intervals.append(dt)
        if intervals:
            mean_dt = sum(intervals) / len(intervals)
            cadence = 60000.0 / mean_dt
            if len(intervals) >= 2:
                var = sum((x - mean_dt) ** 2 for x in intervals) / len(intervals)
                stride_var = math.sqrt(var)

        feats = [
            round(cadence, 3),
            round(stride_var, 3),
            round(math.sqrt(self.sum_pitch_sq / self.sample_count), 3),
            round(math.sqrt(self.sum_roll_sq / self.sample_count), 3),
            round(self.max_jolt, 3),
        ]
        self.reset_window()
        return feats


def extract_file(csv_path, user, label, pitch_col="h_gy", roll_col="h_gx"):
    df = pd.read_csv(csv_path, comment="#")
    ext = PyGaitFeatureExtractor(pitch_col=pitch_col, roll_col=roll_col)
    out_rows = []
    for _, row in df.iterrows():
        feats = ext.update(row)
        if feats is not None:
            gripped = int(row.get("touch", 1))
            grip_p = float(row.get("grip", 0))
            t_ok = int(row.get("t_ok", 0))
            if gripped == 1:
                out_rows.append([user, label, gripped, grip_p] + feats + [t_ok])
    return out_rows


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("files", nargs="+", help="Raw 100 Hz CSV files from imu_logger")
    parser.add_argument("--user", required=True)
    parser.add_argument("--label", type=int, required=True, choices=[0, 1, 2, 3])
    parser.add_argument("--out", default="data/gait_dataset.csv")
    parser.add_argument("--pitch-col", default="h_gy")
    parser.add_argument("--roll-col", default="h_gx")
    args = parser.parse_args()

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    file_exists = out_path.is_file() and out_path.stat().st_size > 0

    total = 0
    with open(out_path, "a", newline="") as f:
        w = csv.writer(f)
        if not file_exists:
            w.writerow(COLUMNS)
        for fp in args.files:
            rows = extract_file(fp, args.user, args.label, args.pitch_col, args.roll_col)
            w.writerows(rows)
            total += len(rows)
            print(f"{fp}: extracted {len(rows)} gripped windows")
    print(f"Total appended to {out_path}: {total}")


if __name__ == "__main__":
    main()
```

---

### 4.6 Side-by-Side Trainer & C++ Exporter (`tools/train_and_export.py`)

**Spec:**
- Adapted from `3_train_and_export.py`.
- Normalizes each user against their own `label == 0` (Normal) baseline using the same std floors and `[-6, 6]` clipping as `GaitBaseline`.
- **Side-by-side Leave-One-User-Out (LOUO) benchmark**: evaluates BOTH:
  1. **Engine A (Statistical Mean/Variance Z-Score)** — reproduces `cane_brain.h`'s weighted z-score formula (`20 * max(0, z_stride_var) + 8 * max(0, |z_cadence| - 1)`) and an extended 5-feature statistical z-score sum (`new_proposal.pdf`).
  2. **Engine B (On-Device ML)** — `LogisticRegression` (binary risk 0–100) + `DecisionTreeClassifier(max_depth=3, min_samples_leaf=4)` (4-class gait state).
- Prints side-by-side ROC-AUC, confusion matrix, and classification report (ready for presentation slides).
- Writes `firmware/libraries/WalkAssist/walkassist_model.h` with `WALKASSIST_MODEL_TRAINED 1`.

```python
#!/usr/bin/env python3
"""Train on-device ML models, benchmark side-by-side against the statistical
mean/variance z-score checker, and export firmware/libraries/WalkAssist/walkassist_model.h.

Usage:
    python3 tools/train_and_export.py --data data/gait_dataset.csv
"""

import argparse
from pathlib import Path

import numpy as np
import pandas as pd
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import classification_report, confusion_matrix, roc_auc_score
from sklearn.tree import DecisionTreeClassifier, _tree

FEATURES = ["cadence", "stride_var", "swing_amp", "lateral_sway", "peak_jolt"]
MIN_STD = np.array([2.0, 5.0, 3.0, 2.0, 0.05])
CLASS_NAMES = ["Stable", "Unsteady", "Fatigue", "Stumble_Slip"]


def compute_per_user_zscores(df):
    z_frames = []
    for user, group in df.groupby("user"):
        normal = group[group["label"] == 0][FEATURES]
        if len(normal) < 5:
            raise ValueError(f"User '{user}' needs at least 5 normal walking windows.")
        mu = normal.mean()
        sigma = np.maximum(normal.std().fillna(0.0).values, MIN_STD)
        g_copy = group.copy()
        g_copy[FEATURES] = ((group[FEATURES].values - mu.values) / sigma).clip(-6.0, 6.0)
        z_frames.append(g_copy)
    return pd.concat(z_frames, ignore_index=True)


def stat_zscore_risk(Z):
    """Engine A (new_proposal.pdf / cane_brain.h): deterministic weighted z-score 0-100."""
    z_cad, z_var, z_swg, z_swy, z_jolt = Z[:, 0], Z[:, 1], Z[:, 2], Z[:, 3], Z[:, 4]
    # 2-feature core matching cane_brain.h + 5-feature clinical weights
    raw = (
        20.0 * np.maximum(0.0, z_var)
        + 8.0 * np.maximum(0.0, np.abs(z_cad) - 1.0)
        + 10.0 * np.maximum(0.0, z_swy - 1.0)
        + 10.0 * np.maximum(0.0, -z_swg - 1.0)
        + 18.0 * np.maximum(0.0, z_jolt - 1.5)
    )
    return np.clip(raw, 0.0, 100.0)


def export_tree_to_cpp(tree_model, indent="  "):
    tree_ = tree_model.tree_
    lines = []

    def recurse(node, depth):
        pad = indent * depth
        if tree_.feature[node] != _tree.TREE_UNDEFINED:
            feat_idx = tree_.feature[node]
            thresh = tree_.threshold[node]
            lines.append(f"{pad}if (z[{feat_idx}] <= {thresh:.4f}f) {{")
            recurse(tree_.children_left[node], depth + 1)
            lines.append(f"{pad}}} else {{")
            recurse(tree_.children_right[node], depth + 1)
            lines.append(f"{pad}}}")
        else:
            pred_class = int(np.argmax(tree_.value[node][0]))
            lines.append(f"{pad}return {pred_class};  // {CLASS_NAMES[pred_class]}")

    recurse(0, 1)
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", default="data/gait_dataset.csv")
    parser.add_argument("--out", default="firmware/libraries/WalkAssist/walkassist_model.h")
    args = parser.parse_args()

    df = pd.read_csv(args.data)
    df = df[df["cadence"] > 10.0].reset_index(drop=True)
    z_df = compute_per_user_zscores(df)

    X = z_df[FEATURES].values
    y_multi = z_df["label"].values.astype(int)
    y_bin = (y_multi > 0).astype(int)

    # --- 1. Side-by-Side Leave-One-User-Out Validation ---
    users = z_df["user"].unique()
    if len(users) >= 2:
        print("=== Leave-One-User-Out: Statistical Z-Score vs. On-Device ML ===")
        for test_user in users:
            tr = z_df["user"] != test_user
            te = z_df["user"] == test_user

            stat_scores = stat_zscore_risk(X[te]) / 100.0
            stat_auc = roc_auc_score(y_bin[te], stat_scores)

            lr_cv = LogisticRegression(class_weight="balanced", C=1.0)
            lr_cv.fit(X[tr], y_bin[tr])
            ml_probs = lr_cv.predict_proba(X[te])[:, 1]
            ml_auc = roc_auc_score(y_bin[te], ml_probs)

            dt_cv = DecisionTreeClassifier(max_depth=3, min_samples_leaf=4, class_weight="balanced", random_state=42)
            dt_cv.fit(X[tr], y_multi[tr])
            preds = dt_cv.predict(X[te])

            print(f"\nHeld-out user: {test_user}")
            print(f"  Engine A (Statistical Z-Score) ROC-AUC: {stat_auc:.3f}")
            print(f"  Engine B (Logistic Regression) ROC-AUC: {ml_auc:.3f}")
            print("  Engine B Decision Tree Confusion Matrix (rows=true, cols=pred):")
            print(confusion_matrix(y_multi[te], preds, labels=[0, 1, 2, 3]))
            print(classification_report(y_multi[te], preds, target_names=CLASS_NAMES, zero_division=0))

    # --- 2. Train Final Models on Full Dataset ---
    lr = LogisticRegression(class_weight="balanced", C=1.0)
    lr.fit(X, y_bin)
    dt = DecisionTreeClassifier(max_depth=3, min_samples_leaf=4, class_weight="balanced", random_state=42)
    dt.fit(X, y_multi)

    # --- 3. Export C++ Header ---
    w_str = ", ".join(f"{w:.5f}f" for w in lr.coef_[0])
    b_str = f"{lr.intercept_[0]:.5f}f"
    tree_cpp = export_tree_to_cpp(dt)

    header = f"""// Auto-generated by tools/train_and_export.py — do not edit by hand.
#pragma once
#include <math.h>

#define WALKASSIST_MODEL_TRAINED 1

// Feature order: [cadence, stride_var, swing_amp, lateral_sway, peak_jolt] (z-scored)
static const float LR_INTERCEPT = {b_str};
static const float LR_WEIGHTS[5] = {{{w_str}}};

// Returns calibrated 0-100 risk score
inline float computeRiskScore(const float z[5]) {{
  float logit = LR_INTERCEPT;
  for (int i = 0; i < 5; i++) {{
    logit += LR_WEIGHTS[i] * z[i];
  }}
  float prob = 1.0f / (1.0f + expf(-logit));
  return prob * 100.0f;
}}

// Returns 0=STABLE, 1=UNSTEADY, 2=FATIGUE, 3=STUMBLE_SLIP
inline int classifyGaitState(const float z[5]) {{
{tree_cpp}
}}

inline const char* mlStateName(int s) {{
  switch (s) {{
    case 0: return "STABLE";
    case 1: return "UNSTEADY";
    case 2: return "FATIGUE";
    case 3: return "STUMBLE";
    default: return "?";
  }}
}}
"""
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header)
    print(f"\nExported trained model to {out_path}")


if __name__ == "__main__":
    main()
```

---

### 4.7 Offline Side-by-Side Session Comparator (`tools/compare_models.py`)

**Spec:**
- Takes a calibration CSV (`--cal data/normal_walk_*.csv`) and any test session CSV (`--test data/unsteady_*.csv`).
- Runs `PyGaitFeatureExtractor` on both, fits the user's personal baseline on `--cal`, and plots **Engine A (`statScore`) vs. Engine B (`mlScore`)** over time with Green (<30), Amber (30–60), and Red (>60) bands, plus prints false-alarm rate and peak latency.
- Directly parses `LR_INTERCEPT` and `LR_WEIGHTS` from `firmware/libraries/WalkAssist/walkassist_model.h` so you are testing the exact weights flashed to the Arduino.

```python
#!/usr/bin/env python3
"""Replay a calibration + test 100 Hz session and plot Statistical Z-Score vs. ML Risk Score.

Usage:
    python3 tools/compare_models.py --cal data/normal_walk.csv --test data/unsteady_walk.csv
"""

import argparse
import re
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

from extract_features import extract_file
from train_and_export import MIN_STD, stat_zscore_risk


def load_lr_from_header(header_path):
    txt = Path(header_path).read_text()
    b = float(re.search(r"LR_INTERCEPT\s*=\s*([-\d.]+)f", txt).group(1))
    w_raw = re.search(r"LR_WEIGHTS\[5\]\s*=\s*\{([^}]+)\}", txt).group(1)
    w = np.array([float(x.replace("f", "").strip()) for x in w_raw.split(",")])
    return b, w


def ml_risk(Z, b, w):
    logits = b + Z @ w
    return 100.0 / (1.0 + np.exp(-logits))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--cal", required=True, help="Normal walk 100 Hz CSV for baseline")
    p.add_argument("--test", required=True, help="Test session 100 Hz CSV")
    p.add_argument("--model", default="firmware/libraries/WalkAssist/walkassist_model.h")
    args = p.parse_args()

    cal_rows = np.array([r[4:9] for r in extract_file(args.cal, "u", 0) if r[4] > 10.0])
    test_rows = np.array([r[4:9] for r in extract_file(args.test, "u", 0) if r[4] > 10.0])
    if len(cal_rows) < 5 or len(test_rows) == 0:
        raise SystemExit("Not enough walking windows in calibration or test CSV.")

    mu = cal_rows.mean(axis=0)
    sd = np.maximum(cal_rows.std(axis=0), MIN_STD)
    Z = np.clip((test_rows - mu) / sd, -6.0, 6.0)

    b, w = load_lr_from_header(args.model)
    s_stat = stat_zscore_risk(Z)
    s_ml = ml_risk(Z, b, w)
    t = np.arange(len(Z))

    print(f"Windows: {len(Z)} | Stat >30: {(s_stat>=30).mean()*100:.1f}%, >60: {(s_stat>=60).mean()*100:.1f}%"
          f" | ML >30: {(s_ml>=30).mean()*100:.1f}%, >60: {(s_ml>=60).mean()*100:.1f}%")

    plt.figure(figsize=(10, 4))
    plt.axhspan(0, 30, color="green", alpha=0.08)
    plt.axhspan(30, 60, color="orange", alpha=0.08)
    plt.axhspan(60, 100, color="red", alpha=0.08)
    plt.plot(t, s_stat, label="Engine A: Statistical Z-Score", linewidth=2)
    plt.plot(t, s_ml, label="Engine B: On-Device ML (LR)", linewidth=2, linestyle="--")
    plt.ylim(0, 105)
    plt.xlabel("Walking Window (s)")
    plt.ylabel("Risk Score (0–100)")
    plt.title(f"Side-by-Side Risk Score: {Path(args.test).name}")
    plt.legend()
    plt.tight_layout()
    plt.show()


if __name__ == "__main__":
    main()
```

---

### 4.8 Side-by-Side Integration in `cane_brain.h` and `walkassist.ino`

**Spec for integrating into `firmware/libraries/WalkAssist/cane_brain.h`:**
Rather than replacing `CaneBrain`, add a lightweight side-by-side extension inside `CaneBrain`:

1. Include `"gait_features.h"` and `"walkassist_model.h"`.
2. Add an enum `ScoringMode`:
   ```cpp
   enum class ScoringMode : uint8_t { STAT_ONLY, ML_ONLY, HYBRID };
   ```
3. Add members to `CaneBrain`:
   ```cpp
   ScoringMode scoringMode = ScoringMode::HYBRID;  // toggle live via Serial 'm'
   GaitFeatureExtractor gaitExt_;
   GaitBaseline gaitBase_;
   float mlScore_ = 0.0f;
   int mlState_ = 0;         // 0=STABLE, 1=UNSTEADY, 2=FATIGUE, 3=STUMBLE
   float lastFeats_[GAIT_NUM_FEATURES] = {0};
   float lastZ_[GAIT_NUM_FEATURES] = {0};
   ```
4. Hook into the existing `CaneBrain` lifecycle (4 small touchpoints):
   - **`enter(CaneState::CALIBRATING, now)`**: call `gaitBase_.beginCalibration();`.
   - **`finishCalibration()`**: call `gaitBase_.finishCalibration();`.
   - **`update(now, h, hOk, t, tOk, gripped, g)`**: call `gaitExt_.update(now, h, hOk, t, tOk, lastFeats_)`. When it returns `true` (once per second):
     - If `state_ == CaneState::CALIBRATING && gripped_`: call `gaitBase_.addCalibrationWindow(lastFeats_);`.
     - If `state_ == CaneState::ACTIVE && gripped_ && lastFeats_[0] >= 10.0f`:
       1. `gaitBase_.computeZScores(lastFeats_, lastZ_);`
       2. `float rawMl = computeRiskScore(lastZ_);`
       3. `mlScore_ = 0.7f * mlScore_ + 0.3f * rawMl;` (same EMA smoothing as `score_`)
       4. `mlState_ = classifyGaitState(lastZ_);`
       5. If `mlState_ == 3` and `scoringMode != ScoringMode::STAT_ONLY`: `stumbles_++; out_->playBeep(Beep::NEAR_FALL, now); out_->flashLight(Light::AMBER_FLASH, 800, now);`
       6. Slow online adaptation: if `score_ < 25.0f && mlScore_ < 25.0f && mlState_ == 0`: `gaitBase_.adapt(lastFeats_);`
     - If `!walking_`: decay `mlScore_ *= 0.85f;` alongside `score_ *= 0.85f;`.
   - **`effectiveScore()` & `effectiveFatigue()`** used by `updateLevel()` and `applyActiveOutputs()`:
     ```cpp
     float effectiveScore() const {
       if (scoringMode == ScoringMode::STAT_ONLY) return score_;
       if (scoringMode == ScoringMode::ML_ONLY)   return mlScore_;
       return (score_ > mlScore_) ? score_ : mlScore_;  // HYBRID: conservative max
     }
     bool effectiveFatigue() const {
       if (scoringMode == ScoringMode::STAT_ONLY) return fatigue_;
       if (scoringMode == ScoringMode::ML_ONLY)   return mlState_ == 2;
       return fatigue_ || (mlState_ == 2);
     }
     ```
5. In `firmware/walkassist/walkassist.ino`:
   - Add `'m'` to `handleSerialCommands()` to cycle `STAT_ONLY` → `ML_ONLY` → `HYBRID`.
   - Update `printStatus()` to print both engines every second:
     ```cpp
     Serial.print(" | mode "); Serial.print(modeName(brain.scoringMode));
     Serial.print(" | stat "); Serial.print(brain.score(), 0);
     Serial.print(" ml "); Serial.print(brain.mlScore(), 0);
     Serial.print(" ("); Serial.print(mlStateName(brain.mlState())); Serial.print(")");
     ```

---

## 5. End-to-End Workflow (From Bench to Demo)

1. **Install Python dependencies** (update `tools/requirements.txt` to include `pandas` and `scikit-learn`):
   ```bash
   pip3 install -r tools/requirements.txt
   ```
2. **Collect labeled data** (choose either path — both feed the same CSV):
   - *Path A (Raw 100 Hz, recommended — lets you plot waveforms & replay both engines):*
     Flash `firmware/imu_logger`, record with `tools/log_serial.py --label <name>`, then run:
     ```bash
     python3 tools/extract_features.py data/normal_*.csv --user sharabh --label 0
     python3 tools/extract_features.py data/unsteady_*.csv --user sharabh --label 1
     python3 tools/extract_features.py data/fatigue_*.csv --user sharabh --label 2
     python3 tools/extract_features.py data/stumble_*.csv --user sharabh --label 3
     ```
   - *Path B (Direct 1 Hz features, fastest):*
     Flash `firmware/ml_data_collector`, then run `tools/log_gait_features.py --user <name> --label <0|1|2|3> --seconds 90`.
3. **Train, benchmark side-by-side, and export C++ header**:
   ```bash
   python3 tools/train_and_export.py --data data/gait_dataset.csv
   ```
   This prints Leave-One-User-Out ROC-AUC for **both** the Statistical Z-Score checker and the ML model, and writes `firmware/libraries/WalkAssist/walkassist_model.h`.
4. **Verify offline on held-out sessions**:
   ```bash
   python3 tools/compare_models.py --cal data/normal_walk.csv --test data/unsteady_walk.csv
   ```
5. **Flash `firmware/walkassist` and demo**:
   - Open Serial Monitor (115200) to see `stat <0-100> ml <0-100> (<STATE>)` every second.
   - Press `m` + Enter to switch live between `STAT_ONLY`, `ML_ONLY`, and `HYBRID` during testing or Q&A.
