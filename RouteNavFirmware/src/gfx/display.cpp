#include "display.h"
#include "../config.h"

static Arduino_DataBus *bus   = new Arduino_ESP32SPI(PIN_DC, PIN_CS, PIN_SCK, PIN_MOSI, GFX_NOT_DEFINED);
static Arduino_GFX     *panel = new Arduino_GC9A01(bus, PIN_RST, SCREEN_ROTATION, true /* IPS */);
Arduino_Canvas         *gfx   = new Arduino_Canvas(240, 240, panel);

bool displayBegin() { return gfx->begin(SPI_HZ); }
