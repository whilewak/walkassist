// WALKASSIST - the cane's "brain": step detection, personal baseline, risk score,
// and the grip + motion state machine (fall, dropped cane, parked).
//
// Feed it one sample every 10 ms (100 Hz) with update(). It drives the LED and
// buzzer through a CaneOutput. No ML: per-step features and z-scores against the
// user's own baseline.
//
// How it decides (README, Phases 4-7):
//   Steps       a tip strike = the tip IMU's |acceleration| jumping above strikeG
//               (falls back to the handle IMU, scaled, if the tip IMU is missing)
//   Baseline    calibration walk: mean and spread of the stride time (time between
//               strikes), plus the handle's "upright" gravity direction
//   Score       0-100 from how far the recent stride rhythm is from the baseline:
//               irregular rhythm (variability) counts most, much slower/faster
//               strides count too. Smoothed per step, decays while standing.
//   Levels      green < 30, amber >= 30 (rhythm ticks at the user's own cadence, or
//               "rest" beeps if the strides are much slower = fatigue),
//               red = score >= 60 for 8 s (stop-and-rest beeps)
//   Fall/drop   when the cane lies flat (> 60 deg from upright) and still for 1.5 s:
//                 gripped                    -> fall countdown (double tap cancels) -> alarm
//                 not gripped, impact, grip
//                   released well before it  -> dropped cane: locator chirps until gripped
//                 not gripped, impact, grip
//                   lost at the impact        -> wait 5 s for a re-grip, else fall countdown
//                 not gripped, no impact     -> parked (laid down): quiet until gripped
//               Then it re-arms only once the cane has been upright again for 1 s.
//   Gestures    double tap = accept baseline / "I'm OK" (cancels a fall, resets the score)
//               triple tap = re-calibrate (while not walking)
//
// All thresholds are in `cfg` and can be changed at run time (see walkassist.ino).

#pragma once
#include <Arduino.h>
#include <math.h>
#include "cane_imu.h"
#include "cane_touch.h"
#include "cane_output.h"
#include "gait_features.h"
#include "walkassist_model.h"

enum class CaneState : uint8_t {
  WAIT, CALIBRATING, CONFIRM, ACTIVE, PARKED, DROPPED, REGRIP_WAIT, FALL_COUNTDOWN, FALL_ALARM
};
enum class RiskLevel : uint8_t { GREEN, AMBER, RED };
enum class ScoringMode : uint8_t { STAT_ONLY, ML_ONLY, HYBRID };

inline const char* scoringModeName(ScoringMode m) {
  switch (m) {
    case ScoringMode::STAT_ONLY: return "STAT";
    case ScoringMode::ML_ONLY: return "ML";
    case ScoringMode::HYBRID: return "HYBRID";
  }
  return "?";
}

inline const char* stateName(CaneState s) {
  switch (s) {
    case CaneState::WAIT: return "WAIT (grip and walk to calibrate)";
    case CaneState::CALIBRATING: return "CALIBRATING";
    case CaneState::CONFIRM: return "CONFIRM (double tap to accept)";
    case CaneState::ACTIVE: return "ACTIVE";
    case CaneState::PARKED: return "PARKED";
    case CaneState::DROPPED: return "DROPPED";
    case CaneState::REGRIP_WAIT: return "REGRIP_WAIT";
    case CaneState::FALL_COUNTDOWN: return "FALL_COUNTDOWN";
    case CaneState::FALL_ALARM: return "FALL_ALARM";
  }
  return "?";
}

inline const char* levelName(RiskLevel l) {
  switch (l) {
    case RiskLevel::GREEN: return "green";
    case RiskLevel::AMBER: return "amber";
    case RiskLevel::RED: return "red";
  }
  return "?";
}

