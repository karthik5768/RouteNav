// ============================================================================
//  screens.h - picks what is on screen: the map (optionally with the RPM ring) or the full RPM cluster.
// ============================================================================
#pragma once
#include <Arduino.h>

void renderFrame(uint32_t now);      // draws and flushes one frame
