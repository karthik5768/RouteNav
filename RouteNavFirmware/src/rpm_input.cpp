#include "rpm_input.h"
#include "config.h"
#include "demo.h"

static volatile uint32_t lastEdgeUs = 0;
static volatile uint32_t per[3] = {0, 0, 0};      // last three gaps between sparks, newest first
static volatile uint8_t  validPer = 0;            // how many of them are real
static float shown = 0;

void IRAM_ATTR rpmIsr() {
  uint32_t t = micros();
  uint32_t dt = t - lastEdgeUs;
  if (dt < RPM_HOLDOFF_US) return;                // ringing after a spark
  lastEdgeUs = t;
  if (dt > RPM_TIMEOUT_US) { validPer = 0; return; }   // first spark after a stop: no gap to measure yet
  per[2] = per[1]; per[1] = per[0]; per[0] = dt;
  if (validPer < 3) validPer++;
}

void rpmReset() { lastEdgeUs = 0; per[0] = per[1] = per[2] = 0; validPer = 0; shown = 0; }

void rpmBegin() {
#if RPM_ENABLED
  pinMode(PIN_RPM, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_RPM), rpmIsr, RISING);
#endif
}

static uint32_t median3(uint32_t a, uint32_t b, uint32_t c) {
  if (a > b) { uint32_t t = a; a = b; b = t; }
  if (b > c) { uint32_t t = b; b = c; c = t; }
  if (a > b) { uint32_t t = a; a = b; b = t; }
  return b;
}

float rpmNow(uint32_t nowUs) {
#if !RPM_ENABLED
  return 0;
#else
  noInterrupts();
  uint32_t last = lastEdgeUs, p0 = per[0], p1 = per[1], p2 = per[2];
  uint8_t v = validPer;
  interrupts();
  if (v == 0 || p0 == 0) return 0;
  if ((int32_t)(nowUs - last) > (int32_t)RPM_TIMEOUT_US) return 0;
  uint32_t period = (v >= 3) ? median3(p0, p1, p2) : p0;
  if (period == 0) return 0;
  return 60.0e6f / ((float)period * RPM_SPARKS_PER_REV);
#endif
}

void rpmFrameUpdate(uint32_t now) {
  float target = (RPM_DEMO && isDemoMode()) ? demoRpm(now) : rpmNow(micros());
  if (target < 0) target = 0;
  if (target > RPM_MAX * 1.05f) target = RPM_MAX * 1.05f;
  shown += (target - shown) * 0.4f;                // smoothing so the needle glides
  if (target < 1.0f && shown < 25.0f) shown = 0;
}

float rpmShown() { return shown; }
