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

int drawDistance(int x, int y, uint16_t m, int numSize, int unitSize, uint16_t col) {
  char num[8];
  const char *unit;
  if (m < 1000)       { snprintf(num, sizeof(num), "%u", (unsigned)m); unit = "m"; }
  else if (m < 10000) { snprintf(num, sizeof(num), "%u.%u", (unsigned)(m / 1000), (unsigned)((m % 1000) / 100)); unit = "km"; }
  else                { snprintf(num, sizeof(num), "%u", (unsigned)(m / 1000)); unit = "km"; }
  int nw = (int)strlen(num) * 6 * numSize;
  gfx->setTextSize(numSize);
  gfx->setTextColor(col);
  for (int dx = 0; dx <= 1; dx++) {              // drawn twice, 1 px apart: fake bold
    gfx->setCursor(x + dx, y);
    gfx->print(num);
  }
  int uh = 8 * unitSize, nh = 8 * numSize;
  int ux = x + nw + 4;
  gfx->setTextSize(unitSize);
  gfx->setTextColor(col);
  for (int dx = 0; dx <= 1; dx++) {
    gfx->setCursor(ux + dx, y + nh - uh);          // unit sits on the same baseline as the number
    gfx->print(unit);
  }
  return nw + 4 + (int)strlen(unit) * 6 * unitSize + 1;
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
  gfx->fillRoundRect(46, 12, 148, 54, 16, COL_PLATE);
  drawManeuver(70, 40, n.type, 10, COL_ICON);
  drawDistance(96, 26, n.dist, 3, 2, COL_TEXT);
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
