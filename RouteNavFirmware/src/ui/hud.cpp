#include "hud.h"
#include "icons.h"
#include "rpm_ring.h"
#include "../config.h"
#include "../demo.h"
#include "../gfx/display.h"
#include "../gfx/draw_util.h"
#include "../gfx/theme.h"

bool navIsFresh(const Nav &n, uint32_t now) {
  return n.valid && (isDemoMode() || now - n.t < 6000);
}

void formatDistance(char *buf, size_t n, uint16_t m, bool compact) {
  if (m < 1000)            snprintf(buf, n, compact ? "%u m" : "%u m", (unsigned)m);
  else if (!compact)       snprintf(buf, n, "%.1f km", m / 1000.0f);
  else if (m < 10000)      snprintf(buf, n, "%u.%ukm", (unsigned)(m / 1000), (unsigned)((m % 1000) / 100));
  else                     snprintf(buf, n, "%ukm", (unsigned)(m / 1000));
}

int statusLineY() { return (gSet.rpmRing && RPM_ENABLED) ? 228 : 220; }

void drawWaiting(float rpm) {
  if (gSet.rpmRing && RPM_ENABLED) {
    drawRpmBig(rpm, 80);
    textCentered(bleConnected ? "phone connected" : "waiting for phone", 120, 140, 1,
                 bleConnected ? COL_OK : COL_DIM);
    textCentered(bleConnected ? "set a destination" : "open the RouteNav app", 120, 152, 1, COL_DIM);
    return;
  }
  textCentered("RouteNav", 120, 92, 3, COL_TEXT);
  textCentered(bleConnected ? "phone connected" : "waiting for phone", 120, 128, 1,
               bleConnected ? COL_OK : COL_DIM);
  textCentered(bleConnected ? "set a destination" : "open the RouteNav app", 120, 142, 1, COL_DIM);
}

void drawNextTurn(const Nav &n) {
  char buf[16];
  formatDistance(buf, sizeof(buf), n.dist, false);
  gfx->fillRoundRect(54, 14, 132, 50, 14, COL_PLATE);
  drawManeuver(78, 41, n.type, 10, COL_ICON);
  gfx->setTextSize(2);
  gfx->setTextColor(COL_TEXT);
  gfx->setCursor(104, 31);
  gfx->print(buf);
}

void drawStreetName(const Nav &n) {
  if (!n.name[0]) return;
  int y = (gSet.rpmRing && RPM_ENABLED) ? 188 : 196;     // a little higher when the RPM readout is underneath
  gfx->fillRoundRect(45, y, 150, 16, 8, COL_PLATE);
  textCentered(n.name, 120, y + 4, 1, COL_TEXT);
}

void drawStatusLine(uint32_t now, const Pose &p, float v) {
  int y = statusLineY();
  if (isDemoMode())               textCentered("DEMO", 120, y, 1, COL_DIM);
  else if (now - p.t > 5000)      textCentered("NO GPS", 120, y, 1, COL_BAD);
  else if (chevronOn) {
    char sb[16];
    snprintf(sb, sizeof(sb), "%d KM/H", (int)(v * 3.6f + 0.5f));
    textCentered(sb, 120, y, 1, COL_TEXT);
  }
  else                            textCentered("PHONE", 120, y, 1, COL_OK);
}
