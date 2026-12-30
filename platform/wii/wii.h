#pragma once
#include <stdbool.h>

const char *game_mount(void);
bool video_init(void); /* true for 60 Hz modes */
void audio_init(void);
void audio_shutdown(void);
