/* Wii audio is deferred to milestone 3b. */
#include "../platform.h"

bool platform_audio_update(const CwCore *core, const char *dir, CwError *error)
{
    (void)core;
    (void)dir;
    (void)error;
    return true;
}

void platform_audio_pause(void) {}
void platform_audio_reset(void) {}
