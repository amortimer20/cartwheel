#include "wii.h"

#ifdef EMBED_GAME
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include "game_tar.h"

typedef struct {
    const uint8_t *data;
    off_t size, pos;
} GameFile;

/* Only the build's uncompressed ustar archive is mounted. Each header and
 * its payload occupy whole 512-byte blocks. No per-file copies or index. */
static int game_open(struct _reent *r, void *fd, const char *path, int flags, int mode)
{
    (void)mode;
    if ((flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC))) {
        r->_errno = EROFS;
        return -1;
    }
    if (!strncmp(path, "game:", 5)) path += 5;
    while (*path == '/') path++;
    for (size_t offset = 0; offset + 512 <= game_tar_size;) {
        const char *header = (const char *)game_tar + offset;
        if (!*header) break;
        offset += 512;
        size_t size = strtoul(header + 124, NULL, 8);
        if (size > game_tar_size - offset) break;
        if (header[156] == '0') {
            char name[257];
            const char *prefix = header + 345;
            snprintf(name, sizeof name, "%.155s%s%.100s", prefix, *prefix ? "/" : "", header);
            const char *relative = !strncmp(name, "./", 2) ? name + 2 : name;
            if (!strcmp(relative, path)) {
                *(GameFile *)fd = (GameFile){game_tar + offset, size, 0};
                return 0;
            }
        }
        offset += (size + 511) & ~(size_t)511;
    }
    r->_errno = ENOENT;
    return -1;
}

static ssize_t game_read(struct _reent *r, void *fd, char *out, size_t count)
{
    (void)r;
    GameFile *file = fd;
    if (file->pos >= file->size) return 0;
    size_t left = file->size - file->pos;
    if (count > left) count = left;
    memcpy(out, file->data + file->pos, count);
    file->pos += count;
    return count;
}

static off_t game_seek(struct _reent *r, void *fd, off_t delta, int origin)
{
    GameFile *file = fd;
    off_t base = origin == SEEK_END ? file->size : origin == SEEK_CUR ? file->pos : 0;
    off_t pos;
    if ((origin != SEEK_SET && origin != SEEK_CUR && origin != SEEK_END)
        || __builtin_add_overflow(base, delta, &pos) || pos < 0) {
        r->_errno = EINVAL;
        return -1;
    }
    return file->pos = pos;
}

static int game_stat(struct _reent *r, void *fd, struct stat *st)
{
    (void)r;
    *st = (struct stat){.st_mode = S_IFREG | 0444, .st_size = ((GameFile *)fd)->size};
    return 0;
}

static int game_close(struct _reent *r, void *fd)
{
    (void)r;
    (void)fd;
    return 0;
}

const char *game_mount(void)
{
    static const devoptab_t device = {
        .name = "game", .structSize = sizeof(GameFile),
        .open_r = game_open, .close_r = game_close, .read_r = game_read,
        .seek_r = game_seek, .fstat_r = game_stat
    };
    AddDevice(&device);
    return "game:";
}
#else
#include <fat.h>

const char *game_mount(void)
{
    fatInitDefault();
    return "sd:/apps/cartwheel/game";
}
#endif
