/*
  RouteNav - scrolling route line for an ESP32-C3 with a 240x240 round GC9A01 display.

  The phone (routenav_phone.html) does the GPS, routing and rerouting.
  The ESP32 stores the route and redraws it every frame, rotated so that "up"
  is the direction you are heading. With no phone connected it runs a demo route
  so you can test the display on its own.

  Arduino IDE setup
  - Board: "ESP32C3 Dev Module", USB CDC On Boot = Enabled
  - Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)" (BLE + graphics is too big for the default)
  - Library Manager: install "GFX Library for Arduino" (by moononournation)
  - BLE comes with the ESP32 board package.
  - Put this file in a folder called routenav_esp32c3 before opening it.

  BLE packets (little-endian) written to the RX characteristic:
    0x01 total:u16                        begin a new route
    0x02 start:u16 {lat:i32 lon:i32}*     route points in micro-degrees
    0x03                                  route complete, swap it in
    0x10 lat:i32 lon:i32 hdg:u16 spd:u16  position (hdg = degrees*10, spd = cm/s)
    0x11 type:u8 dist:u16 name...         next maneuver (ASCII name, up to 15 chars)
    0x20                                  clear the route
    0x40 style:u8 tilt:u8 tiles:u8        display options: style 0 dark, 1 light, 2 GTA, 3 radar;
                                          tilt 0..100 (0 = flat top-down view); tiles 1 = draw parks/water/buildings
    0x34 {cls:u8 k:u8 {6 x i16}*k}*       (in a road set) filled triangles in decimetres from the origin;
                                          cls 0 park, 1 water, 2 building
    0x30 lat:i32 lon:i32                  start a background-road set (origin, micro-degrees)
    0x31 {cls:u8 n:u8 {dx:i16 dy:i16}*n}* road lines, dx east / dy north of the origin in decimetres
                                          (cls 0 side street, 1 main road, 2 motorway)
    0x32                                  road set complete, swap it in
  Maneuver types: 0 straight, 1 left, 2 right, 3 slight left, 4 slight right,
                  5 sharp left, 6 sharp right, 7 u-turn, 8 arrive
*/

#include <Arduino_GFX_Library.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <math.h>
#include <string.h>
// Display pins

// ---------------- Settings ----------------
// Display wiring (change to match yours). The module has VCC, GND, SCL, SDA, DC, CS, RST.
#define PIN_SCK   7      // module pin SCL
#define PIN_MOSI  6      // module pin SDA
#define PIN_DC    5
#define PIN_CS    10
#define PIN_RST   4
#define SCREEN_ROTATION 0        // 0..3, change if the picture is upside down
#define SPI_HZ    80000000       // lower to 40000000 if the picture glitches

#define DEMO_WITHOUT_PHONE 1     // 1 = run a fake route until a phone connects
#define DEMO_SPEED_MPS 11.0f
#define FRAME_MS  40             // 40 ms = 25 fps target
#define ROUTE_GLOW 1             // 1 = soft glow under the route line
#define DEFAULT_THEME 0          // 0 dark, 1 light, 2 GTA, 3 radar. Normally set from the app (packet 0x40)
#define DEFAULT_TILES 0          // 1 = draw background tiles (parks, water, buildings)
#define DEFAULT_TILT  0          // 0..100 percent
#define TILT_K_MAX 0.006f        // perspective at 100%: bigger = flatter horizon, more road visible
#define ROUTE_W   6              // route line width in pixels
#ifndef ICON_TEST
#define ICON_TEST 0              // 1 = show all nine turn icons on screen (to check them)
#endif

#define MAX_ROAD_PTS   1700      // background road points the display can hold
#define MAX_ROAD_LINES 500
#define MAX_TRI        700       // background triangles (parks, water, buildings)

#define SVC_UUID "7a0c0001-3d1e-4c36-9a6a-5c1d2b9e0001"
#define RX_UUID  "7a0c0002-3d1e-4c36-9a6a-5c1d2b9e0001"

static const int   CX = 120, CY = 165;       // where "you" are drawn (lower middle)
static const float ZOOM_SLOW = 0.95f;        // pixels per metre when slow
static const float ZOOM_FAST = 0.45f;        // pixels per metre when fast

// ---------------- Colours ----------------
#define C565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
static uint16_t COL_BG     = C565(6, 8, 16);
static uint16_t COL_RING   = C565(30, 36, 56);
static uint16_t COL_GLOW   = C565(0, 70, 90);
static uint16_t COL_ROUTE  = C565(0, 230, 255);
static uint16_t COL_PASSED = C565(60, 70, 90);
static uint16_t COL_ROAD0  = C565(34, 42, 64);    // side streets
static uint16_t COL_ROAD1  = C565(62, 74, 102);   // main roads
static uint16_t COL_ROAD2  = C565(92, 106, 142);  // motorways
static uint16_t COL_WHITE  = C565(255, 255, 255);
static uint16_t COL_PINK   = C565(255, 60, 120);
static uint16_t COL_PLATE  = C565(14, 18, 32);
static uint16_t COL_TEXT   = C565(235, 240, 250);
static uint16_t COL_DIM    = C565(130, 140, 160);
static uint16_t COL_OK     = C565(60, 220, 120);
static uint16_t COL_BAD    = C565(255, 90, 90);

static uint16_t COL_ICON   = C565(255, 255, 255);   // turn icon on the plate
static uint16_t COL_AVATAR  = C565(255, 60, 120);   // your arrow
static uint16_t COL_OUTLINE = C565(110, 20, 60);    // dark edge of your arrow, GTA road edges and route edge
static uint16_t COL_PARK   = C565(16, 52, 34);      // background tiles
static uint16_t COL_WATER  = C565(10, 36, 80);
static uint16_t COL_BLDG   = C565(36, 46, 74);
static bool gtaOn = false, radarOn = false, chevronOn = false, tilesOn = DEFAULT_TILES;

