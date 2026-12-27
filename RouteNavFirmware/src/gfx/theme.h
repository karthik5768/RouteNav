// ============================================================================
//  theme.h - colours for the four map styles and the style flags.
//  Add or tweak a style in theme.cpp (applyTheme).
// ============================================================================
#pragma once
#include <Arduino.h>

#define C565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define COL_WHITE 0xFFFF

// Map
extern uint16_t COL_BG, COL_RING, COL_GLOW, COL_ROUTE, COL_PASSED;
extern uint16_t COL_ROAD0, COL_ROAD1, COL_ROAD2;          // side streets, main roads, motorways
extern uint16_t COL_PARK, COL_WATER, COL_BLDG;            // background tiles
// HUD
extern uint16_t COL_PINK, COL_PLATE, COL_TEXT, COL_DIM, COL_OK, COL_BAD, COL_ICON;
extern uint16_t COL_TRAF_MOD, COL_TRAF_HEAVY, COL_TRAF_SEVERE;   // traffic colours on the route
extern uint16_t COL_AVATAR, COL_OUTLINE;                  // your arrow, dark edges
// RPM
extern uint16_t COL_RPM_LO, COL_RPM_MID, COL_RPM_HI;      // below warn / warn zone / red zone
extern uint16_t COL_RPM_TRACK;                            // unlit part of the ring
extern uint16_t COL_FACE, COL_DIAL_DIM, COL_NEEDLE;       // full RPM cluster

// Which style is active (set by applyTheme).
extern bool gtaOn, radarOn, chevronOn;                    // chevronOn = GTA or radar (notched arrow, speed readout)

// Colour of a route segment for a traffic level (0 none / 1 low = the normal route colour).
uint16_t trafficColor(uint8_t level);

void applyTheme(int mode);                                // 0 dark, 1 light, 2 GTA, 3 radar
