/* The contract every scripting language implements.
 *
 * One language is linked into a build. Every function here returns normally
 * even if the script misbehaves: failures are reported through CwError. */
#ifndef CARTWHEEL_SCRIPT_H
#define CARTWHEEL_SCRIPT_H

#include "../core/cartwheel.h"

typedef struct Script Script;

/* Start a fresh language VM and run the game's entry script (main.lua for Lua).
 * Limits come from core->profile. Returns NULL and fills `error` on failure. */
Script *script_open(CwCore *core, const char *game_dir, CwError *error);

/* Call the game's update() or draw(), if it has one. After a failure the only
 * useful thing left to do is script_close(). */
bool script_update(Script *script, CwError *error);
bool script_events(Script *script, CwError *error);
bool script_draw(Script *script, CwError *error);

/* Free the VM and everything the script allocated. NULL is allowed. */
void script_close(Script *script);

#endif