// Themes: 0 dark, 1 light, 2 GTA. Called at start and whenever the app changes the setting.
void applyTheme(int mode) {
  gtaOn = (mode == 2);
  radarOn = (mode == 3);
  chevronOn = gtaOn || radarOn;
  if (mode == 3) {                                  // radar: grey ground, dark roads, green parks, white buildings, red motorways
    COL_BG = C565(176, 176, 182);  COL_RING = C565(0, 0, 0);       COL_GLOW = C565(20, 20, 20);
    COL_ROUTE = C565(255, 205, 30); COL_PASSED = C565(140, 130, 90);
    COL_PINK = C565(222, 186, 110); COL_PLATE = C565(20, 20, 24);  COL_TEXT = C565(245, 245, 245);
    COL_DIM = C565(60, 60, 66);    COL_OK = C565(40, 120, 50);     COL_BAD = C565(190, 30, 30);
    COL_ROAD0 = C565(52, 54, 58);  COL_ROAD1 = C565(44, 46, 50);   COL_ROAD2 = C565(120, 34, 44);
    COL_ICON = C565(245, 245, 245); COL_AVATAR = C565(250, 250, 250); COL_OUTLINE = C565(0, 0, 0);
    COL_PARK = C565(98, 134, 74);  COL_WATER = C565(76, 116, 176); COL_BLDG = C565(248, 248, 248);
  } else if (mode == 2) {                                  // GTA: slate radar, light roads, gold motorways, purple route
    COL_BG = C565(44, 56, 72);     COL_RING = C565(12, 16, 24);    COL_GLOW = C565(26, 12, 46);
    COL_ROUTE = C565(195, 100, 255); COL_PASSED = C565(92, 74, 122);
    COL_PINK = C565(255, 70, 170); COL_PLATE = C565(16, 20, 30);   COL_TEXT = C565(240, 242, 246);
    COL_DIM = C565(150, 160, 175); COL_OK = C565(120, 220, 120);   COL_BAD = C565(255, 90, 90);
    COL_ROAD0 = C565(112, 126, 142); COL_ROAD1 = C565(176, 186, 196); COL_ROAD2 = C565(240, 205, 110);
    COL_ICON = C565(245, 245, 245); COL_AVATAR = C565(245, 245, 245); COL_OUTLINE = C565(14, 18, 28);
    COL_PARK = C565(60, 98, 66);   COL_WATER = C565(40, 76, 128); COL_BLDG = C565(66, 80, 98);
  } else if (mode == 1) {
    COL_BG = C565(238, 241, 246);  COL_RING = C565(190, 198, 212); COL_GLOW = C565(150, 205, 245);
    COL_ROUTE = C565(0, 110, 255); COL_PASSED = C565(170, 178, 192);
    COL_PINK = C565(235, 40, 100); COL_PLATE = C565(255, 255, 255); COL_TEXT = C565(25, 30, 45);
    COL_DIM = C565(110, 118, 135); COL_OK = C565(20, 150, 80);     COL_BAD = C565(210, 40, 40);
    COL_ROAD0 = C565(208, 214, 225); COL_ROAD1 = C565(178, 187, 203); COL_ROAD2 = C565(140, 150, 172);
    COL_ICON = C565(20, 25, 40);   COL_AVATAR = C565(235, 40, 100); COL_OUTLINE = C565(140, 20, 60);
    COL_PARK = C565(205, 228, 200); COL_WATER = C565(172, 208, 240); COL_BLDG = C565(214, 218, 228);
  } else {
    COL_BG = C565(6, 8, 16);       COL_RING = C565(30, 36, 56);    COL_GLOW = C565(0, 70, 90);
    COL_ROUTE = C565(0, 230, 255); COL_PASSED = C565(60, 70, 90);
    COL_PINK = C565(255, 60, 120); COL_PLATE = C565(14, 18, 32);   COL_TEXT = C565(235, 240, 250);
    COL_DIM = C565(130, 140, 160); COL_OK = C565(60, 220, 120);    COL_BAD = C565(255, 90, 90);
    COL_ROAD0 = C565(34, 42, 64);  COL_ROAD1 = C565(62, 74, 102);  COL_ROAD2 = C565(92, 106, 142);
    COL_ICON = C565(255, 255, 255); COL_AVATAR = C565(255, 60, 120); COL_OUTLINE = C565(110, 20, 60);
    COL_PARK = C565(16, 52, 34);   COL_WATER = C565(10, 36, 80);   COL_BLDG = C565(36, 46, 74);
  }
}

static float tiltLevel = DEFAULT_TILT / 100.0f;   // 0..1
volatile bool settingsPending = false;
volatile uint8_t settingsTheme = 0, settingsTilt = 0, settingsTiles = 0;

static const float D2R = 0.0174532925f;
static const float M_PER_UDEG = 0.11132f;    // metres per micro-degree of latitude

// ---------------- Display ----------------
Arduino_DataBus *bus   = new Arduino_ESP32SPI(PIN_DC, PIN_CS, PIN_SCK, PIN_MOSI, GFX_NOT_DEFINED);
Arduino_GFX     *panel = new Arduino_GC9A01(bus, PIN_RST, SCREEN_ROTATION, true /* IPS */);
Arduino_Canvas  *gfx   = new Arduino_Canvas(240, 240, panel);   // full frame buffer = no flicker

// ---------------- Shared state ----------------
struct Pose { int32_t lat, lon; uint16_t hdg10, spd_cms; uint32_t t; bool valid; };
struct Nav  { uint8_t type; uint16_t dist; char name[16]; uint32_t t; bool valid; };

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Pose gPose = {};
Nav  gNav  = {};

#define MAX_PTS 800
int32_t aLat[MAX_PTS], aLon[MAX_PTS];   // active route (used for drawing)
int32_t sLat[MAX_PTS], sLon[MAX_PTS];   // staging route (filled over BLE)
uint16_t aCount = 0, sCount = 0;

// Background roads: active set (drawn) and staging set (filled over BLE). Points are decimetres from the origin.
int16_t  rdX[MAX_ROAD_PTS], rdY[MAX_ROAD_PTS];
uint16_t rdStart[MAX_ROAD_LINES];
uint8_t  rdCnt[MAX_ROAD_LINES], rdCls[MAX_ROAD_LINES];
uint16_t rdLines = 0, rdPts = 0;
int32_t  rdOLat = 0, rdOLon = 0;
float    rdCos = 1.0f;
int16_t  sdX[MAX_ROAD_PTS], sdY[MAX_ROAD_PTS];
uint16_t sdStart[MAX_ROAD_LINES];
uint8_t  sdCnt[MAX_ROAD_LINES], sdCls[MAX_ROAD_LINES];
uint16_t sdLines = 0, sdPts = 0;
int32_t  sdOLat = 0, sdOLon = 0;
// Background triangles (parks, water, buildings): active and staging copies, 6 int16 per triangle.
int16_t  tfV[MAX_TRI * 6], sfV[MAX_TRI * 6];
uint8_t  tfC[MAX_TRI], sfC[MAX_TRI];
uint16_t tfN = 0, sfN = 0;
volatile bool roadSwapPending = false;
static bool demoRoadsActive = false;

