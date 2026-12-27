// ============================================================================
//  config.h - every setting you are likely to change lives here.
// ============================================================================
#pragma once
#include <Arduino.h>

// ---------------- Display wiring ----------------
// The module has VCC, GND, SCL, SDA, DC, CS, RST.
#define PIN_SCK   7              // module pin SCL
#define PIN_MOSI  6              // module pin SDA
#define PIN_DC    5
#define PIN_CS    10
#define PIN_RST   4
#define SCREEN_ROTATION 0        // 0..3, change if the picture is upside down
#define SPI_HZ    80000000       // lower to 40000000 if the picture glitches


// ---------------- RPM input (spark pickup) ----------------
// One interrupt per spark,
// the median of the last three gaps is used, so a missed or extra spark is ignored.
#define RPM_ENABLED          1
#define PIN_RPM              3
#define RPM_SPARKS_PER_REV   1.0f      // 1.0 = one spark per revolution (Single cylinder 4  stroke with wasted spark). 0.5 = one spark per 2 revs(no wasted spark).
#define RPM_HOLDOFF_US       3000      // ignore ringing after a spark
#define RPM_TIMEOUT_US       500000    // no spark for 0.5 s -> 0 RPM

// ---------------- RPM gauge scale ----------------
#define RPM_MAX              10000     // end of the dial (use a multiple of 1000)
#define RPM_WARN             7000      // ring / dial turn amber from here
#define RPM_REDLINE          8500      // ... and red from here. Set these to suit your bike.

// ---------------- Defaults (the app overrides these over BLE once it connects) ----------------
#define DEFAULT_THEME        0         // 0 dark, 1 light, 2 GTA, 3 radar
#define DEFAULT_TILT         0         // 0..100 percent
#define DEFAULT_TILES        0         // 1 = draw parks / water / buildings
#define DEFAULT_RPM_RING     0         // 1 = RPM ring around the map
#define DEFAULT_RPM_FULL     0         // 1 = full-screen analogue RPM cluster

// ---------------- Behaviour ----------------
#define DEMO_WITHOUT_PHONE   1         // 1 = run a fake route (and fake RPM) until a phone connects
#define RPM_DEMO             1         // in demo mode, sweep a fake RPM so the gauge can be seen on the bench
#define DEMO_SPEED_MPS       11.0f
#define FRAME_MS             40        // 40 ms = 25 fps target
#define ROUTE_GLOW           1         // 1 = soft glow under the route line
#define ROUTE_W              6         // route line width in pixels
#define TILT_K_MAX           0.006f    // perspective at 100% tilt: bigger = flatter horizon, more road visible
#ifndef ICON_TEST
#define ICON_TEST            0         // 1 = show all nine turn icons on screen (to check them)
#endif

// ---------------- Memory budget (what the display can hold) ----------------
#define MAX_PTS              800       // route points
#define MAX_ROAD_PTS         1700      // background road points
#define MAX_ROAD_LINES       500
#define MAX_TRI              700       // background triangles (parks, water, buildings)

// ---------------- BLE ----------------
#define BLE_NAME   "RouteNav"
#define SVC_UUID   "7a0c0001-3d1e-4c36-9a6a-5c1d2b9e0001"
#define RX_UUID    "7a0c0002-3d1e-4c36-9a6a-5c1d2b9e0001"

// ---------------- Map view geometry ----------------
static const int   CX = 120, CY = 165;       // where "you" are drawn (lower middle)
static const float ZOOM_SLOW = 0.95f;        // pixels per metre when slow
static const float ZOOM_FAST = 0.45f;        // pixels per metre when fast

static const float D2R = 0.0174532925f;
static const float M_PER_UDEG = 0.11132f;    // metres per micro-degree of latitude
