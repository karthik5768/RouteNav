#include "protocol.h"
#include "app_state.h"

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline int32_t  rd32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }

void handlePacket(const uint8_t *d, size_t n) {
  if (n < 1) return;
  if (!phoneSeen) { phoneSeen = true; clearPending = true; }   // stop the demo on first contact
  switch (d[0]) {
    case 0x01:                                  // begin route
      sCount = 0;
      memset(sCong, 0, sizeof(sCong));          // traffic data (0x04) arrives after the points
      portENTER_CRITICAL(&stateMux); gPose.valid = false; portEXIT_CRITICAL(&stateMux);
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
    case 0x04: {                                // traffic levels: start:u16 {level:u8}*, one per segment
      if (n < 3) break;
      uint16_t start = rd16(d + 1);
      for (size_t i = 0; i + 3 < n; i++) {
        uint32_t idx = (uint32_t)start + i;
        if (idx >= MAX_PTS) break;
        sCong[idx] = d[3 + i] > 4 ? 4 : d[3 + i];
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
        portENTER_CRITICAL(&stateMux); gPose = p; portEXIT_CRITICAL(&stateMux);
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
        portENTER_CRITICAL(&stateMux); gNav = v; portEXIT_CRITICAL(&stateMux);
      }
      break;
    case 0x20:
      clearPending = true;
      break;
    case 0x40:                                  // display options: style tilt tiles [rpm flags]
      if (n >= 2) {
        settingsTheme = d[1];
        settingsTilt  = n >= 3 ? d[2] : 0;
        settingsTiles = n >= 4 ? d[3] : 0;
        settingsRpm   = n >= 5 ? d[4] : 0;      // bit0 = RPM ring on the map, bit1 = full RPM cluster
        settingsPending = true;
      }
      break;
    case 0x30:                                  // begin road set
      if (n >= 9) { sdOLat = rd32(d + 1); sdOLon = rd32(d + 5); sdLines = 0; sdPts = 0; sfN = 0; }
      break;
    case 0x31: {                                // road lines
      size_t o = 1;
      while (o + 2 <= n) {
        uint8_t cls = d[o], cnt = d[o + 1];
        o += 2;
        if (cnt < 2 || o + (size_t)cnt * 4 > n) break;
        if (sdLines >= MAX_ROAD_LINES || sdPts + cnt > MAX_ROAD_PTS) break;
        sdStart[sdLines] = sdPts;
        sdCnt[sdLines] = cnt;
        sdCls[sdLines] = cls;
        for (uint8_t i = 0; i < cnt; i++) {
          sdX[sdPts + i] = (int16_t)rd16(d + o + 4 * i);
          sdY[sdPts + i] = (int16_t)rd16(d + o + 4 * i + 2);
        }
        sdPts += cnt;
        sdLines++;
        o += (size_t)cnt * 4;
      }
      break;
    }
    case 0x34: {                                // filled triangles
      size_t o = 1;
      while (o + 2 <= n) {
        uint8_t cls = d[o], k = d[o + 1];
        o += 2;
        if (o + (size_t)k * 12 > n) break;
        for (uint8_t i = 0; i < k && sfN < MAX_TRI; i++) {
          for (int q = 0; q < 6; q++) sfV[sfN * 6 + q] = (int16_t)rd16(d + o + 12 * i + 2 * q);
          sfC[sfN++] = cls;
        }
        o += (size_t)k * 12;
      }
      break;
    }
    case 0x32:                                  // road set complete
      if (sdLines > 0 || sfN > 0) roadSwapPending = true;
      break;
  }
}