struct BrainConfig {
  // steps
  float strikeG = 1.8f;          // tip |a| (g) above this = a strike
  float rearmG = 1.3f;           // must drop below this before the next strike counts
  float handleScale = 0.6f;      // handle-IMU fallback: thresholds closer to 1 g
  uint16_t minStrideMs = 300;    // strikes closer than this are ignored (bounce)
  uint16_t maxStrideMs = 2500;   // a longer gap ends the walking bout
  // calibration
  uint32_t calibrateMs = 30000;  // demo: 30 s; real use: 5 min
  uint8_t calibrateMinSteps = 15;
  uint32_t autoAcceptMs = 30000; // accept the baseline anyway if nobody double taps
  // score
  float amberOn = 30, amberOff = 20, redOn = 60, redOff = 40;
  uint32_t redHoldMs = 8000;     // score must stay >= redOn this long to go red
  // fall / drop
  float impactG = 2.5f;          // handle |a| above this = impact
  float flatDeg = 60;            // tilt from upright above this = lying flat
  float stillDps = 25;           // gyro below this ...
  float stillTolG = 0.2f;        // ... and |a| within 1 +- this = still
  uint32_t stillMs = 1500;       // flat and still this long = decide
  uint32_t impactWindowMs = 4000;
  uint32_t releaseLeadMs = 300;  // released this long before the impact = dropped
  uint32_t regripWaitMs = 5000;
  uint32_t uprightRearmMs = 1000;
};

class CaneBrain {
 public:
  BrainConfig cfg;
  ScoringMode scoringMode = ScoringMode::HYBRID;
  void (*log)(const char*) = nullptr;   // event messages (set to a Serial printer)

  GaitExtractorConfig& gaitCfg() { return gaitExt_.cfg; }

  void begin(CaneOutput* out, uint32_t now) {
    out_ = out;
    enter(CaneState::WAIT, now);
  }

  // Start a new calibration (same as a triple tap).
  void recalibrate(uint32_t now) { enter(CaneState::CALIBRATING, now); }

  // Back to normal: ACTIVE if there is a baseline, else WAIT.
  void reset(uint32_t now) {
    score_ = 0; mlScore_ = 0; mlState_ = 0;
    level_ = RiskLevel::GREEN; highSince_ = 0; hasHigh_ = false;
    fallArmed_ = false;
    enter(hasBaseline_ ? CaneState::ACTIVE : CaneState::WAIT, now);
  }

  void update(uint32_t now, const ImuSample& h, bool hOk, const ImuSample& t, bool tOk,
              bool gripped, Gesture g) {
    float hMag = hOk ? mag3(h.ax, h.ay, h.az) : 1.0f;
    float hGyro = hOk ? mag3(h.gx, h.gy, h.gz) : 0.0f;

    gaitExt_.cfg.tipStrikeG = cfg.strikeG;
    gaitExt_.cfg.tipRearmG = cfg.rearmG;
    gaitExt_.cfg.handleScale = cfg.handleScale;

    // grip edges
    if (gripped != gripped_) {
      gripped_ = gripped;
      if (!gripped) { lastRelease_ = now; hasRelease_ = true; }
    }
    // impacts (handle)
    if (hOk && hMag > cfg.impactG) { lastImpact_ = now; hasImpact_ = true; }

    // steps
    if (tOk) detectStrike(now, mag3(t.ax, t.ay, t.az), true);
    else if (hOk) detectStrike(now, hMag, false);
    walking_ = strideCount_ >= 2 && hasStrike_ && (now - lastStrike_) < cfg.maxStrideMs;

    // 1-second 5-feature gait window (shared with ml_data_collector)
    if (gaitExt_.update(now, h, hOk, t, tOk, lastFeats_)) {
      if (state_ == CaneState::CALIBRATING && gripped_) {
        gaitBase_.addCalibrationWindow(lastFeats_);
      } else if (state_ == CaneState::ACTIVE && gripped_ && lastFeats_[0] >= 10.0f) {
        gaitBase_.computeZScores(lastFeats_, lastZ_);
        float rawMl = computeRiskScore(lastZ_);
        mlScore_ = 0.7f * mlScore_ + 0.3f * rawMl;
        mlState_ = classifyGaitState(lastZ_);
        if (mlState_ == 3 && scoringMode != ScoringMode::STAT_ONLY) {
          stumbles_++;
          say("ML: stumble/slip detected");
          out_->playBeep(Beep::NEAR_FALL, now);
          out_->flashLight(Light::AMBER_FLASH, 800, now);
        }
        if (score_ < 25.0f && mlScore_ < 25.0f && mlState_ == 0) {
          gaitBase_.adapt(lastFeats_);
        }
      }
    }

    // tilt, stillness, gravity reference
    if (hOk) updateTilt(h, hMag, hGyro, now);
    if (state_ == CaneState::CALIBRATING && gripped_ && hOk) {
      refSum_[0] += h.ax; refSum_[1] += h.ay; refSum_[2] += h.az; refN_++;
    }

    // score decays while not walking
    if (!walking_ && now - lastDecay_ >= 1000) {
      score_ *= 0.85f;
      mlScore_ *= 0.85f;
      if (mlScore_ < 15.0f) mlState_ = 0;
      lastDecay_ = now;
    }

    stateMachine(now, g);
  }

