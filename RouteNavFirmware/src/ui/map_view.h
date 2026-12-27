// ============================================================================
//  map_view.h - the heading-up scrolling map: background, route, you, plates, optional RPM ring.
// ============================================================================
#pragma once
#include <Arduino.h>
#include "../app_state.h"

// Draws one full map frame (no flush). rpm is the smoothed RPM for the ring / readout.
void renderMapFrame(uint32_t now, const Pose &p, const Nav &n, float rpm);
