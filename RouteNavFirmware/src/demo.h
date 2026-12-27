// ============================================================================
//  demo.h - fake route, roads and RPM so the display can be tested without a phone.
// ============================================================================
#pragma once
#include <Arduino.h>
#include "app_state.h"

static inline bool isDemoMode() { return DEMO_WITHOUT_PHONE && !phoneSeen; }

void  buildDemoRoute();
void  buildDemoRoads();
void  demoTick(uint32_t now);      // moves the fake car, sets gPose / gNav
void  demoUpdate(uint32_t now);    // builds what is missing and ticks, only while in demo mode
float demoRpm(uint32_t now);       // slow sweep up and down the dial