  // ---- status, for printing ----
  CaneState state() const { return state_; }
  RiskLevel level() const { return level_; }
  float score() const { return score_; }
  float mlScore() const { return mlScore_; }
  int mlState() const { return mlState_; }
  float effectiveScore() const {
    if (scoringMode == ScoringMode::STAT_ONLY) return score_;
    if (scoringMode == ScoringMode::ML_ONLY) return mlScore_;
    return (score_ > mlScore_) ? score_ : mlScore_;
  }
  bool effectiveFatigue() const {
    if (scoringMode == ScoringMode::STAT_ONLY) return fatigue_;
    if (scoringMode == ScoringMode::ML_ONLY) return mlState_ == 2;
    return fatigue_ || (mlState_ == 2);
  }
  float lastFeature(int i) const { return (i >= 0 && i < GAIT_NUM_FEATURES) ? lastFeats_[i] : 0.0f; }
  float lastZScore(int i) const { return (i >= 0 && i < GAIT_NUM_FEATURES) ? lastZ_[i] : 0.0f; }
  bool hasMlBaseline() const { return gaitBase_.valid; }
  bool walking() const { return walking_; }
  bool gripped() const { return gripped_; }
  uint32_t steps() const { return steps_; }
  float strideMs() const { return mean_; }
  float strideCv() const { return cv_; }
  float baseStrideMs() const { return baseMean_; }
  float baseCv() const { return baseCv_; }
  bool hasBaseline() const { return hasBaseline_; }
  float tiltDeg() const { return tiltDeg_; }
  bool flat() const { return flat_; }
  bool fatigue() const { return fatigue_; }
  uint16_t stumbles() const { return stumbles_; }
  uint16_t calSteps() const { return calN_; }

 private:
  static float mag3(float x, float y, float z) { return sqrtf(x * x + y * y + z * z); }
  void say(const char* m) { if (log) log(m); }

  // ------------------------------------------------------------------ steps --
  void detectStrike(uint32_t now, float a, bool tip) {
    float thr = tip ? cfg.strikeG : 1 + (cfg.strikeG - 1) * cfg.handleScale;
    float rearm = tip ? cfg.rearmG : 1 + (cfg.rearmG - 1) * cfg.handleScale;
    if (a < rearm) armed_ = true;
    if (!armed_ || a <= thr) return;
    if (hasStrike_ && now - lastStrike_ < cfg.minStrideMs) return;
    armed_ = false;
    uint32_t dt = now - lastStrike_;
    bool had = hasStrike_;
    hasStrike_ = true;
    lastStrike_ = now;
    steps_++;
    if (!had || dt > cfg.maxStrideMs) {       // first strike of a new walking bout
      strideCount_ = 0;
      ringN_ = 0;
      return;
    }
    strideCount_++;
    ring_[ringHead_] = dt;
    ringHead_ = (ringHead_ + 1) % RING;
    if (ringN_ < RING) ringN_++;
    windowStats();
    if (state_ == CaneState::CALIBRATING && gripped_) {
      calN_++; calSum_ += dt; calSumSq_ += (float)dt * dt;
    }
    if (state_ == CaneState::ACTIVE) scoreStep();
  }

  void windowStats() {
    float s = 0, ss = 0;
    for (uint8_t i = 0; i < ringN_; i++) { s += ring_[i]; ss += (float)ring_[i] * ring_[i]; }
    mean_ = s / ringN_;
    float var = ss / ringN_ - mean_ * mean_;
    cv_ = (var > 0 ? sqrtf(var) : 0) / mean_;
  }

