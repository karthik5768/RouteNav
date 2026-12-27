#include "rpm_cluster.h"
#include "hud.h"
#include "icons.h"
#include "rpm_ring.h"
#include "../config.h"
#include "../demo.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

static const float A_MIN = -135.0f, A_SPAN = 270.0f;     // dial sweep, degrees clockwise from straight up
static const int   TICK_STEP = 500;                      // a tick every 500 rpm, a numeral every 1000
static const int   NTICKS = RPM_MAX / TICK_STEP + 1;

static inline float angleFor(float rpm) {
  if (rpm < 0) rpm = 0;
  if (rpm > RPM_MAX * 1.03f) rpm = RPM_MAX * 1.03f;      // the needle may nudge past the end
  return (A_MIN + A_SPAN * rpm / RPM_MAX) * D2R;
}

// Static dial furniture: rim, coloured band, ticks and numerals.
static void drawDial() {
  gfx->fillScreen(COL_FACE);
  for (int r = 117; r <= 119; r++) gfx->drawCircle(120, 120, r, COL_RING);
  gfx->drawCircle(120, 120, 116, COL_DIAL_DIM);

  // Band: faint up to the warning point, then amber, then red.
  const int bIn = 109, bOut = 114;
  float aW = A_MIN + A_SPAN * RPM_WARN / RPM_MAX, aR = A_MIN + A_SPAN * RPM_REDLINE / RPM_MAX;
  fillArc(120, 120, bIn, bOut, A_MIN, aW, COL_RPM_TRACK);
  fillArc(120, 120, bIn, bOut, aW, aR, COL_RPM_MID);
  fillArc(120, 120, bIn, bOut, aR, A_MIN + A_SPAN, COL_RPM_HI);

  for (int i = 0; i < NTICKS; i++) {
    int rpm = i * TICK_STEP;
    bool major = (rpm % 1000) == 0;
    float a = angleFor((float)rpm);
    float s = sinf(a), c = cosf(a);
    uint16_t col = rpm >= RPM_REDLINE ? COL_RPM_HI : (rpm >= RPM_WARN ? COL_RPM_MID : (major ? COL_TEXT : COL_DIAL_DIM));
    float r0 = major ? 96.0f : 101.0f, r1 = 107.0f;
    if (major) thickLine(120 + r0 * s, 120 - r0 * c, 120 + r1 * s, 120 - r1 * c, 3.0f, col);
    else       gfx->drawLine((int)(120 + r0 * s), (int)(120 - r0 * c), (int)(120 + r1 * s), (int)(120 - r1 * c), col);
    if (major) {
      char b[4];
      snprintf(b, sizeof(b), "%d", rpm / 1000);
      float rn = 76.0f;
      int w = (int)strlen(b) * 12;
      gfx->setTextSize(2);
      gfx->setTextColor(rpm >= RPM_REDLINE ? COL_RPM_HI : COL_TEXT);
      gfx->setCursor((int)(120 + rn * s) - w / 2, (int)(120 - rn * c) - 7);
      gfx->print(b);
    }
  }
  textCentered("x1000", 120, 62, 1, COL_DIAL_DIM);
}

// Next turn: a rounded panel in the open bottom wedge of the dial.
static void drawTurnPanel(uint32_t now, const Nav &nav) {
  const int x = 66, y = 184, w = 108, h = 28;
  gfx->fillRoundRect(x, y, w, h, 10, COL_PLATE);
  gfx->drawRoundRect(x, y, w, h, 10, COL_RING);
  if (navIsFresh(nav, now)) {
    char b[16];
    formatDistance(b, sizeof(b), nav.dist, true);
    drawManeuver(x + 20, y + 15, nav.type, 7, COL_ICON);
    gfx->setTextSize(2);
    gfx->setTextColor(COL_TEXT);
    gfx->setCursor(x + 42, y + 6);
    gfx->print(b);
    if (nav.name[0]) textCentered(nav.name, 120, y + h + 4, 1, COL_DIAL_DIM);
  } else {
    textCentered("NO ROUTE", 120, y + 6, 1, COL_DIM);
    textCentered(bleConnected ? "set a destination" : "waiting for phone", 120, y + 16, 1,
                 bleConnected ? COL_OK : COL_DIM);
  }
}

static void drawNeedle(float rpm) {
  float a = angleFor(rpm);
  float s = sinf(a), c = cosf(a);
  float px = c, py = s;                        // perpendicular to the needle (screen coords)
  const float tip = 97.0f, tail = 18.0f, hw = 4.5f;
  int tx = (int)lroundf(120 + tip * s), ty = (int)lroundf(120 - tip * c);
  int lx = (int)lroundf(120 + hw * px), ly = (int)lroundf(120 + hw * py);
  int rx = (int)lroundf(120 - hw * px), ry = (int)lroundf(120 - hw * py);
  int bx = (int)lroundf(120 - tail * s), by = (int)lroundf(120 + tail * c);
  gfx->fillTriangle(tx, ty, lx, ly, rx, ry, COL_NEEDLE);
  gfx->fillTriangle(lx, ly, rx, ry, bx, by, COL_NEEDLE);
  gfx->fillCircle(120, 120, 9, COL_NEEDLE);
  gfx->fillCircle(120, 120, 4, COL_FACE);
}

void drawRpmCluster(uint32_t now, const Nav &nav, float rpm) {
  drawDial();
  char b[12];
  int v = (int)(rpm / 10.0f + 0.5f) * 10;
  snprintf(b, sizeof(b), "%d", v);
  textCentered(b, 120, 146, 3, rpm >= RPM_REDLINE ? COL_RPM_HI : COL_TEXT);
  textCentered("RPM", 120, 172, 1, COL_DIAL_DIM);
  drawTurnPanel(now, nav);
  drawNeedle(rpm);                              // last, so it passes over the numbers
}