volatile bool swapPending  = false;
volatile bool clearPending = false;
volatile bool phoneSeen    = false;
volatile bool bleConnected = false;

// ---------------- BLE ----------------
static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline int32_t  rd32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }

void handlePacket(const uint8_t *d, size_t n) {
  if (n < 1) return;
  if (!phoneSeen) { phoneSeen = true; clearPending = true; }   // stop the demo on first contact
  switch (d[0]) {
    case 0x01:                                  // begin route
      sCount = 0;
      portENTER_CRITICAL(&mux); gPose.valid = false; portEXIT_CRITICAL(&mux);
      break;
    case 0x02: {                                // route chunk
      if (n < 3) break;
      uint16_t start = rd16(d + 1);
      size_t k = (n - 3) / 8;
      for (size_t i = 0; i < k; i++) {
        uint32_t idx = (uint32_t)start + i;
        if (idx >= MAX_PTS) break;
        sLat[idx] = rd32(d + 3 + 8 * i);
        sLon[idx] = rd32(d + 7 + 8 * i);
        if (idx + 1 > sCount) sCount = (uint16_t)(idx + 1);
      }
      break;
    }
    case 0x03:                                  // route complete
      if (sCount >= 2) swapPending = true;
      break;
    case 0x10:                                  // position
      if (n >= 13) {
        Pose p;
        p.lat = rd32(d + 1);
        p.lon = rd32(d + 5);
        p.hdg10 = rd16(d + 9);
        p.spd_cms = rd16(d + 11);
        p.t = millis();
        p.valid = true;
        portENTER_CRITICAL(&mux); gPose = p; portEXIT_CRITICAL(&mux);
      }
      break;
    case 0x11:                                  // next maneuver
      if (n >= 4) {
        Nav v;
        v.type = d[1];
        v.dist = rd16(d + 2);
        size_t L = n - 4;
        if (L > 15) L = 15;
        memcpy(v.name, d + 4, L);
        v.name[L] = 0;
        v.t = millis();
        v.valid = true;
        portENTER_CRITICAL(&mux); gNav = v; portEXIT_CRITICAL(&mux);
      }
      break;
    case 0x20:
      clearPending = true;
      break;
    case 0x40:                                  // display options
      if (n >= 2) {
        settingsTheme = d[1];
        settingsTilt = n >= 3 ? d[2] : 0;
        settingsTiles = n >= 4 ? d[3] : 0;
        settingsPending = true;
      }
      break;
    case 0x30:                                  // begin road set
      if (n >= 9) { sdOLat = rd32(d + 1); sdOLon = rd32(d + 5); sdLines = 0; sdPts = 0; sfN = 0; }
      break;
    case 0x31: {                                // road lines
      size_t o = 1;
      while (o + 2 <= n) {
        uint8_t cls = d[o], cnt = d[o + 1];
        o += 2;
        if (cnt < 2 || o + (size_t)cnt * 4 > n) break;
        if (sdLines >= MAX_ROAD_LINES || sdPts + cnt > MAX_ROAD_PTS) break;
        sdStart[sdLines] = sdPts;
        sdCnt[sdLines] = cnt;
        sdCls[sdLines] = cls;
        for (uint8_t i = 0; i < cnt; i++) {
          sdX[sdPts + i] = (int16_t)rd16(d + o + 4 * i);
          sdY[sdPts + i] = (int16_t)rd16(d + o + 4 * i + 2);
        }
        sdPts += cnt;
        sdLines++;
        o += (size_t)cnt * 4;
      }
      break;
    }
    case 0x34: {                                // filled triangles
      size_t o = 1;
      while (o + 2 <= n) {
        uint8_t cls = d[o], k = d[o + 1];
        o += 2;
        if (o + (size_t)k * 12 > n) break;
        for (uint8_t i = 0; i < k && sfN < MAX_TRI; i++) {
          for (int q = 0; q < 6; q++) sfV[sfN * 6 + q] = (int16_t)rd16(d + o + 12 * i + 2 * q);
          sfC[sfN++] = cls;
        }
        o += (size_t)k * 12;
      }
      break;
    }
    case 0x32:                                  // road set complete
      if (sdLines > 0 || sfN > 0) roadSwapPending = true;
      break;
  }
}

class RxCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    uint8_t *d = c->getData();
    size_t n = c->getLength();
    if (d && n) handlePacket(d, n);
  }
};

class ServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer *s) override { bleConnected = true; }
  void onDisconnect(BLEServer *s) override {
    bleConnected = false;
    BLEDevice::startAdvertising();
  }
};

void setupBle() {
  BLEDevice::init("RouteNav");
  BLEDevice::setMTU(247);
  BLEServer *srv = BLEDevice::createServer();
  srv->setCallbacks(new ServerCb());
  BLEService *svc = srv->createService(SVC_UUID);
  BLECharacteristic *rx = svc->createCharacteristic(
      RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new RxCb());
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SVC_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
}

// ---------------- Drawing helpers ----------------
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

// Clip a line to a box a little bigger than the screen (Liang-Barsky).
bool clipLine(float &x0, float &y0, float &x1, float &y1) {
  const float xmin = -40, xmax = 280, ymin = -40, ymax = 280;
  float dx = x1 - x0, dy = y1 - y0, t0 = 0, t1 = 1;
  float p[4] = {-dx, dx, -dy, dy};
  float q[4] = {x0 - xmin, xmax - x0, y0 - ymin, ymax - y0};
  for (int k = 0; k < 4; k++) {
    if (p[k] == 0) {
      if (q[k] < 0) return false;
    } else {
      float r = q[k] / p[k];
      if (p[k] < 0) { if (r > t1) return false; if (r > t0) t0 = r; }
      else          { if (r < t0) return false; if (r < t1) t1 = r; }
    }
  }
  float nx0 = x0 + t0 * dx, ny0 = y0 + t0 * dy;
  float nx1 = x0 + t1 * dx, ny1 = y0 + t1 * dy;
  x0 = nx0; y0 = ny0; x1 = nx1; y1 = ny1;
  return true;
}

