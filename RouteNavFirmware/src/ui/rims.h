// ============================================================================
//  rims.h - the edge of the round map for each style.
// ============================================================================
#pragma once
void drawBackground();               // thin ring for the dark / light styles (drawn first)
void drawGtaRing();                  // GTA: dark band with a thin light line inside (drawn over the roads)
void drawRadarRing(float hdgDeg);    // radar: thick black band with an N badge that swings round as you turn
