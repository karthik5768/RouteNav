// ============================================================================
//  display.h - the GC9A01 panel and its full-frame canvas (no flicker).
// ============================================================================
#pragma once
#include <Arduino_GFX_Library.h>

extern Arduino_Canvas *gfx;        // draw everything here, then gfx->flush() once per frame

bool displayBegin();               // false if the display or the frame buffer could not start