void thickLine(float x0, float y0, float x1, float y1, float w, uint16_t col) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.5f) { gfx->fillCircle((int)x0, (int)y0, (int)(w * 0.5f), col); return; }
  float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;
  int ax = (int)(x0 + nx), ay = (int)(y0 + ny);
  int bx = (int)(x0 - nx), by = (int)(y0 - ny);
  int cx = (int)(x1 + nx), cy = (int)(y1 + ny);
  int dX = (int)(x1 - nx), dY = (int)(y1 - ny);
  gfx->fillTriangle(ax, ay, bx, by, cx, cy, col);
  gfx->fillTriangle(bx, by, cx, cy, dX, dY, col);
}

void textCentered(const char *s, int cx, int y, int size, uint16_t col) {
  int w = (int)strlen(s) * 6 * size;
  gfx->setTextSize(size);
  gfx->setTextColor(col);
  gfx->setCursor(cx - w / 2, y);
  gfx->print(s);
}

// Turn icons: a stem, a bend and an arrowhead. s is the size in pixels (about 10).
void drawManeuver(int cx, int cy, uint8_t type, float s, uint16_t col) {
  const float w = 4.0f;                        // line width
  const float hw = s * 0.75f, hl = s * 0.8f;   // arrowhead half-width and length
  if (type == 8) {                             // arrive: target symbol
    gfx->fillCircle(cx, cy, (int)(s * 1.1f), col);
    gfx->fillCircle(cx, cy, (int)(s * 0.7f), COL_PLATE);
    gfx->fillCircle(cx, cy, (int)(s * 0.3f), col);
    return;
  }
  if (type == 7) {                             // u-turn: up, across, then down
    float o = s * 0.7f, top = cy - s * 0.7f, bot = cy + s * 0.2f;
    float xl = cx - o, xr = cx + o;
    thickLine(xl, cy + s, xl, top, w, col);
    thickLine(xl, top, xr, top, w, col);
    thickLine(xr, top, xr, bot, w, col);
    gfx->fillCircle((int)xl, (int)top, (int)(w / 2), col);     // round corners
    gfx->fillCircle((int)xr, (int)top, (int)(w / 2), col);
    gfx->fillTriangle((int)(xr - hw), (int)bot, (int)(xr + hw), (int)bot, (int)xr, (int)(bot + hl), col);
    return;
  }
  static const int16_t ang[7] = {0, -90, 90, -45, 45, -135, 135};
  if (type > 6) type = 0;
  float a = ang[type] * D2R, dx = sinf(a), dy = -cosf(a);      // direction after the turn
  bool sharp = type >= 5;
  float L  = sharp ? s * 1.2f : s;                             // length of the leg after the bend
  float by = sharp ? cy - s * 0.5f : (float)cy;                // bend is higher for sharp turns so the leg has room
  float sb = cy + s * (sharp ? 0.6f : 1.0f);                   // bottom of the stem
  float bx = cx - dx * L * 0.5f;                               // centre the icon sideways
  float ex = bx + dx * L, ey = by + dy * L;                    // end of the leg
  thickLine(bx, sb, bx, by, w, col);                           // stem
  thickLine(bx, by, ex, ey, w, col);                           // leg after the bend
  if (type != 0) gfx->fillCircle((int)bx, (int)by, (int)(w / 2), col);   // round bend
  float px = -dy, py = dx;                                     // perpendicular
  gfx->fillTriangle((int)(ex + dx * hl), (int)(ey + dy * hl),
                    (int)(ex + px * hw), (int)(ey + py * hw),
                    (int)(ex - px * hw), (int)(ey - py * hw), col);
}

// Hook for later: draw your fake buildings / background here (it is drawn under the route).
void drawBackground() {
  gfx->drawCircle(120, 120, 119, COL_RING);
}

// GTA radar rim: a dark band with a thin light line inside it. Drawn over the roads.
void drawGtaRing() {
  for (int r = 115; r <= 119; r++) gfx->drawCircle(120, 120, r, COL_OUTLINE);
  gfx->drawCircle(120, 120, 114, COL_DIM);
}

// Radar rim: a thick black band with an N badge that sits where north is (it swings round as you turn).
void drawRadarRing(float hdgDeg) {
  for (int r = 112; r <= 119; r++) gfx->drawCircle(120, 120, r, COL_OUTLINE);
  float a = -hdgDeg * D2R;
  int nx = 120 + (int)(114.0f * sinf(a)), ny = 120 - (int)(114.0f * cosf(a));
  gfx->fillCircle(nx, ny, 12, COL_OUTLINE);
  textCentered("N", nx, ny - 7, 2, COL_WHITE);
}

// One copy of your arrow. g = size factor, q = how squashed it is (1 = flat top-down), dy = downward shift.
static void avatarShape(int dy, float g, float q, uint16_t col, bool chevron) {
  if (chevron) {                                        // GTA blip: arrow with a notch at the back
    int ty = CY + (int)(-14 * g * q) + dy, by = CY + (int)(10 * g * q) + dy, ny = CY + (int)(4 * g * q) + dy;
    int hw = (int)(10 * g);
    gfx->fillTriangle(CX, ty, CX - hw, by, CX, ny, col);
    gfx->fillTriangle(CX, ty, CX + hw, by, CX, ny, col);
  } else {
    gfx->fillTriangle(CX, CY + (int)(-15 * g * q) + dy, CX - (int)(11 * g), CY + (int)(10 * g * q) + dy,
                      CX + (int)(11 * g), CY + (int)(10 * g * q) + dy, col);
  }
}

