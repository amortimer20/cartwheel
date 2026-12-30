/* Detects saved files. Separate from main.c because windows.h and raylib.h
 * cannot be included together. */
#ifndef CARTWHEEL_FILE_WATCH_H
#define CARTWHEEL_FILE_WATCH_H

#include <stdint.h>

/* A number that changes when any .lua, .png, .wav, .ogg or .ini file under `dir` is
 * saved, added, removed or renamed. Names starting with "." are skipped. */
uint64_t file_watch_signature(const char *dir);

#endif