  void scoreStep() {
    if (ringN_ < 5 || !hasBaseline_) return;
    float zv = (cv_ - baseCv_) / baseCvStd_;
    float zc = (mean_ - baseMean_) / baseMeanStd_;
    float raw = 20 * (zv > 0 ? zv : 0) + 8 * (fabsf(zc) > 1 ? fabsf(zc) - 1 : 0);
    if (raw > 100) raw = 100;
    score_ = 0.7f * score_ + 0.3f * raw;
    fatigue_ = zc > 2.5f && zv < 1;
  }

  void finishCalibration() {
    baseMean_ = calSum_ / calN_;
    float var = calSumSq_ / calN_ - baseMean_ * baseMean_;
    float sd = var > 0 ? sqrtf(var) : 0;
    baseCv_ = sd / baseMean_;
    baseCvStd_ = baseCv_ * 0.5f > 0.03f ? baseCv_ * 0.5f : 0.03f;
    baseMeanStd_ = sd > 0.08f * baseMean_ ? sd : 0.08f * baseMean_;
    if (refN_ > 100) {
      float n = mag3(refSum_[0], refSum_[1], refSum_[2]);
      ref_[0] = refSum_[0] / n; ref_[1] = refSum_[1] / n; ref_[2] = refSum_[2] / n;
      refValid_ = true;
    }
    hasBaseline_ = true;
    gaitBase_.finishCalibration();
    say("baseline learned: double tap to accept, triple tap to redo");
  }

  // --------------------------------------------------------- tilt, stillness --
  void updateTilt(const ImuSample& h, float hMag, float gyro, uint32_t now) {
    bool stillNow = gyro < cfg.stillDps && fabsf(hMag - 1) < cfg.stillTolG;
    if (stillNow) { if (!still_) { still_ = true; stillSince_ = now; } }
    else still_ = false;
    if (refValid_ && hMag > 0.5f) {
      float c = (h.ax * ref_[0] + h.ay * ref_[1] + h.az * ref_[2]) / hMag;
      if (c > 1) c = 1;
      if (c < -1) c = -1;
      tiltDeg_ = acosf(c) * 57.29578f;
    }
    flat_ = refValid_ && tiltDeg_ > cfg.flatDeg;
    if (!flat_) { if (!upright_) { upright_ = true; uprightSince_ = now; } }
    else upright_ = false;
    if (!fallArmed_ && upright_ && now - uprightSince_ >= cfg.uprightRearmMs) fallArmed_ = true;
  }

  bool flatStill(uint32_t now) const { return flat_ && still_ && now - stillSince_ >= cfg.stillMs; }

  // ----------------------------------------------------------- risk levels --
  void updateLevel(uint32_t now) {
    float activeScore = effectiveScore();
    bool activeFatigue = effectiveFatigue();
    if (activeScore >= cfg.redOn) { if (!hasHigh_) { hasHigh_ = true; highSince_ = now; } }
    else hasHigh_ = false;
    RiskLevel before = level_;
    switch (level_) {
      case RiskLevel::GREEN:
        if (activeScore >= cfg.amberOn) level_ = RiskLevel::AMBER;
        break;
      case RiskLevel::AMBER:
        if (activeScore < cfg.amberOff) level_ = RiskLevel::GREEN;
        else if (hasHigh_ && now - highSince_ >= cfg.redHoldMs) level_ = RiskLevel::RED;
        break;
      case RiskLevel::RED:
        if (activeScore < cfg.redOff) level_ = RiskLevel::AMBER;
        break;
    }
    if (level_ != before) {
      if (level_ == RiskLevel::GREEN) say("level: green (stable)");
      if (level_ == RiskLevel::AMBER) say(activeFatigue ? "level: amber (fatigue: rest beeps)" : "level: amber (unsteady: rhythm ticks)");
      if (level_ == RiskLevel::RED) say("level: red (high risk: stop and rest)");
    }
  }

  void applyActiveOutputs(uint32_t now) {
    bool activeFatigue = effectiveFatigue();
    out_->setLight(level_ == RiskLevel::GREEN ? Light::GREEN
                   : level_ == RiskLevel::AMBER ? Light::AMBER : Light::RED, now);
    if (level_ == RiskLevel::RED) out_->setBeep(Beep::STOP_REST, now);
    else if (level_ == RiskLevel::AMBER && activeFatigue) out_->setBeep(Beep::REST, now);
    else if (level_ == RiskLevel::AMBER && walking_) out_->setRhythm((uint16_t)baseMean_, now);
    else out_->setBeep(Beep::OFF, now);
  }

