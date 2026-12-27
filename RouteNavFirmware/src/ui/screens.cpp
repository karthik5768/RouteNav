#include "screens.h"
#include "icons.h"
#include "map_view.h"
#include "rpm_cluster.h"
#include "../app_state.h"
#include "../config.h"
#include "../gfx/display.h"
#include "../rpm_input.h"

void renderFrame(uint32_t now) {
#if ICON_TEST
  drawIconTest();
  gfx->flush();
  return;
#endif
  Pose p; Nav n;
  getSnapshot(p, n);
  float rpm = rpmShown();
  if (gSet.rpmFull && RPM_ENABLED) drawRpmCluster(now, n, rpm);
  else                             renderMapFrame(now, p, n, rpm);
  gfx->flush();
}
