// ============================================================================
//  map_layers.h - background tiles (parks / water / buildings) and roads, drawn under the route.
//  lat0/lon0 = where we are (micro-degrees), s/c = sin/cos of the heading,
//  zoom = pixels per metre, tilt = perspective strength (0 = flat top-down).
// ============================================================================
#pragma once
#include <Arduino.h>

void drawFills(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt);
void drawRoads(int32_t lat0, int32_t lon0, float s, float c, float zoom, float tilt);

// One road segment already in screen pixels (public so it can be tested). wpx = width in px (radar style only).
void drawRoadSeg(int x0, int y0, int x1, int y1, uint8_t cls, int wpx);