  // --------------------------------------------------------- state machine --
  void ack(uint32_t now) {
    out_->playBeep(Beep::ACK, now);
    out_->flashLight(Light::WHITE, 150, now);
  }

  void decideFallOrDrop(uint32_t now) {
    if (gripped_) {
      say("flat and still while gripped: possible fall -> countdown (double tap = I'm OK)");
      enter(CaneState::FALL_COUNTDOWN, now);
    } else if (hasImpact_ && now - lastImpact_ <= cfg.impactWindowMs) {
      bool releasedFirst = !hasRelease_ || lastRelease_ + cfg.releaseLeadMs < lastImpact_;
      if (releasedFirst) {
        say("let go, then impact: dropped cane -> locator (grip to stop)");
        enter(CaneState::DROPPED, now);
      } else {
        say("grip lost at the impact: waiting 5 s for a re-grip");
        enter(CaneState::REGRIP_WAIT, now);
      }
    } else {
      say("laid down without an impact: parked");
      enter(CaneState::PARKED, now);
    }
  }

  void stateMachine(uint32_t now, Gesture g) {
    switch (state_) {
      case CaneState::WAIT:
        if (g == GESTURE_TRIPLE_TAP) { ack(now); enter(CaneState::CALIBRATING, now); }
        else if (gripped_ && walking_) enter(CaneState::CALIBRATING, now);
        break;

      case CaneState::CALIBRATING:
        if (g == GESTURE_TRIPLE_TAP) { ack(now); enter(CaneState::CALIBRATING, now); }
        else if (now - stateAt_ >= cfg.calibrateMs && calN_ >= cfg.calibrateMinSteps) {
          finishCalibration();
          enter(CaneState::CONFIRM, now);
        }
        break;

      case CaneState::CONFIRM:
        if (g == GESTURE_DOUBLE_TAP) { ack(now); say("baseline accepted"); enter(CaneState::ACTIVE, now); }
        else if (g == GESTURE_TRIPLE_TAP) { ack(now); enter(CaneState::CALIBRATING, now); }
        else if (now - stateAt_ >= cfg.autoAcceptMs) { say("baseline accepted (no tap)"); enter(CaneState::ACTIVE, now); }
        else if (now - lastConfirmBeep_ >= 5000) { out_->playBeep(Beep::CONFIRM, now); lastConfirmBeep_ = now; }
        break;

      case CaneState::ACTIVE:
        if (g == GESTURE_DOUBLE_TAP) {
          ack(now);
          score_ = 0; mlScore_ = 0; mlState_ = 0;
          level_ = RiskLevel::GREEN; hasHigh_ = false;
          say("I'm OK: score reset");
        } else if (g == GESTURE_TRIPLE_TAP && !walking_) {
          ack(now);
          enter(CaneState::CALIBRATING, now);
          break;
        }
        updateLevel(now);
        applyActiveOutputs(now);
        if (fallArmed_ && flatStill(now)) decideFallOrDrop(now);
        break;

      case CaneState::PARKED:
        if (gripped_) enter(CaneState::ACTIVE, now);
        break;

      case CaneState::DROPPED:
        if (gripped_) { ack(now); say("cane picked up"); enter(CaneState::ACTIVE, now); }
        break;

      case CaneState::REGRIP_WAIT:
        if (gripped_) { stumbles_++; say("re-gripped: logged as a stumble"); enter(CaneState::ACTIVE, now); }
        else if (now - stateAt_ >= cfg.regripWaitMs) { say("no re-grip: possible fall -> countdown"); enter(CaneState::FALL_COUNTDOWN, now); }
        break;

      case CaneState::FALL_COUNTDOWN:
        if (g == GESTURE_DOUBLE_TAP) { ack(now); say("fall cancelled (I'm OK)"); enter(CaneState::ACTIVE, now); }
        else if (out_->countdownDone(now)) { say("not cancelled: FALL ALARM"); enter(CaneState::FALL_ALARM, now); }
        break;

      case CaneState::FALL_ALARM:
        if (g == GESTURE_DOUBLE_TAP) { ack(now); say("alarm stopped"); enter(CaneState::ACTIVE, now); }
        break;
    }
  }

