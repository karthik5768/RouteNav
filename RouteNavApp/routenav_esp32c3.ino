/*
  RouteNav - scrolling route line for an ESP32-C3 with a 240x240 round GC9A01 display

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
  Maneuver types: 0 straight, 1 left, 2 right, 3 slight left, 4 slight right,
                  5 sharp left, 6 sharp right, 7 u-turn, 8 arrive
*/

#include <Arduino_GFX_Library.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <math.h>
#include <string.h>

// ---------------- Settings ----------------
// Display wiring (change to match yours). The module has VCC, GND, SCL, SDA, DC, CS, RST.
#define PIN_SCK   4      // module pin SCL
#define PIN_MOSI  6      // module pin SDA
#define PIN_DC    1
#define PIN_CS    7
#define PIN_RST   0
#define SCREEN_ROTATION 0        // 0..3, change if the picture is upside down
#define SPI_HZ    80000000       // lower to 40000000 if the picture glitches

#define DEMO_WITHOUT_PHONE 1     // 1 = run a fake route until a phone connects
#define DEMO_SPEED_MPS 11.0f
#define FRAME_MS  40             // 40 ms = 25 fps target
#define ROUTE_GLOW 1             // 1 = soft glow under the route line
#define ROUTE_W   6              // route line width in pixels
#ifndef ICON_TEST
#define ICON_TEST 0              // 1 = show all nine turn icons on screen (to check them)
#endif

#define SVC_UUID "7a0c0001-3d1e-4c36-9a6a-5c1d2b9e0001"
#define RX_UUID  "7a0c0002-3d1e-4c36-9a6a-5c1d2b9e0001"

static const int   CX = 120, CY = 165;       // where "you" are drawn (lower middle)
static const float ZOOM_SLOW = 0.95f;        // pixels per metre when slow
static const float ZOOM_FAST = 0.45f;        // pixels per metre when fast

// ---------------- Colours ----------------
#define C565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
static const uint16_t COL_BG     = C565(6, 8, 16);
static const uint16_t COL_RING   = C565(30, 36, 56);
static const uint16_t COL_GLOW   = C565(0, 70, 90);
static const uint16_t COL_ROUTE  = C565(0, 230, 255);
static const uint16_t COL_PASSED = C565(60, 70, 90);
static const uint16_t COL_WHITE  = C565(255, 255, 255);
static const uint16_t COL_PINK   = C565(255, 60, 120);
static const uint16_t COL_PLATE  = C565(14, 18, 32);
static const uint16_t COL_TEXT   = C565(235, 240, 250);
static const uint16_t COL_DIM    = C565(130, 140, 160);
static const uint16_t COL_OK     = C565(60, 220, 120);
static const uint16_t COL_BAD    = C565(255, 90, 90);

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

// ---------------- Render ----------------
static float dispHdg = 0, dispZoom = ZOOM_SLOW;
static bool hdgInit = false;
static float sx[320], sy[320];

void render(uint32_t now) {
#if ICON_TEST
  gfx->fillScreen(COL_BG);
  for (int i = 0; i < 9; i++) {
    int x = 60 + 60 * (i % 3), y = 64 + 56 * (i / 3);
    gfx->fillRoundRect(x - 26, y - 24, 52, 48, 8, COL_PLATE);
    drawManeuver(x, y + 2, (uint8_t)i, 10, COL_WHITE);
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
  int idx = findSegment(lat0, lon0, kE, kN);
  int i0 = imax(0, idx - 15);
  int i1 = imin(aCount - 1, idx + 250);
  int m = i1 - i0 + 1;

  for (int k = 0; k < m; k++) {
    int gi = i0 + k;
    float dE = (float)(aLon[gi] - lon0) * kE;
    float dN = (float)(aLat[gi] - lat0) * kN;
    float right = dE * c - dN * s;
    float fwd   = dE * s + dN * c;
    sx[k] = CX + right * dispZoom;
    sy[k] = CY - fwd * dispZoom;
  }

#if ROUTE_GLOW
  for (int k = 0; k < m - 1; k++) {            // glow under the part ahead of us
    if (i0 + k < idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    thickLine(x0, y0, x1, y1, ROUTE_W + 6, COL_GLOW);
    gfx->fillCircle((int)x1, (int)y1, (ROUTE_W + 6) / 2, COL_GLOW);
  }
#endif
  for (int k = 0; k < m - 1; k++) {            // part already driven, dim
    if (i0 + k >= idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    thickLine(x0, y0, x1, y1, 3, COL_PASSED);
  }
  for (int k = 0; k < m - 1; k++) {            // the route ahead
    if (i0 + k < idx) continue;
    float x0 = sx[k], y0 = sy[k], x1 = sx[k + 1], y1 = sy[k + 1];
    if (!clipLine(x0, y0, x1, y1)) continue;
    thickLine(x0, y0, x1, y1, ROUTE_W, COL_ROUTE);
    gfx->fillCircle((int)x1, (int)y1, ROUTE_W / 2, COL_ROUTE);
  }
  if (i1 == aCount - 1) {                      // destination marker
    gfx->fillCircle((int)sx[m - 1], (int)sy[m - 1], 8, COL_PINK);
    gfx->fillCircle((int)sx[m - 1], (int)sy[m - 1], 4, COL_BG);
  }

  // You (always pointing up because the map rotates)
  gfx->fillTriangle(CX, CY - 15, CX - 11, CY + 10, CX + 11, CY + 10, COL_PINK);
  gfx->fillTriangle(CX, CY - 8, CX - 6, CY + 6, CX + 6, CY + 6, COL_WHITE);

  // Next maneuver + distance
  bool demo = DEMO_WITHOUT_PHONE && !phoneSeen;
  if (n.valid && (demo || now - n.t < 6000)) {
    char buf[16];
    if (n.dist < 1000) snprintf(buf, sizeof(buf), "%u m", (unsigned)n.dist);
    else               snprintf(buf, sizeof(buf), "%.1f km", n.dist / 1000.0f);
    gfx->fillRoundRect(54, 14, 132, 50, 14, COL_PLATE);
    drawManeuver(78, 41, n.type, 10, COL_WHITE);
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

// ---------------- Setup and loop ----------------
void setup() {
  Serial.begin(115200);
  if (!gfx->begin(SPI_HZ)) Serial.println("Display or frame buffer init failed (not enough RAM?)");
  gfx->fillScreen(COL_BG);
  gfx->flush();
  setupBle();
  Serial.println("RouteNav ready");
}

void loop() {
  uint32_t now = millis();

  if (clearPending) { clearPending = false; aCount = 0; lastIdx = 0; }
  if (swapPending) {
    swapPending = false;
    uint16_t cnt = sCount;
    memcpy(aLat, sLat, cnt * sizeof(int32_t));
    memcpy(aLon, sLon, cnt * sizeof(int32_t));
    aCount = cnt;
    lastIdx = 0;
  }

  if (DEMO_WITHOUT_PHONE && !phoneSeen) {
    if (aCount < 2) buildDemoRoute();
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
    Serial.printf("fps %.1f  route pts %u  ble %d  free heap %u\n",
                  frames * 1000.0f / (now - lastStat), (unsigned)aCount, (int)bleConnected,
                  (unsigned)ESP.getFreeHeap());
    frames = 0;
    lastStat = now;
  }
}
