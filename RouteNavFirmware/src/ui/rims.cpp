#include "rims.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"
#include "../config.h"

// A solid ring between radii rIn and rOut (centre 120,120), drawn as horizontal spans, one per screen row.
// Every pixel whose centre lies inside the band is filled and nothing else, so there are no gaps
// (circles and thin triangles both leave holes). The span edges are cached, so a frame costs no sqrt.
static void fillRingSolid(int rIn, int rOut, uint16_t col) {
  static int cachedIn = -1, cachedOut = -1;
  static int16_t outerR[240], innerR[240];     // right-hand span edges per row; the left side mirrors them
  if (cachedIn != rIn || cachedOut != rOut) {
    for (int y = 0; y < 240; y++) {
      float dy = y + 0.5f - 120.0f;
      float o2 = (float)rOut * rOut - dy * dy, i2 = (float)rIn * rIn - dy * dy;
      outerR[y] = o2 > 0 ? (int16_t)floorf(119.5f + sqrtf(o2)) : (int16_t)-1;      // last filled x on the right
      innerR[y] = i2 > 0 ? (int16_t)ceilf(119.5f + sqrtf(i2)) : (int16_t)-1;       // first filled x on the right (-1: no hole)
    }
    cachedIn = rIn; cachedOut = rOut;
  }
  for (int y = 0; y < 240; y++) {
    int xo = outerR[y];
    if (xo < 0) continue;
    if (xo > 239) xo = 239;
    if (innerR[y] < 0) {                       // top or bottom rows: one full span
      gfx->fillRect(239 - xo, y, 2 * xo - 238, 1, col);
      continue;
    }
    int xi = innerR[y];
    if (xi > xo) continue;
    int w = xo - xi + 1;
    gfx->fillRect(xi, y, w, 1, col);                    // right part
    gfx->fillRect(240 - xi - w, y, w, 1, col);          // left part (mirror)
  }
}

void drawBackground() { gfx->drawCircle(120, 120, 119, COL_RING); }

void drawGtaRing() {
  fillRingSolid(115, 120, COL_OUTLINE);
  gfx->drawCircle(120, 120, 114, COL_DIM);
}

void drawRadarRing(float hdgDeg) {
  fillRingSolid(112, 120, COL_OUTLINE);
  float a = -hdgDeg * D2R;
  int nx = 120 + (int)(114.0f * sinf(a)), ny = 120 - (int)(114.0f * cosf(a));
  gfx->fillCircle(nx, ny, 12, COL_OUTLINE);
  textCentered("N", nx, ny - 7, 2, COL_WHITE);
}