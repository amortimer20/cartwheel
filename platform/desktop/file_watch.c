#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* for st_mtim */
#endif

#include "file_watch.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define MAX_DEPTH 8           /* also stops folder links that loop */
#define PATH_SIZE 1024

static uint64_t scan(const char *dir, int depth);

/* Hidden files, "." and ".." are skipped, but not CartScript's output. */
static bool is_skipped(const char *name)
{
    return name[0] == '.' && strcmp(name, ".cartwheel") != 0;
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size)
{
    const unsigned char *bytes = data;   /* FNV-1a */
    for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 1099511628211u;
    return hash;
}

static uint64_t visit(const char *dir, const char *name, bool is_dir,
                      uint64_t modified, uint64_t size, int depth)
{
    char path[PATH_SIZE];
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) return 0;
    if (is_dir) return depth < MAX_DEPTH ? scan(path, depth + 1) : 0;

    static const char *const watched[] = {".lua", ".png", ".wav", ".ogg", ".ini"};
    const char *extension = strrchr(name, '.');
    /* CartScript reports compile errors in .cartwheel/error.txt. */
    bool found = strcmp(name, "error.txt") == 0;
    for (size_t i = 0; extension && i < sizeof watched / sizeof watched[0]; i++)
        if (strcmp(extension, watched[i]) == 0) found = true;
    if (!found) return 0;
    uint64_t hash = hash_bytes(14695981039346656037u, path, strlen(path));
    hash = hash_bytes(hash, &modified, sizeof modified);
    return hash_bytes(hash, &size, sizeof size);
}

/* Hashes are added together, so the order files are listed in is irrelevant. */
static uint64_t scan(const char *dir, int depth)
{
    uint64_t total = 0;
#ifdef _WIN32
    char pattern[PATH_SIZE + 4];
    snprintf(pattern, sizeof pattern, "%s/*", dir);
    WIN32_FIND_DATAA entry;
    HANDLE find = FindFirstFileA(pattern, &entry);
    if (find == INVALID_HANDLE_VALUE) return 0;
    do {
        if (is_skipped(entry.cFileName)) continue;
        uint64_t modified = (uint64_t)entry.ftLastWriteTime.dwHighDateTime << 32
                          | entry.ftLastWriteTime.dwLowDateTime;
        uint64_t size = (uint64_t)entry.nFileSizeHigh << 32 | entry.nFileSizeLow;
        bool is_dir = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        total += visit(dir, entry.cFileName, is_dir, modified, size, depth);
    } while (FindNextFileA(find, &entry));
    FindClose(find);
#else
    DIR *handle = opendir(dir);
    if (!handle) return 0;
    for (struct dirent *entry; (entry = readdir(handle)) != NULL;) {
        char path[PATH_SIZE];
        struct stat info;
        if (is_skipped(entry->d_name)) continue;
        if (snprintf(path, sizeof path, "%s/%s", dir, entry->d_name) >= (int)sizeof path
            || stat(path, &info) != 0)
            continue;
#if defined(__APPLE__)
        struct timespec time = info.st_mtimespec;
#else
        struct timespec time = info.st_mtim;
#endif
        uint64_t modified = (uint64_t)time.tv_sec * 1000000000u + (uint64_t)time.tv_nsec;
        total += visit(dir, entry->d_name, S_ISDIR(info.st_mode), modified,
                       (uint64_t)info.st_size, depth);
    }
    closedir(handle);
#endif
    return total;
}

uint64_t file_watch_signature(const char *dir) { return scan(dir, 0); }
