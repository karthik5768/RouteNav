// ============================================================================
//  rpm_ring.h - RPM bar around the edge of the map (270 degree sweep, open at the bottom).
// ============================================================================
#pragma once
#include <Arduino.h>

// Colour for an RPM value: green below RPM_WARN, amber below RPM_REDLINE, red above.
uint16_t rpmZoneColor(float rpm);

// The segmented ring. Lit segments follow the RPM; unlit ones show a faint track (tinted red in the red zone).
void drawRpmRing(float rpm);

// Small "8450 rpm" readout with the status line below it (used on the map when the ring is on).
void drawRpmReadout(float rpm);

// Big centred RPM number for when there is no route yet.
void drawRpmBig(float rpm, int y);
