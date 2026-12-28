/* Stands in for the modes, the popup and the settings in the test images: they
 * run from RAM, which has no room for the other modes, and must not write to flash. */
#include "bridge.h"
#include "menu.h"
#include "mode.h"
#include "status.h"

void mode_init(void) {}
void mode_poll(void) { bridge_poll(); }
void mode_draw(void) { status_poll(); }
enum mode mode_get(void) { return MODE_RAW; }
bool mode_set(enum mode m) { return m == MODE_RAW; }
const char *mode_name(enum mode m) { (void)m; return "Raw K-line"; }
const char *mode_id(enum mode m) { (void)m; return "raw"; }
bool menu_poll(void) { return false; }
