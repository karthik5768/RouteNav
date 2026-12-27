#include "icons.h"
#include "../config.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

void drawManeuver(int cx, int cy, uint8_t type, float s, uint16_t col) {
  const float w = s * 0.4f;                    // line width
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

void drawIconTest() {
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
}
