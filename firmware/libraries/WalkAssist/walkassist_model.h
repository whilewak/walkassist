// WALKASSIST - On-device ML model (Logistic Regression + Depth-3 Decision Tree).
// Pre-training fallback stub; overwritten by tools/train_and_export.py.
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