// tf = tilt amount 0..1. When tilted the arrow is squashed the way the road is, and gets a visible side wall.
void drawAvatar(float tf) {
  float q = 1.0f - 0.45f * tf;
  int depth = (int)(5.0f * tf + 0.5f);
  for (int d = depth; d >= 1; d--) avatarShape(d, chevronOn ? 1.3f : 1.0f, q, COL_OUTLINE, chevronOn);
  if (chevronOn) {
    avatarShape(0, 1.3f, q, COL_OUTLINE, true);
    avatarShape(0, 1.0f, q, COL_AVATAR, true);
  } else {
    avatarShape(0, 1.0f, q, COL_AVATAR, false);
    gfx->fillTriangle(CX, CY + (int)(-8 * q), CX - 6, CY + (int)(6 * q), CX + 6, CY + (int)(6 * q), COL_WHITE);
  }
}

void drawWaiting() {
  textCentered("RouteNav", 120, 92, 3, COL_TEXT);
  textCentered(bleConnected ? "phone connected" : "waiting for phone", 120, 128, 1,
               bleConnected ? COL_OK : COL_DIM);
  textCentered(bleConnected ? "set a destination" : "open the RouteNav page", 120, 142, 1, COL_DIM);
}

// ---------------- Route lookup ----------------
static int lastIdx = 0;

float segDist2(int i, int32_t lat0, int32_t lon0, float kE, float kN) {
  float ax = (float)(aLon[i] - lon0) * kE,     ay = (float)(aLat[i] - lat0) * kN;
  float bx = (float)(aLon[i + 1] - lon0) * kE, by = (float)(aLat[i + 1] - lat0) * kN;
  float dx = bx - ax, dy = by - ay;
  float l2 = dx * dx + dy * dy;
  float t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;
  if (t < 0) t = 0; else if (t > 1) t = 1;
  float px = ax + t * dx, py = ay + t * dy;
  return px * px + py * py;
}

// Index of the route segment closest to the given position.
int findSegment(int32_t lat0, int32_t lon0, float kE, float kN) {
  if (aCount < 2) return 0;
  if (lastIdx > aCount - 2) lastIdx = aCount - 2;
  int lo = imax(0, lastIdx - 30), hi = imin(aCount - 2, lastIdx + 60);
  float best = 1e12f;
  int bi = lastIdx;
  for (int pass = 0; pass < 2; pass++) {
    for (int i = lo; i <= hi; i++) {
      float d2 = segDist2(i, lat0, lon0, kE, kN);
      if (d2 < best) { best = d2; bi = i; }
    }
    if (best < 3600.0f || pass == 1) break;   // within 60 m: done, else search everything
    lo = 0; hi = aCount - 2;
  }
  lastIdx = bi;
  return bi;
}

// ---------------- Background roads ----------------
// One road segment, already in screen pixels. Thicker roads are drawn as two parallel lines.
static void drawRoadSeg(int x0, int y0, int x1, int y1, uint8_t cls, int wpx) {
  if ((x0 < -30 && x1 < -30) || (x0 > 270 && x1 > 270) || (y0 < -30 && y1 < -30) || (y0 > 270 && y1 > 270)) return;
  float fx0 = x0, fy0 = y0, fx1 = x1, fy1 = y1;
  bool inside = x0 >= -30 && x0 <= 270 && x1 >= -30 && x1 <= 270 &&
                y0 >= -30 && y0 <= 270 && y1 >= -30 && y1 <= 270;
  if (!inside && !clipLine(fx0, fy0, fx1, fy1)) return;
  int ax = (int)fx0, ay = (int)fy0, bx = (int)fx1, by = (int)fy1;
  uint16_t col = cls >= 2 ? COL_ROAD2 : (cls == 1 ? COL_ROAD1 : COL_ROAD0);
  if (radarOn) {                                         // radar: wide dark roads with round joints
    if (wpx < 2) wpx = 2;
    thickLine((float)ax, (float)ay, (float)bx, (float)by, (float)wpx, col);
    gfx->fillCircle(bx, by, wpx / 2, col);
    return;
  }
  bool flat = abs(bx - ax) > abs(by - ay);               // mostly flat: widen downwards, else sideways
  int ox = flat ? 0 : 1, oy = flat ? 1 : 0;
  if (gtaOn && cls >= 1) {                               // dark edges either side of the road
    gfx->drawLine(ax - ox, ay - oy, bx - ox, by - oy, COL_OUTLINE);
    gfx->drawLine(ax + 2 * ox, ay + 2 * oy, bx + 2 * ox, by + 2 * oy, COL_OUTLINE);
  }
  gfx->drawLine(ax, ay, bx, by, col);
  if (cls >= 1) gfx->drawLine(ax + ox, ay + oy, bx + ox, by + oy, col);
}

// Integer maths only: the C3 has no FPU, and a road set is up to ~1700 points per frame.
// A point given in decimetres from the set's origin goes to a screen position. dq is the perspective divisor x4096.
static inline void projectDm(int32_t xdm, int32_t ydm, int32_t vE, int32_t vN, int32_t S, int32_t C,
                             int32_t zq, int32_t tq, int &x, int &y, int32_t &dq) {
  int32_t e = xdm - vE, nn = ydm - vN;
  int32_t right = (e * C - nn * S) >> 8;
  int32_t fwd   = (e * S + nn * C) >> 8;
  int32_t fx = (right * zq) >> 10, fy = (fwd * zq) >> 10;    // flat-map pixels from the centre
  if (tq) {                                                  // tilted: things further ahead shrink towards the horizon
    dq = 4096 + fy * tq;
    if (dq < 2048) dq = 2048;
    x = CX + (int)(fx * 4096 / dq);
    y = CY - (int)(fy * 4096 / dq);
  } else {
    dq = 4096;
    x = CX + (int)fx;
    y = CY - (int)fy;
  }
}

struct View { int32_t vE, vN, S, C, zq, tq; float zoom; };

static View makeView(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt) {
  View v;
  v.vE = (int32_t)((float)(lon0 - rdOLon) * M_PER_UDEG * rdCos * 10.0f);    // our offset from the origin, dm
  v.vN = (int32_t)((float)(lat0 - rdOLat) * M_PER_UDEG * 10.0f);
  v.S = (int32_t)(s * 256.0f); v.C = (int32_t)(c * 256.0f);
  v.zq = (int32_t)(zoom * 0.1f * 1024.0f);                                   // pixels per decimetre, x1024
  v.tq = (int32_t)(tilt * 4096.0f);                                          // perspective strength, x4096 (0 = flat)
  v.zoom = zoom;
  return v;
}

