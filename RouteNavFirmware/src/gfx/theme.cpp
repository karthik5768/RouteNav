#include "theme.h"

uint16_t COL_BG     = C565(6, 8, 16);
uint16_t COL_RING   = C565(30, 36, 56);
uint16_t COL_GLOW   = C565(0, 70, 90);
uint16_t COL_ROUTE  = C565(0, 230, 255);
uint16_t COL_PASSED = C565(60, 70, 90);
uint16_t COL_ROAD0  = C565(34, 42, 64);
uint16_t COL_ROAD1  = C565(62, 74, 102);
uint16_t COL_ROAD2  = C565(92, 106, 142);
uint16_t COL_PARK   = C565(16, 52, 34);
uint16_t COL_WATER  = C565(10, 36, 80);
uint16_t COL_BLDG   = C565(36, 46, 74);
uint16_t COL_PINK   = C565(255, 60, 120);
uint16_t COL_PLATE  = C565(14, 18, 32);
uint16_t COL_TEXT   = C565(235, 240, 250);
uint16_t COL_DIM    = C565(130, 140, 160);
uint16_t COL_OK     = C565(60, 220, 120);
uint16_t COL_BAD    = C565(255, 90, 90);
uint16_t COL_ICON   = C565(255, 255, 255);
uint16_t COL_AVATAR  = C565(255, 60, 120);
uint16_t COL_OUTLINE = C565(110, 20, 60);
uint16_t COL_RPM_LO   = C565(60, 220, 120);
uint16_t COL_RPM_MID  = C565(255, 200, 40);
uint16_t COL_RPM_HI   = C565(255, 70, 60);
uint16_t COL_RPM_TRACK = C565(26, 32, 50);
uint16_t COL_FACE     = C565(6, 8, 16);
uint16_t COL_DIAL_DIM = C565(130, 140, 160);
uint16_t COL_NEEDLE   = C565(255, 90, 60);
uint16_t COL_TRAF_MOD    = C565(255, 160, 20);
uint16_t COL_TRAF_HEAVY  = C565(240, 50, 50);
uint16_t COL_TRAF_SEVERE = C565(170, 0, 40);
bool gtaOn = false, radarOn = false, chevronOn = false;

uint16_t trafficColor(uint8_t level) {
  if (level >= 4) return COL_TRAF_SEVERE;
  if (level == 3) return COL_TRAF_HEAVY;
  if (level == 2) return COL_TRAF_MOD;
  return COL_ROUTE;
}

