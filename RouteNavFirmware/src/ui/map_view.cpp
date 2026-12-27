#include "map_view.h"
#include "avatar.h"
#include "hud.h"
#include "map_layers.h"
#include "rims.h"
#include "rpm_ring.h"
#include "../config.h"
#include "../demo.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

// ---------------- Route lookup ----------------
static float segDist2(int i, int32_t lat0, int32_t lon0, float kE, float kN) {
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
static int findSegment(int32_t lat0, int32_t lon0, float kE, float kN) {
  if (aCount < 2) return 0;
  if (routeHint > aCount - 2) routeHint = aCount - 2;
  int lo = imax(0, routeHint - 30), hi = imin(aCount - 2, routeHint + 60);
  float best = 1e12f;
  int bi = routeHint;
  for (int pass = 0; pass < 2; pass++) {
    for (int i = lo; i <= hi; i++) {
      float d2 = segDist2(i, lat0, lon0, kE, kN);
      if (d2 < best) { best = d2; bi = i; }
    }
    if (best < 3600.0f || pass == 1) break;   // within 60 m: done, else search everything
    lo = 0; hi = aCount - 2;
  }
  routeHint = bi;
  return bi;
}

// ---------------- Render ----------------
static float dispHdg = 0, dispZoom = ZOOM_SLOW, dispTilt = 0;
static bool hdgInit = false;
static float sx[440], sy[440], sw[440];   // screen position and size scale of each route point
static inline float wScale(float w) { return w < 2.0f ? 2.0f : w; }   // never thinner than 2 px

void renderMapFrame(uint32_t now, const Pose &p, const Nav &n, float rpm) {
  const bool ring = gSet.rpmRing && RPM_ENABLED;

  gfx->fillScreen(COL_BG);
  drawBackground();

  if (aCount < 2 || !p.valid) {
    if (ring) drawRpmRing(rpm);
    drawWaiting(rpm);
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
  float tiltTarget = TILT_K_MAX * gSet.tilt;                    // glide to the chosen tilt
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
    uint16_t rc = trafficColor(aCong[i0 + k]);       // normal route colour, or orange / red / dark red in traffic
    thickLine(x0, y0, x1, y1, wr, rc);
    gfx->fillCircle((int)x1, (int)y1, (int)(wr / 2), rc);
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

  // Edge of the map: RPM ring first, so the GTA / radar rim (and the N badge) sit on top of it.
  if (ring) drawRpmRing(rpm);
  if (gtaOn) drawGtaRing();
  else if (radarOn) drawRadarRing(dispHdg);
  drawAvatar(dispTilt / TILT_K_MAX);

  // Next maneuver + distance
  if (navIsFresh(n, now)) {
    drawNextTurn(n);
    drawStreetName(n);
  }
  if (ring) drawRpmReadout(rpm);
  drawStatusLine(now, p, v);
}