// Background tiles: parks, then water, then buildings (the phone sends them in that order).
void drawFills(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt) {
  if (!tilesOn || tfN == 0) return;
  View v = makeView(lat0, lon0, s, c, zoom, tilt);
  for (uint16_t t = 0; t < tfN; t++) {
    int x[3], y[3];
    int32_t dq;
    const int16_t *q = tfV + (uint32_t)t * 6;
    for (int k = 0; k < 3; k++) projectDm(q[2 * k], q[2 * k + 1], v.vE, v.vN, v.S, v.C, v.zq, v.tq, x[k], y[k], dq);
    if ((x[0] < -20 && x[1] < -20 && x[2] < -20) || (x[0] > 260 && x[1] > 260 && x[2] > 260) ||
        (y[0] < -20 && y[1] < -20 && y[2] < -20) || (y[0] > 260 && y[1] > 260 && y[2] > 260)) continue;
    uint16_t col = tfC[t] == 0 ? COL_PARK : (tfC[t] == 1 ? COL_WATER : COL_BLDG);
    gfx->fillTriangle(x[0], y[0], x[1], y[1], x[2], y[2], col);
  }
}

// lat0/lon0 = where we are, s/c = sin/cos of the heading, zoom = pixels per metre.
void drawRoads(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt) {
  if (rdLines == 0) return;
  View v = makeView(lat0, lon0, s, c, zoom, tilt);
  static const float roadWidthM[3] = {5.0f, 7.0f, 9.0f};     // radar style: road width in metres
  for (uint16_t l = 0; l < rdLines; l++) {
    uint16_t st = rdStart[l];
    uint8_t cnt = rdCnt[l];
    uint8_t cls = rdCls[l];
    int px = 0, py = 0;
    for (uint8_t k = 0; k < cnt; k++) {
      int x, y;
      int32_t dq;
      projectDm(rdX[st + k], rdY[st + k], v.vE, v.vN, v.S, v.C, v.zq, v.tq, x, y, dq);
      if (k > 0) {
        int w = 0;
        if (radarOn) w = (int)(roadWidthM[cls > 2 ? 2 : cls] * zoom * 4096.0f / dq + 0.5f);
        drawRoadSeg(px, py, x, y, cls, w);
      }
      px = x; py = y;
    }
  }
}

// ---------------- Render ----------------
static float dispHdg = 0, dispZoom = ZOOM_SLOW;
static inline float wScale(float w) { return w < 2.0f ? 2.0f : w; }   // never thinner than 2 px
static bool hdgInit = false;
static float sx[440], sy[440], sw[440];   // screen position and size scale of each route point
static float dispTilt = 0;