  void enter(CaneState s, uint32_t now) {
    state_ = s;
    stateAt_ = now;
    switch (s) {
      case CaneState::WAIT:
        out_->setLight(Light::BLUE, now);
        out_->setBeep(Beep::OFF, now);
        break;
      case CaneState::CALIBRATING:
        calN_ = 0; calSum_ = 0; calSumSq_ = 0;
        refSum_[0] = refSum_[1] = refSum_[2] = 0; refN_ = 0;
        score_ = 0; mlScore_ = 0; mlState_ = 0;
        gaitBase_.beginCalibration();
        level_ = RiskLevel::GREEN; hasHigh_ = false;
        out_->setLight(Light::BLUE_BLINK, now);
        out_->setBeep(Beep::OFF, now);
        say("calibrating: keep walking normally");
        break;
      case CaneState::CONFIRM:
        out_->setLight(Light::GREEN, now);
        out_->setBeep(Beep::OFF, now);
        out_->playBeep(Beep::CONFIRM, now);
        lastConfirmBeep_ = now;
        break;
      case CaneState::ACTIVE:
        out_->setBeep(Beep::OFF, now);
        applyActiveOutputs(now);
        break;
      case CaneState::PARKED:
        fallArmed_ = false;
        out_->setLight(Light::OFF, now);
        out_->setBeep(Beep::OFF, now);
        break;
      case CaneState::DROPPED:
        fallArmed_ = false;
        out_->setLight(Light::LOCATE, now);
        out_->setBeep(Beep::LOCATOR, now);
        break;
      case CaneState::REGRIP_WAIT:
        fallArmed_ = false;
        out_->setLight(Light::AMBER_FLASH, now);
        out_->setBeep(Beep::OFF, now);
        out_->playBeep(Beep::NEAR_FALL, now);
        break;
      case CaneState::FALL_COUNTDOWN:
        fallArmed_ = false;
        out_->setLight(Light::RED_FLASH, now);
        out_->setBeep(Beep::COUNTDOWN, now);
        break;
      case CaneState::FALL_ALARM:
        out_->setLight(Light::RED_FLASH, now);
        out_->setBeep(Beep::ALARM, now);
        break;
    }
  }

  static const uint8_t RING = 10;

  CaneOutput* out_ = nullptr;
  CaneState state_ = CaneState::WAIT;
  uint32_t stateAt_ = 0;

  // grip / impact
  bool gripped_ = false, hasRelease_ = false, hasImpact_ = false;
  uint32_t lastRelease_ = 0, lastImpact_ = 0;

  // steps
  bool armed_ = true, hasStrike_ = false, walking_ = false;
  uint32_t lastStrike_ = 0, steps_ = 0;
  uint16_t strideCount_ = 0;
  uint16_t ring_[RING] = {0};
  uint8_t ringHead_ = 0, ringN_ = 0;
  float mean_ = 0, cv_ = 0;

  // baseline
  bool hasBaseline_ = false;
  uint16_t calN_ = 0;
  float calSum_ = 0, calSumSq_ = 0;
  float baseMean_ = 1000, baseCv_ = 0.1f, baseCvStd_ = 0.05f, baseMeanStd_ = 80;
  float refSum_[3] = {0, 0, 0};
  uint32_t refN_ = 0;
  float ref_[3] = {0, 0, 1};
  bool refValid_ = false;
  uint32_t lastConfirmBeep_ = 0;

  // score
  float score_ = 0;
  bool fatigue_ = false;
  RiskLevel level_ = RiskLevel::GREEN;
  bool hasHigh_ = false;
  uint32_t highSince_ = 0, lastDecay_ = 0;
  uint16_t stumbles_ = 0;

  // side-by-side ML engine (5-feature 1 Hz)
  GaitFeatureExtractor gaitExt_;
  GaitBaseline gaitBase_;
  float mlScore_ = 0.0f;
  int mlState_ = 0;
  float lastFeats_[GAIT_NUM_FEATURES] = {0};
  float lastZ_[GAIT_NUM_FEATURES] = {0};

  // tilt / stillness
  float tiltDeg_ = 0;
  bool flat_ = false, still_ = false, upright_ = false, fallArmed_ = false;
  uint32_t stillSince_ = 0, uprightSince_ = 0;
};