void applyTheme(int mode) {
  gtaOn = (mode == 2);
  radarOn = (mode == 3);
  chevronOn = gtaOn || radarOn;
  if (mode == 3) {                                   // radar: grey ground, dark roads, green parks, white buildings
    COL_BG = C565(176, 176, 182);  COL_RING = C565(0, 0, 0);       COL_GLOW = C565(20, 20, 20);
    COL_ROUTE = C565(255, 205, 30); COL_PASSED = C565(140, 130, 90);
    COL_PINK = C565(222, 186, 110); COL_PLATE = C565(20, 20, 24);  COL_TEXT = C565(245, 245, 245);
    COL_DIM = C565(60, 60, 66);    COL_OK = C565(40, 120, 50);     COL_BAD = C565(190, 30, 30);
    COL_ROAD0 = C565(52, 54, 58);  COL_ROAD1 = C565(44, 46, 50);   COL_ROAD2 = C565(120, 34, 44);
    COL_ICON = C565(245, 245, 245); COL_AVATAR = C565(250, 250, 250); COL_OUTLINE = C565(0, 0, 0);
    COL_PARK = C565(98, 134, 74);  COL_WATER = C565(76, 116, 176); COL_BLDG = C565(248, 248, 248);
    COL_RPM_LO = C565(70, 180, 70); COL_RPM_MID = C565(255, 205, 30); COL_RPM_HI = C565(220, 40, 40);
    COL_RPM_TRACK = C565(40, 40, 46);
    COL_FACE = C565(24, 24, 28);   COL_DIAL_DIM = C565(150, 150, 158); COL_NEEDLE = C565(230, 40, 40);
    COL_TRAF_MOD = C565(255, 110, 0); COL_TRAF_HEAVY = C565(225, 30, 30); COL_TRAF_SEVERE = C565(130, 0, 20);   // the route itself is yellow here
  } else if (mode == 2) {                            // GTA: slate radar, light roads, gold motorways, purple route
    COL_BG = C565(44, 56, 72);     COL_RING = C565(12, 16, 24);    COL_GLOW = C565(26, 12, 46);
    COL_ROUTE = C565(195, 100, 255); COL_PASSED = C565(92, 74, 122);
    COL_PINK = C565(255, 70, 170); COL_PLATE = C565(16, 20, 30);   COL_TEXT = C565(240, 242, 246);
    COL_DIM = C565(150, 160, 175); COL_OK = C565(120, 220, 120);   COL_BAD = C565(255, 90, 90);
    COL_ROAD0 = C565(112, 126, 142); COL_ROAD1 = C565(176, 186, 196); COL_ROAD2 = C565(240, 205, 110);
    COL_ICON = C565(245, 245, 245); COL_AVATAR = C565(245, 245, 245); COL_OUTLINE = C565(14, 18, 28);
    COL_PARK = C565(60, 98, 66);   COL_WATER = C565(40, 76, 128); COL_BLDG = C565(66, 80, 98);
    COL_RPM_LO = C565(120, 220, 120); COL_RPM_MID = C565(240, 205, 110); COL_RPM_HI = C565(255, 90, 90);
    COL_RPM_TRACK = C565(22, 28, 40);
    COL_FACE = C565(22, 28, 40);   COL_DIAL_DIM = C565(150, 160, 175); COL_NEEDLE = C565(245, 245, 245);
    COL_TRAF_MOD = C565(255, 160, 20); COL_TRAF_HEAVY = C565(240, 50, 50); COL_TRAF_SEVERE = C565(170, 0, 40);
  } else if (mode == 1) {                            // light
    COL_BG = C565(238, 241, 246);  COL_RING = C565(190, 198, 212); COL_GLOW = C565(150, 205, 245);
    COL_ROUTE = C565(0, 110, 255); COL_PASSED = C565(170, 178, 192);
    COL_PINK = C565(235, 40, 100); COL_PLATE = C565(255, 255, 255); COL_TEXT = C565(25, 30, 45);
    COL_DIM = C565(110, 118, 135); COL_OK = C565(20, 150, 80);     COL_BAD = C565(210, 40, 40);
    COL_ROAD0 = C565(208, 214, 225); COL_ROAD1 = C565(178, 187, 203); COL_ROAD2 = C565(140, 150, 172);
    COL_ICON = C565(20, 25, 40);   COL_AVATAR = C565(235, 40, 100); COL_OUTLINE = C565(140, 20, 60);
    COL_PARK = C565(205, 228, 200); COL_WATER = C565(172, 208, 240); COL_BLDG = C565(214, 218, 228);
    COL_RPM_LO = C565(20, 170, 90); COL_RPM_MID = C565(240, 170, 0); COL_RPM_HI = C565(220, 40, 40);
    COL_RPM_TRACK = C565(205, 212, 225);
    COL_FACE = C565(238, 241, 246); COL_DIAL_DIM = C565(110, 118, 135); COL_NEEDLE = C565(220, 50, 40);
    COL_TRAF_MOD = C565(255, 150, 0); COL_TRAF_HEAVY = C565(230, 30, 30); COL_TRAF_SEVERE = C565(140, 0, 30);
  } else {                                           // dark
    COL_BG = C565(6, 8, 16);       COL_RING = C565(30, 36, 56);    COL_GLOW = C565(0, 70, 90);
    COL_ROUTE = C565(0, 230, 255); COL_PASSED = C565(60, 70, 90);
    COL_PINK = C565(255, 60, 120); COL_PLATE = C565(14, 18, 32);   COL_TEXT = C565(235, 240, 250);
    COL_DIM = C565(130, 140, 160); COL_OK = C565(60, 220, 120);    COL_BAD = C565(255, 90, 90);
    COL_ROAD0 = C565(34, 42, 64);  COL_ROAD1 = C565(62, 74, 102);  COL_ROAD2 = C565(92, 106, 142);
    COL_ICON = C565(255, 255, 255); COL_AVATAR = C565(255, 60, 120); COL_OUTLINE = C565(110, 20, 60);
    COL_PARK = C565(16, 52, 34);   COL_WATER = C565(10, 36, 80);   COL_BLDG = C565(36, 46, 74);
    COL_RPM_LO = C565(60, 220, 120); COL_RPM_MID = C565(255, 200, 40); COL_RPM_HI = C565(255, 70, 60);
    COL_RPM_TRACK = C565(26, 32, 50);
    COL_FACE = C565(6, 8, 16);     COL_DIAL_DIM = C565(130, 140, 160); COL_NEEDLE = C565(255, 90, 60);
    COL_TRAF_MOD = C565(255, 160, 20); COL_TRAF_HEAVY = C565(240, 50, 50); COL_TRAF_SEVERE = C565(170, 0, 40);
  }
}