void render(uint32_t now) {
#if ICON_TEST
  gfx->fillScreen(COL_BG);
  for (int i = 0; i < 9; i++) {
    int x = 60 + 60 * (i % 3), y = 64 + 56 * (i / 3);
    gfx->fillRoundRect(x - 26, y - 24, 52, 48, 8, COL_PLATE);
    drawManeuver(x, y + 2, (uint8_t)i, 10, COL_ICON);
    gfx->setTextSize(1);
    gfx->setTextColor(COL_DIM);
    gfx->setCursor(x - 3, y + 14);
    gfx->print(i);
  }
  gfx->flush();
  return;
#endif
  Pose p; Nav n;
  portENTER_CRITICAL(&mux); p = gPose; n = gNav; portEXIT_CRITICAL(&mux);

  gfx->fillScreen(COL_BG);
  drawBackground();

  if (aCount < 2 || !p.valid) {
    drawWaiting();
    gfx->flush();
    return;
  }

  // Predict where we are now from the last fix (the phone sends about 1 fix per second).
  float el = (now - p.t) / 1000.0f;
  if (el < 0) el = 0; else if (el > 2.0f) el = 2.0f;
  float v = p.spd_cms / 100.0f;
  float hdgT = p.hdg10 / 10.0f;
  float cosLat = cosf((float)p.lat * 1e-6f * D2R);
  float kE = M_PER_UDEG * cosLat, kN = M_PER_UDEG;
  float mE = v * el * sinf(hdgT * D2R), mN = v * el * cosf(hdgT * D2R);
  int32_t lat0 = p.lat + (int32_t)(mN / kN);
  int32_t lon0 = p.lon + (int32_t)(mE / kE);

  // Smooth heading and zoom so the view glides instead of jumping.
  if (!hdgInit) { dispHdg = hdgT; hdgInit = true; }
  float dh = hdgT - dispHdg;
  while (dh > 180) dh -= 360;
  while (dh < -180) dh += 360;
  dispHdg += dh * 0.25f;
  if (dispHdg < 0) dispHdg += 360; else if (dispHdg >= 360) dispHdg -= 360;
  float zt = ZOOM_SLOW - v * 3.6f * 0.008f;
  if (zt < ZOOM_FAST) zt = ZOOM_FAST;
  dispZoom += (zt - dispZoom) * 0.1f;

  float s = sinf(dispHdg * D2R), c = cosf(dispHdg * D2R);
  float tiltTarget = TILT_K_MAX * tiltLevel;                    // glide to the chosen tilt
  dispTilt += (tiltTarget - dispTilt) * 0.15f;
  if (fabsf(tiltTarget - dispTilt) < 0.00005f) dispTilt = tiltTarget;
  drawFills(lat0, lon0, s, c, dispZoom, dispTilt);       // parks, water, buildings
  drawRoads(lat0, lon0, s, c, dispZoom, dispTilt);       // under the route
  int idx = findSegment(lat0, lon0, kE, kN);
  int i0 = imax(0, idx - 15);
  int i1 = imin(aCount - 1, idx + (dispTilt > 0 ? 400 : 250));   // the tilted view sees further
  int m = i1 - i0 + 1;

  for (int k = 0; k < m; k++) {
    int gi = i0 + k;
    float dE = (float)(aLon[gi] - lon0) * kE;
    float dN = (float)(aLat[gi] - lat0) * kN;
    float right = dE * c - dN * s;
    float fwd   = dE * s + dN * c;
    float fx = right * dispZoom, fy = fwd * dispZoom;
    float dd = 1.0f + fy * dispTilt;
    if (dd < 0.5f) dd = 0.5f;
    sx[k] = CX + fx / dd;
    sy[k] = CY - fy / dd;
    sw[k] = 1.0f / dd;                                      // lines get thinner with distance
  }

#if ROUTE_GLOW
  for (int k = 0; k < m - 1; k++) {            // glow under the part ahead of us
    if (i0 + k < idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    float wg = wScale((ROUTE_W + 6) * 0.5f * (sw[k] + sw[k + 1]));
    thickLine(x0, y0, x1, y1, wg, COL_GLOW);
    gfx->fillCircle((int)x1, (int)y1, (int)(wg / 2), COL_GLOW);
  }
#endif
  for (int k = 0; k < m - 1; k++) {            // part already driven, dim
    if (i0 + k >= idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    thickLine(x0, y0, x1, y1, wScale(3 * 0.5f * (sw[k] + sw[k + 1])), COL_PASSED);
  }
  for (int k = 0; k < m - 1; k++) {            // the route ahead
    if (i0 + k < idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    float wr = wScale(ROUTE_W * 0.5f * (sw[k] + sw[k + 1]));
    thickLine(x0, y0, x1, y1, wr, COL_ROUTE);
    gfx->fillCircle((int)x1, (int)y1, (int)(wr / 2), COL_ROUTE);
  }
  if (i1 == aCount - 1) {                      // destination marker
    int dr = (int)(8 * sw[m - 1] + 0.5f); if (dr < 3) dr = 3;
    if (radarOn) {                             // radar: a square marker
      int mx = (int)sx[m - 1], my = (int)sy[m - 1];
      gfx->fillRect(mx - dr - 1, my - dr - 1, 2 * dr + 2, 2 * dr + 2, COL_OUTLINE);
      gfx->fillRect(mx - dr, my - dr, 2 * dr, 2 * dr, COL_PINK);
    } else {
      gfx->fillCircle((int)sx[m - 1], (int)sy[m - 1], dr, COL_PINK);
      gfx->fillCircle((int)sx[m - 1], (int)sy[m - 1], dr / 2, COL_BG);
    }
  }

  // You (always pointing up because the map rotates)
  if (gtaOn) drawGtaRing();
  else if (radarOn) drawRadarRing(dispHdg);
  drawAvatar(dispTilt / TILT_K_MAX);

  // Next maneuver + distance
  bool demo = DEMO_WITHOUT_PHONE && !phoneSeen;
  if (n.valid && (demo || now - n.t < 6000)) {
    char buf[16];
    if (n.dist < 1000) snprintf(buf, sizeof(buf), "%u m", (unsigned)n.dist);
    else               snprintf(buf, sizeof(buf), "%.1f km", n.dist / 1000.0f);
    gfx->fillRoundRect(54, 14, 132, 50, 14, COL_PLATE);
    drawManeuver(78, 41, n.type, 10, COL_ICON);
    gfx->setTextSize(2);
    gfx->setTextColor(COL_TEXT);
    gfx->setCursor(104, 31);
    gfx->print(buf);
    if (n.name[0]) {
      gfx->fillRoundRect(45, 196, 150, 16, 8, COL_PLATE);
      textCentered(n.name, 120, 200, 1, COL_TEXT);
    }
  }

  // Status line
  if (demo)                       textCentered("DEMO", 120, 220, 1, COL_DIM);
  else if (now - p.t > 5000)      textCentered("NO GPS", 120, 220, 1, COL_BAD);
  else if (chevronOn) {
    char sb[16];
    snprintf(sb, sizeof(sb), "%d KM/H", (int)(v * 3.6f + 0.5f));
    textCentered(sb, 120, 220, 1, COL_TEXT);
  }
  else                            textCentered("PHONE", 120, 220, 1, COL_OK);

  gfx->flush();
}

// ---------------- Demo route (no phone needed) ----------------
void buildDemoRoute() {
  const int32_t lat0 = 20000000, lon0 = 78000000;        // arbitrary place
  const float cosLat = cosf(20.0f * D2R);
  struct Seg { float len; float turnDeg; };
  static const Seg segs[] = {{200, 0}, {120, 90}, {150, 0}, {120, -90}, {200, 0},
                             {100, 60}, {100, -60}, {150, 0}, {140, -120}, {200, 0}};
  float x = 0, y = 0, h = 0;
  int cnt = 0;
  aLat[cnt] = lat0; aLon[cnt] = lon0; cnt++;
  for (unsigned s = 0; s < sizeof(segs) / sizeof(segs[0]); s++) {
    int steps = (int)(segs[s].len / 8.0f);
    float dTurn = segs[s].turnDeg * D2R / steps;
    for (int i = 0; i < steps && cnt < MAX_PTS; i++) {
      x += sinf(h) * 8.0f;
      y += cosf(h) * 8.0f;
      h += dTurn;
      aLat[cnt] = lat0 + (int32_t)(y / M_PER_UDEG);
      aLon[cnt] = lon0 + (int32_t)(x / (M_PER_UDEG * cosLat));
      cnt++;
    }
  }
  aCount = (uint16_t)cnt;
  lastIdx = 0;
}

void demoTick(uint32_t now) {
  static uint32_t last = 0;
  static float dist = 0;
  if (now - last < 100) return;
  float dt = (now - last) / 1000.0f;
  if (dt > 0.5f) dt = 0.1f;
  last = now;
  dist += DEMO_SPEED_MPS * dt;

  const float cosLat = cosf(20.0f * D2R);
  float acc = 0, segLen = 1, dN = 1, dE = 0;
  int i = 0;
  for (; i < aCount - 1; i++) {
    dN = (float)(aLat[i + 1] - aLat[i]) * M_PER_UDEG;
    dE = (float)(aLon[i + 1] - aLon[i]) * M_PER_UDEG * cosLat;
    segLen = sqrtf(dN * dN + dE * dE);
    if (acc + segLen >= dist) break;
    acc += segLen;
  }
  if (i >= aCount - 1) { dist = 0; return; }
  float f = segLen > 0 ? (dist - acc) / segLen : 0;
  Pose p;
  p.lat = aLat[i] + (int32_t)((aLat[i + 1] - aLat[i]) * f);
  p.lon = aLon[i] + (int32_t)((aLon[i + 1] - aLon[i]) * f);
  float hd = atan2f(dE, dN) / D2R;
  if (hd < 0) hd += 360;
  p.hdg10 = (uint16_t)(hd * 10);
  p.spd_cms = (uint16_t)(DEMO_SPEED_MPS * 100);
  p.t = now;
  p.valid = true;

  Nav nv;
  nv.type = (uint8_t)((now / 4000) % 9);
  nv.dist = (uint16_t)(400 - ((now / 10) % 400));
  strcpy(nv.name, "Demo Road");
  nv.t = now;
  nv.valid = true;

  portENTER_CRITICAL(&mux); gPose = p; gNav = nv; portEXIT_CRITICAL(&mux);
}

// A little street grid around the demo route, so the road drawing can be checked without a phone.
void buildDemoRoads() {
  rdOLat = 20000000; rdOLon = 78000000;
  rdCos = cosf(20.0f * D2R);
  uint16_t pts = 0, lines = 0;
  for (int g = 0; g < 42 && lines < MAX_ROAD_LINES; g++) {
    bool vertical = g < 21;
    int pos = ((g % 21) - 10) * 600;                     // decimetres: one street every 60 m
    rdStart[lines] = pts;
    rdCnt[lines] = 13;
    rdCls[lines] = (g % 5 == 0) ? 1 : 0;
    for (int k = 0; k < 13; k++) {
      int along = (k - 6) * 1000;                        // 100 m steps, +-600 m
      rdX[pts] = (int16_t)(vertical ? pos : along);
      rdY[pts] = (int16_t)(vertical ? along : pos);
      pts++;
    }
    lines++;
  }
  rdPts = pts; rdLines = lines;
  // Parks, a lake and buildings in the blocks between the streets (for checking the tile drawing without a phone).
  tfN = 0;
  for (int gx = -9; gx < 9 && tfN + 6 < MAX_TRI; gx++) {
    for (int gy = -9; gy < 9 && tfN + 6 < MAX_TRI; gy++) {
      int x0 = gx * 600 + 60, y0 = gy * 600 + 60, x1 = x0 + 480, y1 = y0 + 480;   // the block inside four streets
      int h = (gx * 73 + gy * 151 + 400) & 7;
      uint8_t cls; int ax, ay, bx, by;
      if (h == 0)      { cls = 0; ax = x0; ay = y0; bx = x1; by = y1; }                       // park fills the block
      else if (h == 1 && gx > 2) { cls = 1; ax = x0; ay = y0; bx = x1; by = y1; }             // lake
      else if (h >= 2 && h <= 5) { cls = 2; ax = x0 + 100 + (h % 3) * 60; ay = y0 + 120; bx = ax + 140; by = ay + 190; }   // building
      else continue;
      int16_t *t = tfV + (uint32_t)tfN * 6;
      t[0] = ax; t[1] = ay; t[2] = bx; t[3] = ay; t[4] = bx; t[5] = by; tfC[tfN++] = cls;
      t = tfV + (uint32_t)tfN * 6;
      t[0] = ax; t[1] = ay; t[2] = bx; t[3] = by; t[4] = ax; t[5] = by; tfC[tfN++] = cls;
    }
  }
  demoRoadsActive = true;
}

// ---------------- Setup and loop ----------------
void setup() {
  Serial.begin(115200);
  applyTheme(DEFAULT_THEME);
  if (!gfx->begin(SPI_HZ)) Serial.println("Display or frame buffer init failed (not enough RAM?)");
  gfx->fillScreen(COL_BG);
  gfx->flush();
  setupBle();
  Serial.println("RouteNav ready");
}

void loop() {
  uint32_t now = millis();

  if (settingsPending) {
    settingsPending = false;
    applyTheme(settingsTheme > 3 ? 0 : settingsTheme);
    tilesOn = settingsTiles != 0;
    tiltLevel = (settingsTilt > 100 ? 100 : settingsTilt) / 100.0f;
  }
  if (clearPending) { clearPending = false; aCount = 0; lastIdx = 0; }
  if (swapPending) {
    swapPending = false;
    uint16_t cnt = sCount;
    memcpy(aLat, sLat, cnt * sizeof(int32_t));
    memcpy(aLon, sLon, cnt * sizeof(int32_t));
    aCount = cnt;
    lastIdx = 0;
  }

  if (phoneSeen && demoRoadsActive) { demoRoadsActive = false; rdLines = 0; rdPts = 0; tfN = 0; }
  if (roadSwapPending) {
    roadSwapPending = false;
    uint16_t np = sdPts, nl = sdLines, nt = sfN;
    memcpy(rdX, sdX, np * sizeof(int16_t));
    memcpy(rdY, sdY, np * sizeof(int16_t));
    memcpy(rdStart, sdStart, nl * sizeof(uint16_t));
    memcpy(rdCnt, sdCnt, nl);
    memcpy(rdCls, sdCls, nl);
    memcpy(tfV, sfV, nt * 6 * sizeof(int16_t));
    memcpy(tfC, sfC, nt);
    tfN = nt;
    rdOLat = sdOLat; rdOLon = sdOLon;
    rdCos = cosf(rdOLat * 1e-6f * D2R);
    rdPts = np; rdLines = nl;
  }

  if (DEMO_WITHOUT_PHONE && !phoneSeen) {
    if (aCount < 2) buildDemoRoute();
    if (!demoRoadsActive) buildDemoRoads();
    demoTick(now);
  }

  static uint32_t lastFrame = 0, lastStat = 0;
  static uint16_t frames = 0;
  if (now - lastFrame >= FRAME_MS) {
    lastFrame = now;
    render(now);
    frames++;
  }
  if (now - lastStat >= 2000) {
    Serial.printf("fps %.1f  route pts %u  ble %d  free heap %u  style %d tiles %s tri %u roads %u\n",
                  frames * 1000.0f / (now - lastStat), (unsigned)aCount, (int)bleConnected,
                  (unsigned)ESP.getFreeHeap(), radarOn ? 3 : gtaOn ? 2 : 0, tilesOn ? "ON" : "off", (unsigned)tfN, (unsigned)rdLines);
    frames = 0;
    lastStat = now;
  }
}