#include "map_layers.h"
#include "../app_state.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

// One road segment, already in screen pixels. Thicker roads are drawn as two parallel lines.
void drawRoadSeg(int x0, int y0, int x1, int y1, uint8_t cls, int wpx) {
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

// Parks, then water, then buildings (the phone sends them in that order).
void drawFills(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt) {
  if (!gSet.tiles || tfN == 0) return;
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
