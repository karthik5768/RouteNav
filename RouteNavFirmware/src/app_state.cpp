#include "app_state.h"
#include "gfx/theme.h"

DisplaySettings gSet = {DEFAULT_THEME, DEFAULT_TILT / 100.0f, DEFAULT_TILES != 0,
                        DEFAULT_RPM_RING != 0, DEFAULT_RPM_FULL != 0};

portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
Pose gPose = {};
Nav  gNav  = {};

int32_t aLat[MAX_PTS], aLon[MAX_PTS], sLat[MAX_PTS], sLon[MAX_PTS];
uint16_t aCount = 0, sCount = 0;
uint8_t  aCong[MAX_PTS], sCong[MAX_PTS];
int routeHint = 0;

int16_t  rdX[MAX_ROAD_PTS], rdY[MAX_ROAD_PTS];
uint16_t rdStart[MAX_ROAD_LINES];
uint8_t  rdCnt[MAX_ROAD_LINES], rdCls[MAX_ROAD_LINES];
uint16_t rdLines = 0, rdPts = 0;
int32_t  rdOLat = 0, rdOLon = 0;
float    rdCos = 1.0f;
int16_t  sdX[MAX_ROAD_PTS], sdY[MAX_ROAD_PTS];
uint16_t sdStart[MAX_ROAD_LINES];
uint8_t  sdCnt[MAX_ROAD_LINES], sdCls[MAX_ROAD_LINES];
uint16_t sdLines = 0, sdPts = 0;
int32_t  sdOLat = 0, sdOLon = 0;

int16_t  tfV[MAX_TRI * 6], sfV[MAX_TRI * 6];
uint8_t  tfC[MAX_TRI], sfC[MAX_TRI];
uint16_t tfN = 0, sfN = 0;
bool demoRoadsActive = false;

volatile bool swapPending = false, clearPending = false, roadSwapPending = false, settingsPending = false;
volatile bool phoneSeen = false, bleConnected = false;
volatile uint8_t settingsTheme = 0, settingsTilt = 0, settingsTiles = 0, settingsRpm = 0;

void getSnapshot(Pose &p, Nav &n) {
  portENTER_CRITICAL(&stateMux);
  p = gPose;
  n = gNav;
  portEXIT_CRITICAL(&stateMux);
}

void applyPendingUpdates() {
  if (settingsPending) {
    settingsPending = false;
    gSet.theme   = settingsTheme > 3 ? 0 : settingsTheme;
    gSet.tilt    = (settingsTilt > 100 ? 100 : settingsTilt) / 100.0f;
    gSet.tiles   = settingsTiles != 0;
    gSet.rpmRing = (settingsRpm & 1) != 0;
    gSet.rpmFull = (settingsRpm & 2) != 0;
    applyTheme(gSet.theme);
  }
  if (clearPending) { clearPending = false; aCount = 0; routeHint = 0; memset(aCong, 0, sizeof(aCong)); }
  if (swapPending) {
    swapPending = false;
    uint16_t cnt = sCount;
    memcpy(aLat, sLat, cnt * sizeof(int32_t));
    memcpy(aLon, sLon, cnt * sizeof(int32_t));
    memcpy(aCong, sCong, cnt);
    aCount = cnt;
    routeHint = 0;
  }

  // The first packet from a phone ends the demo: drop the demo roads BEFORE any real set is swapped in.
  if (phoneSeen && demoRoadsActive) { demoRoadsActive = false; rdLines = 0; rdPts = 0; tfN = 0; }
  if (roadSwapPending) {
    roadSwapPending = false;
    uint16_t np = sdPts, nl = sdLines, nt = sfN;
    memcpy(rdX, sdX, np * sizeof(int16_t));
    memcpy(rdY, sdY, np * sizeof(int16_t));
    memcpy(rdStart, sdStart, nl * sizeof(uint16_t));
    memcpy(rdCnt, sdCnt, nl);
    memcpy(rdCls, sdCls, nl);
    memcpy(tfV, sfV, nt * 6 * sizeof(int16_t));
    memcpy(tfC, sfC, nt);
    tfN = nt;
    rdOLat = sdOLat; rdOLon = sdOLon;
    rdCos = cosf(rdOLat * 1e-6f * D2R);
    rdPts = np; rdLines = nl;
  }
}
