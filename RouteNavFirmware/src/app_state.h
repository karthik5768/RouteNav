// ============================================================================
//  app_state.h - data shared between the BLE task, the demo and the drawing code.
//  The BLE callback only ever writes here; the main loop copies "staging" data
//  into the "active" arrays that the drawing code reads (applyPendingUpdates).
// ============================================================================
#pragma once
#include <Arduino.h>
#include "config.h"

struct Pose { int32_t lat, lon; uint16_t hdg10, spd_cms; uint32_t t; bool valid; };
struct Nav  { uint8_t type; uint16_t dist; char name[16]; uint32_t t; bool valid; };

// Display options chosen in the phone app (packet 0x40).
struct DisplaySettings {
  uint8_t theme;     // 0 dark, 1 light, 2 GTA, 3 radar
  float   tilt;      // 0..1
  bool    tiles;     // parks / water / buildings
  bool    rpmRing;   // RPM ring around the map
  bool    rpmFull;   // full-screen RPM cluster
};
extern DisplaySettings gSet;

extern portMUX_TYPE stateMux;
extern Pose gPose;
extern Nav  gNav;
void getSnapshot(Pose &p, Nav &n);

// Route: active (drawn) and staging (filled over BLE).
extern int32_t aLat[MAX_PTS], aLon[MAX_PTS], sLat[MAX_PTS], sLon[MAX_PTS];
extern uint16_t aCount, sCount;
extern uint8_t  aCong[MAX_PTS], sCong[MAX_PTS];   // traffic level of the segment starting at each route point (0 none/unknown, 1 low, 2 moderate, 3 heavy, 4 severe)
extern int routeHint;                          // where we last were along the route (search start)

// Background roads: points are decimetres east/north of the set's origin.
extern int16_t  rdX[MAX_ROAD_PTS], rdY[MAX_ROAD_PTS];
extern uint16_t rdStart[MAX_ROAD_LINES];
extern uint8_t  rdCnt[MAX_ROAD_LINES], rdCls[MAX_ROAD_LINES];
extern uint16_t rdLines, rdPts;
extern int32_t  rdOLat, rdOLon;
extern float    rdCos;
extern int16_t  sdX[MAX_ROAD_PTS], sdY[MAX_ROAD_PTS];
extern uint16_t sdStart[MAX_ROAD_LINES];
extern uint8_t  sdCnt[MAX_ROAD_LINES], sdCls[MAX_ROAD_LINES];
extern uint16_t sdLines, sdPts;
extern int32_t  sdOLat, sdOLon;

// Background triangles, 6 int16 each (x0 y0 x1 y1 x2 y2), class 0 park / 1 water / 2 building.
extern int16_t  tfV[MAX_TRI * 6], sfV[MAX_TRI * 6];
extern uint8_t  tfC[MAX_TRI], sfC[MAX_TRI];
extern uint16_t tfN, sfN;
extern bool demoRoadsActive;                   // the active road set is the built-in demo one

// Flags set by the BLE callback, handled by the main loop.
extern volatile bool swapPending, clearPending, roadSwapPending, settingsPending;
extern volatile bool phoneSeen, bleConnected;
extern volatile uint8_t settingsTheme, settingsTilt, settingsTiles, settingsRpm;

// Call once per loop: applies settings, clears and swaps staged data in.
void applyPendingUpdates();
