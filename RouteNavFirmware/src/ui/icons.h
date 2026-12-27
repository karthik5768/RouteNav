// ============================================================================
//  icons.h - turn icons (stem, bend, arrowhead).
// ============================================================================
#pragma once
#include <Arduino.h>

// type: 0 straight, 1 left, 2 right, 3 slight left, 4 slight right, 5 sharp left, 6 sharp right, 7 u-turn, 8 arrive.
// s = size in pixels (about 10 for the map plate, 7 for the RPM cluster).
void drawManeuver(int cx, int cy, uint8_t type, float s, uint16_t col);

// Shows all nine icons on screen (ICON_TEST = 1 in config.h).
void drawIconTest();
