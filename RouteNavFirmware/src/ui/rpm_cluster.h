// ============================================================================
//  rpm_cluster.h - full-screen analogue RPM dial with the next turn in the bottom wedge.
// ============================================================================
#pragma once
#include <Arduino.h>
#include "../app_state.h"

// Draws the whole frame except the final flush. nav is the latest maneuver (may be stale / invalid).
void drawRpmCluster(uint32_t now, const Nav &nav, float rpm);
