// ============================================================================
//  rpm_input.h - engine RPM from the spark pickup (one interrupt per spark).
// ============================================================================
#pragma once
#include <Arduino.h>

void  rpmBegin();                    // attach the interrupt on PIN_RPM
void  rpmFrameUpdate(uint32_t now);  // call once per frame: reads the pin (or the demo sweep) and smooths it
float rpmShown();                    // smoothed RPM for drawing
float rpmNow(uint32_t nowUs);        // raw RPM from the last spark gaps (median of 3), 0 if the engine is off

void IRAM_ATTR rpmIsr();             // the interrupt handler (public so it can be tested on a PC)
void rpmReset();                     // forget all captured sparks (tests)
