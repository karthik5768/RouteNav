#include "demo.h"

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
  routeHint = 0;
  for (int i = 0; i < cnt; i++) {                         // fake traffic so the colours can be checked without a phone
    uint8_t lv = 1;
    if (i >= 30 && i < 48) lv = 2;
    else if (i >= 60 && i < 85) lv = 3;
    else if (i >= 95 && i < 105) lv = 4;
    aCong[i] = lv;
  }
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

  portENTER_CRITICAL(&stateMux); gPose = p; gNav = nv; portEXIT_CRITICAL(&stateMux);
}

// A little street grid around the demo route, with parks, a lake and buildings between the streets.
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

void demoUpdate(uint32_t now) {
  if (!isDemoMode()) return;
  if (aCount < 2) buildDemoRoute();
  if (!demoRoadsActive) buildDemoRoads();
  demoTick(now);
}

float demoRpm(uint32_t now) {
  float ph = (float)(now % 16000) / 16000.0f * 6.2831853f;
  float r = 5200.0f + 4200.0f * sinf(ph - 1.5708f);      // starts near 1000, peaks past the redline
  if (r > RPM_MAX) r = RPM_MAX;
  return r;
}
