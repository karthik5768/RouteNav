#include "rims.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"
#include "../config.h"

void drawBackground() { gfx->drawCircle(120, 120, 119, COL_RING); }

void drawGtaRing() {
  for (int r = 115; r <= 119; r++) gfx->drawCircle(120, 120, r, COL_OUTLINE);
  gfx->drawCircle(120, 120, 114, COL_DIM);
}

void drawRadarRing(float hdgDeg) {
  for (int r = 112; r <= 119; r++) gfx->drawCircle(120, 120, r, COL_OUTLINE);
  float a = -hdgDeg * D2R;
  int nx = 120 + (int)(114.0f * sinf(a)), ny = 120 - (int)(114.0f * cosf(a));
  gfx->fillCircle(nx, ny, 12, COL_OUTLINE);
  textCentered("N", nx, ny - 7, 2, COL_WHITE);
}
