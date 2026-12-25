// Vehicle health score: turns 2 s of motion + temperature into four fault severities (0..1) with the
// random forest in health_model.h. Plain C++ so ml/test_health.py can run the same code on a laptop.
// The features must match features() in ml/train_health.py.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "health_model.h"

#define HEALTH_N 200      // samples per window (2 s at 100 Hz)
#define HEALTH_FEATURES 9
#define HEALTH_FAULTS 4   // wheel, loose, drag, heat

static const char *const HEALTH_FAULT_NAMES[HEALTH_FAULTS] = {
  "Wheel out of balance", "Loose part", "Motor working too hard", "Motor overheating"};

// s[i] = ax ay az (m/s2) gx gy gz (deg/s). tempC = NAN when the probe is missing.
static void healthFeatures(const float (*s)[6], float tempC, float heating, float *f) {
  static float a[HEALTH_N], cosT[HEALTH_N], hann[HEALTH_N];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < HEALTH_N; i++) {
      cosT[i] = cosf(2 * (float)M_PI * i / HEALTH_N);
      hann[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (HEALTH_N - 1));
    }
    ready = true;
  }
  float mean = 0, ss = 0, peak = 0;
  for (int i = 0; i < HEALTH_N; i++) mean += a[i] = sqrtf(s[i][0] * s[i][0] + s[i][1] * s[i][1] + s[i][2] * s[i][2]);
  mean /= HEALTH_N;
  for (int i = 0; i < HEALTH_N; i++) {
    a[i] -= mean;
    ss += a[i] * a[i];
    if (fabsf(a[i]) > peak) peak = fabsf(a[i]);
  }
  float vib = sqrtf(ss / HEALTH_N);

  float rot = 0;
  for (int c = 3; c < 6; c++) {
    float m = 0, v = 0;
    for (int i = 0; i < HEALTH_N; i++) m += s[i][c];
    m /= HEALTH_N;
    for (int i = 0; i < HEALTH_N; i++) v += (s[i][c] - m) * (s[i][c] - m);
    rot += v / HEALTH_N;
  }

  // Power at 1 to 49.5 Hz in 0.5 Hz steps, split at 8 and 20 Hz.
  float band[3] = {0, 0, 0}, total = 1e-9f, top = 0;
  for (int k = 2; k < HEALTH_N / 2; k++) {
    float re = 0, im = 0;
    for (int i = 0, p = 0; i < HEALTH_N; i++) {
      float x = a[i] * hann[i];
      re += x * cosT[p];
      im += x * cosT[(p + HEALTH_N * 3 / 4) % HEALTH_N];  // sine
      p += k;
      if (p >= HEALTH_N) p -= HEALTH_N;
    }
    float pw = re * re + im * im;
    band[k < 16 ? 0 : k < 40 ? 1 : 2] += pw;
    total += pw;
    if (pw > top) top = pw;
  }
  bool probe = !isnan(tempC);
  const float out[HEALTH_FEATURES] = {vib, sqrtf(rot), band[0] / total, band[1] / total, band[2] / total,
                                      peak / (vib + 1e-6f), top / total, probe ? tempC : 30.0f, probe ? heating : 0.0f};
  memcpy(f, out, sizeof out);
}

static void healthPredict(const float *f, float *severity) {
  uint32_t sum[HEALTH_FAULTS] = {0};
  for (int t = 0; t < HM_TREES; t++) {
    uint16_t n = HM_ROOT[t];
    while (HM_FEAT[n] >= 0) n = f[HM_FEAT[n]] <= HM_THR[n] ? n + 1 : HM_RIGHT[n];
    for (int j = 0; j < HEALTH_FAULTS; j++) sum[j] += HM_LEAF[HM_RIGHT[n] * HEALTH_FAULTS + j];
  }
  for (int j = 0; j < HEALTH_FAULTS; j++) severity[j] = sum[j] / (255.0f * HM_TREES);
}
