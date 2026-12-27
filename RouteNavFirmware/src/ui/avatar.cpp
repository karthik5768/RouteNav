#include "avatar.h"
#include "../config.h"
#include "../gfx/display.h"
#include "../gfx/theme.h"

// One copy of the arrow. g = size factor, q = how squashed it is (1 = flat top-down), dy = downward shift.
static void avatarShape(int dy, float g, float q, uint16_t col, bool chevron) {
  if (chevron) {                                        // GTA / radar blip: arrow with a notch at the back
    int ty = CY + (int)(-14 * g * q) + dy, by = CY + (int)(10 * g * q) + dy, ny = CY + (int)(4 * g * q) + dy;
    int hw = (int)(10 * g);
    gfx->fillTriangle(CX, ty, CX - hw, by, CX, ny, col);
    gfx->fillTriangle(CX, ty, CX + hw, by, CX, ny, col);
  } else {
    gfx->fillTriangle(CX, CY + (int)(-15 * g * q) + dy, CX - (int)(11 * g), CY + (int)(10 * g * q) + dy,
                      CX + (int)(11 * g), CY + (int)(10 * g * q) + dy, col);
  }
}

void drawAvatar(float tf) {
  float q = 1.0f - 0.45f * tf;
  int depth = (int)(5.0f * tf + 0.5f);
  for (int d = depth; d >= 1; d--) avatarShape(d, chevronOn ? 1.3f : 1.0f, q, COL_OUTLINE, chevronOn);
  if (chevronOn) {
    avatarShape(0, 1.3f, q, COL_OUTLINE, true);
    avatarShape(0, 1.0f, q, COL_AVATAR, true);
  } else {
    avatarShape(0, 1.0f, q, COL_AVATAR, false);
    gfx->fillTriangle(CX, CY + (int)(-8 * q), CX - 6, CY + (int)(6 * q), CX + 6, CY + (int)(6 * q), COL_WHITE);
  }
}
