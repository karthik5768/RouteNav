#include "rpm_ring.h"
#include "../config.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

static const int   SEGS = 54;            // 54 segments x 5 degrees = 270 degrees
static const float A_START = -135.0f;    // degrees clockwise from straight up
static const float SEG_DEG = 5.0f;
static const float GAP_DEG = 0.7f;       // dark gap between segments (each side)

struct SegPts { int16_t ox0, oy0, ix0, iy0, ox1, oy1, ix1, iy1; };
static SegPts segs[SEGS];
static int segOuter = -1;                // outer radius the table was built for

// Build the corner points once per radius, so drawing a frame needs no sin / cos.
static void buildSegs(int rOut, int rIn) {
  for (int i = 0; i < SEGS; i++) {
    float a0 = (A_START + i * SEG_DEG + GAP_DEG) * D2R;
    float a1 = (A_START + (i + 1) * SEG_DEG - GAP_DEG) * D2R;
    float s0 = sinf(a0), c0 = cosf(a0), s1 = sinf(a1), c1 = cosf(a1);
    segs[i].ox0 = 120 + (int)lroundf(rOut * s0); segs[i].oy0 = 120 - (int)lroundf(rOut * c0);
    segs[i].ix0 = 120 + (int)lroundf(rIn * s0);  segs[i].iy0 = 120 - (int)lroundf(rIn * c0);
    segs[i].ox1 = 120 + (int)lroundf(rOut * s1); segs[i].oy1 = 120 - (int)lroundf(rOut * c1);
    segs[i].ix1 = 120 + (int)lroundf(rIn * s1);  segs[i].iy1 = 120 - (int)lroundf(rIn * c1);
  }
  segOuter = rOut;
}

uint16_t rpmZoneColor(float rpm) {
  if (rpm >= RPM_REDLINE) return COL_RPM_HI;
  if (rpm >= RPM_WARN) return COL_RPM_MID;
  return COL_RPM_LO;
}

void drawRpmRing(float rpm) {
  // The GTA and radar rims sit on the outer edge, so the ring moves inwards for them.
  int rOut = (gtaOn || radarOn) ? 111 : 118;
  const int thick = 7;
  if (segOuter != rOut) buildSegs(rOut, rOut - thick);
  float frac = rpm / (float)RPM_MAX;
  if (frac < 0) frac = 0;
  float lit = frac * SEGS;                       // any RPM above 0 lights the first segment
  for (int i = 0; i < SEGS; i++) {
    float mid = (i + 0.5f) / SEGS * RPM_MAX;
    uint16_t zone = rpmZoneColor(mid);
    uint16_t col;
    if (lit > i) col = zone;
    else         col = mid >= RPM_REDLINE ? mix565(COL_RPM_TRACK, COL_RPM_HI, 70) : COL_RPM_TRACK;
    const SegPts &g = segs[i];
    gfx->fillTriangle(g.ox0, g.oy0, g.ix0, g.iy0, g.ox1, g.oy1, col);
    gfx->fillTriangle(g.ix0, g.iy0, g.ix1, g.iy1, g.ox1, g.oy1, col);
  }
}

static void rpmText(char *buf, size_t n, float rpm) {
  int v = (int)(rpm / 10.0f + 0.5f) * 10;       // round to 10, a steady number is easier to read
  snprintf(buf, n, "%d", v);
}

void drawRpmReadout(float rpm) {
  char b[12];
  rpmText(b, sizeof(b), rpm);
  uint16_t col = rpm >= RPM_REDLINE ? COL_RPM_HI : COL_TEXT;
  textCentered(b, 114, 210, 2, col);
  gfx->setTextSize(1);
  gfx->setTextColor(COL_DIM);
  gfx->setCursor(114 + (int)strlen(b) * 6 + 3, 218);
  gfx->print("rpm");
}

void drawRpmBig(float rpm, int y) {
  char b[12];
  rpmText(b, sizeof(b), rpm);
  textCentered(b, 120, y, 5, rpm >= RPM_REDLINE ? COL_RPM_HI : COL_TEXT);
  textCentered("RPM", 120, y + 46, 1, COL_DIM);
}
