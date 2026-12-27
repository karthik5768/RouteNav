#include "draw_util.h"
#include "display.h"
#include "../config.h"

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

void fillRingBand(int rIn, int rOut, uint16_t col) {
  const int N = 72;                                    // 5 degree pieces
  static float sn[N + 1], cs[N + 1];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i <= N; i++) { sn[i] = sinf(i * (2 * 3.14159265f / N)); cs[i] = cosf(i * (2 * 3.14159265f / N)); }
    ready = true;
  }
  float ro = rOut + 0.5f, ri = rIn - 0.5f;
  for (int i = 0; i < N; i++) {
    int ox0 = 120 + (int)lroundf(ro * sn[i]),     oy0 = 120 - (int)lroundf(ro * cs[i]);
    int ix0 = 120 + (int)lroundf(ri * sn[i]),     iy0 = 120 - (int)lroundf(ri * cs[i]);
    int ox1 = 120 + (int)lroundf(ro * sn[i + 1]), oy1 = 120 - (int)lroundf(ro * cs[i + 1]);
    int ix1 = 120 + (int)lroundf(ri * sn[i + 1]), iy1 = 120 - (int)lroundf(ri * cs[i + 1]);
    gfx->fillTriangle(ox0, oy0, ix0, iy0, ox1, oy1, col);
    gfx->fillTriangle(ix0, iy0, ix1, iy1, ox1, oy1, col);
  }
  for (int r = rIn; r <= rOut; r++) gfx->drawCircle(120, 120, r, col);   // closes any one-pixel seams
}

void fillArc(int cx, int cy, int rIn, int rOut, float a0, float a1, uint16_t col) {
  if (a1 <= a0) return;
  int steps = (int)((a1 - a0) / 4.0f) + 1;            // a segment every ~4 degrees
  float da = (a1 - a0) / steps;
  float a = a0 * D2R;
  float s0 = sinf(a), c0 = cosf(a);
  for (int i = 0; i < steps; i++) {
    float b = (a0 + (i + 1) * da) * D2R;
    float s1 = sinf(b), c1 = cosf(b);
    int ox0 = cx + (int)lroundf(rOut * s0), oy0 = cy - (int)lroundf(rOut * c0);
    int ix0 = cx + (int)lroundf(rIn * s0),  iy0 = cy - (int)lroundf(rIn * c0);
    int ox1 = cx + (int)lroundf(rOut * s1), oy1 = cy - (int)lroundf(rOut * c1);
    int ix1 = cx + (int)lroundf(rIn * s1),  iy1 = cy - (int)lroundf(rIn * c1);
    gfx->fillTriangle(ox0, oy0, ix0, iy0, ox1, oy1, col);
    gfx->fillTriangle(ix0, iy0, ix1, iy1, ox1, oy1, col);
    s0 = s1; c0 = c1;
  }
}
