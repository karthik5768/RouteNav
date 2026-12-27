// ============================================================================
//  RouteNav display - ESP32-C3 + 240x240 round GC9A01.
//  main.cpp only wires things together; see README.md for the file map.
// ============================================================================
#include <Arduino.h>
#include "config.h"
#include "app_state.h"
#include "ble_link.h"
#include "demo.h"
#include "rpm_input.h"
#include "gfx/display.h"
#include "gfx/theme.h"
#include "ui/screens.h"

void setup() {
  Serial.begin(115200);
  applyTheme(DEFAULT_THEME);
  if (!displayBegin()) Serial.println("Display or frame buffer init failed (not enough RAM?)");
  gfx->fillScreen(COL_BG);
  gfx->flush();
  rpmBegin();
  setupBle();
  Serial.println("RouteNav ready");
}

void loop() {
  uint32_t now = millis();

  applyPendingUpdates();
  demoUpdate(now);

  static uint32_t lastFrame = 0, lastStat = 0;
  static uint16_t frames = 0;
  if (now - lastFrame >= FRAME_MS) {
    lastFrame = now;
    rpmFrameUpdate(now);
    renderFrame(now);
    frames++;
  }
  if (now - lastStat >= 2000) {
    Serial.printf("fps %.1f  route pts %u  ble %d  free heap %u  style %d tiles %s tri %u roads %u  rpm %d ring %d full %d\n",
                  frames * 1000.0f / (now - lastStat), (unsigned)aCount, (int)bleConnected,
                  (unsigned)ESP.getFreeHeap(), (int)gSet.theme, gSet.tiles ? "ON" : "off",
                  (unsigned)tfN, (unsigned)rdLines, (int)rpmShown(), (int)gSet.rpmRing, (int)gSet.rpmFull);
    frames = 0;
    lastStat = now;
  }
}
