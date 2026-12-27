// ============================================================================
//  hud.h - text and plates on top of the map: next turn, street name, status line, waiting screen.
// ============================================================================
#pragma once
#include <Arduino.h>
#include "../app_state.h"

// True if the maneuver should be shown (received recently, or we are in the demo).
bool navIsFresh(const Nav &n, uint32_t now);

// "180 m", "1.2 km". compact = shorter ("1.2km", "12km") for tight spaces.
void formatDistance(char *buf, size_t n, uint16_t metres, bool compact);

void drawWaiting(float rpm);                    // no route yet (shows big RPM if the ring is on)
void drawNextTurn(const Nav &n);                // plate at the top with icon and distance
void drawStreetName(const Nav &n);              // plate near the bottom
void drawStatusLine(uint32_t now, const Pose &p, float speedMps);

int  statusLineY();                             // moves down when the RPM readout is shown
