/* The contract every console (and the desktop player) implements.
 *
 * A platform also provides main(): it sets up the hardware, then loops calling
 * player_frame(), which calls back into these functions. */
#ifndef CARTWHEEL_PLATFORM_H
#define CARTWHEEL_PLATFORM_H

#include "../core/cartwheel.h"

/* Set held[button] to true for each virtual gamepad button that is down.
 * All entries start out false. */
void platform_poll_input(bool held[CW_BUTTON_COUNT]);

/* Show core->draws on a black core->width by core->height screen. If `error` is
 * not NULL, the game is paused on it, so show it over the picture. */
void platform_present(const CwCore *core, const CwError *error);

#endif
