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

/* Cache the textures needed by this draw list until reload or shutdown. */
bool platform_prepare_sprites(const CwCore *core, const char *dir, CwError *error);
void platform_unload_sprites(void);

/* Called once per unpaused frame: carry out core->audio in order, loading files
 * from `dir` as needed, and keep music streaming. At most profile->max_voices
 * sounds play at once. A missing or unusable file fails with an explanation. */
bool platform_audio_update(const CwCore *core, const char *dir, CwError *error);

/* Silence everything because the game stopped on an error. Only a reload
 * leaves that state, so there is no resume. */
void platform_audio_pause(void);

/* Stop all audio and unload its files, for reload and shutdown. */
void platform_audio_reset(void);

/* Show core->draws on a black core->width by core->height screen. If `error` is
 * not NULL, the game is paused on it, so show it over the picture. */
void platform_present(const CwCore *core, const CwError *error);

#endif
