// ============================================================================
//  draw_util.h - small drawing helpers shared by the screens.
// ============================================================================
#pragma once
#include <Arduino.h>

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

// Blend two RGB565 colours: t = 0 gives a, t = 256 gives b.
static inline uint16_t mix565(uint16_t a, uint16_t b, int t) {
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = (ar * (256 - t) + br * t) >> 8;
  int g = (ag * (256 - t) + bg * t) >> 8;
  int bl = (ab * (256 - t) + bb * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

// Clip a line to a box a little bigger than the screen (Liang-Barsky). False = nothing to draw.
bool clipLine(float &x0, float &y0, float &x1, float &y1);

// A line with width w, drawn as two triangles.
void thickLine(float x0, float y0, float x1, float y1, float w, uint16_t col);

// Text centred on cx. y is the top of the text. size 1 = 6x8 px per character.
void textCentered(const char *s, int cx, int y, int size, uint16_t col);

// A solid ring band covering radii rIn..rOut inclusive (centre 120,120), no gaps.
// (Plain drawCircle at each radius leaves pixel holes, so this fills the band with triangles.)
void fillRingBand(int rIn, int rOut, uint16_t col);

// A band of a ring between radii rIn and rOut, from angle a0 to a1 (degrees clockwise from straight up).
void fillArc(int cx, int cy, int rIn, int rOut, float a0, float a1, uint16_t col);
