#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "stb_image.h"
#include "../platform.h"
#include "wii.h"
#include "font8x8.h"

typedef struct {
    GXTexObj object;
    u8 *pixels;
    int width, height, pitch, rows;
} Texture;

static Texture sprites[CW_SPRITE_CAPACITY], font;
static size_t texture_bytes;
static GXRModeObj *mode;
static void *buffers[2];
static int back;
static u8 fifo[256 * 1024] ATTRIBUTE_ALIGN(32);

/* GX stores a 4x4 tile as 32 bytes of AR followed by 32 bytes of GB. */
static bool upload(Texture *t, const u8 *rgba, int w, int h)
{
    int pitch = (w + 3) & ~3, rows = (h + 3) & ~3;
    size_t bytes = pitch * rows * 4;
    u8 *pixels = memalign(32, bytes);
    if (!pixels) return false;
    memset(pixels, 0, bytes);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, rgba += 4) {
            int tile = (y / 4) * (pitch / 4) + x / 4;
            u8 *p = pixels + tile * 64 + ((y % 4) * 4 + x % 4) * 2;
            p[0] = rgba[3];
            p[1] = rgba[0];
            p[32] = rgba[1];
            p[33] = rgba[2];
        }
    }
    DCFlushRange(pixels, bytes);
    *t = (Texture){.pixels = pixels, .width = w, .height = h, .pitch = pitch, .rows = rows};
    GX_InitTexObj(&t->object, pixels, pitch, rows, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&t->object, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_InvalidateTexAll();
    return true;
}

void platform_unload_sprites(void)
{
    GX_DrawDone();
    for (int i = 0; i < CW_SPRITE_CAPACITY; i++) {
        free(sprites[i].pixels);
        sprites[i] = (Texture){0};
    }
    texture_bytes = 0;
}

bool platform_prepare_sprites(const CwCore *core, const char *dir, CwError *error)
{
    int limit = core->profile->max_texture_size;
    size_t budget = core->profile->max_texture_bytes;
    for (int i = 0; i < core->draw_count; i++) {
        const CwDrawCommand *d = &core->draws[i];
        int id = d->sprite_id;
        if (d->kind != CW_DRAW_SPRITE || sprites[id].pixels) continue;
        char path[CW_PATH_MAX * 2];
        snprintf(path, sizeof path, "%s/%s", dir, core->sprites[id]);
        int w, h;
        FILE *file = fopen(path, "rb");
        if (file && stbi_info_from_file(file, &w, &h, NULL) && w > 0 && h > 0
            && w <= limit && h <= limit) {
            size_t bytes = (size_t)w * h * 4;
            if (bytes > budget - texture_bytes) {
                fclose(file);
                snprintf(error->message, sizeof error->message,
                         "Cannot load %.350s. Total texture memory exceeds %zu bytes.",
                         core->sprites[id], budget);
                return false;
            }
            u8 *rgba = stbi_load_from_file(file, &w, &h, NULL, 4);
            if (rgba && upload(&sprites[id], rgba, w, h)) texture_bytes += bytes;
            stbi_image_free(rgba);
        }
        if (file) fclose(file);
        if (!sprites[id].pixels) {
            snprintf(error->message, sizeof error->message,
                     "Cannot load %.380s. Use a PNG up to %dx%d pixels.",
                     core->sprites[id], limit, limit);
            return false;
        }
    }
    return true;
}

static void make_font(void)
{
    u8 *atlas = malloc(128 * 64 * 4);
    if (!atlas) return;
    memset(atlas, 255, 128 * 64 * 4);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 128; x++) {
            int c = y / 8 * 16 + x / 8;
            atlas[(y * 128 + x) * 4 + 3] =
                (font8x8_basic[c][y % 8] & (1 << (x % 8))) ? 255 : 0;
        }
    upload(&font, atlas, 128, 64);
    free(atlas);
}

bool video_init(void)
{
    VIDEO_Init();
    mode = VIDEO_GetPreferredMode(NULL);
    VIDEO_Configure(mode);
    for (int i = 0; i < 2; i++) {
        buffers[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
        VIDEO_ClearFrameBuffer(mode, buffers[i], COLOR_BLACK);
    }
    VIDEO_SetNextFramebuffer(buffers[0]);
    back = 1;
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    GX_Init(fifo, sizeof fifo);
    GX_SetCopyClear((GXColor){0, 0, 0, 255}, GX_MAX_Z24);
    GX_SetDispCopySrc(0, 0, mode->fbWidth, mode->efbHeight);
    f32 scale = GX_GetYScaleFactor(mode->efbHeight, mode->xfbHeight);
    u32 lines = GX_SetDispCopyYScale(scale);
    GX_SetDispCopyDst(mode->fbWidth, lines);
    GX_SetCopyFilter(mode->aa, mode->sample_pattern, GX_TRUE, mode->vfilter);
    GX_SetFieldMode(mode->field_rendering, mode->viHeight == 2 * mode->xfbHeight);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL,
                   GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetNumTevStages(1);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    Mtx identity;
    guMtxIdentity(identity);
    GX_LoadPosMtxImm(identity, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);
    make_font();
    return (mode->viTVMode >> 2) != VI_PAL;
}

static int width, height;
static Texture *bound;

static void viewport(int w, int h)
{
    width = w;
    height = h;
    int scale = mode->fbWidth / w;
    if (mode->efbHeight / h < scale) scale = mode->efbHeight / h;
    if (scale < 1) scale = 1;
    int x = (mode->fbWidth - w * scale) / 2, y = (mode->efbHeight - h * scale) / 2;
    GX_SetViewport(x, y, w * scale, h * scale, 0, 1);
    GX_SetScissor(x, y, w * scale, h * scale);
    Mtx44 projection;
    guOrtho(projection, 0, h, 0, w, -1.0f, 1.0f);
    GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
}

static void bind_texture(Texture *texture)
{
    bound = texture;
    if (texture) GX_LoadTexObj(&texture->object, GX_TEXMAP0);
    GX_SetTevOrder(GX_TEVSTAGE0, texture ? GX_TEXCOORD0 : GX_TEXCOORDNULL,
                   texture ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, texture ? GX_MODULATE : GX_PASSCLR);
}

static void vertex(int x, int y, GXColor color, float u, float v)
{
    GX_Position2s16(x, y);
    GX_Color4u8(color.r, color.g, color.b, color.a);
    GX_TexCoord2f32(u, v);
}

/* Clip before narrowing positions. UVs are in pixels until after clipping,
 * so a partially visible sprite never stretches or samples its padding. */
static void quad(int x, int y, int w, int h, GXColor color, int tx, int ty, int zoom)
{
    if (w <= 0 || h <= 0 || x >= width || y >= height || x <= -w || y <= -h) return;
    int l = x < 0 ? 0 : x, t = y < 0 ? 0 : y;
    int r = x > width - w ? width : x + w;
    int b = y > height - h ? height : y + h;
    float u0 = 0, u1 = 0, v0 = 0, v1 = 0;
    if (bound) {
        u0 = (tx + (l - x) / (float)zoom) / bound->pitch;
        u1 = (tx + (r - x) / (float)zoom) / bound->pitch;
        v0 = (ty + (t - y) / (float)zoom) / bound->rows;
        v1 = (ty + (b - y) / (float)zoom) / bound->rows;
    }
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    vertex(l, t, color, u0, v0);
    vertex(r, t, color, u1, v0);
    vertex(r, b, color, u1, v1);
    vertex(l, b, color, u0, v1);
    GX_End();
}

static const GXColor white = {255, 255, 255, 255};

static void label(const char *s, int x, int y, GXColor color)
{
    while (*s) {
        unsigned c = (unsigned char)*s++;
        if (c < 32 || c > 126) c = '?';
        quad(x, y, 16, 16, color, c % 16 * 8, c / 16 * 8, 2);
        x += 16;
    }
}

static void overlay(const CwError *error)
{
    viewport(mode->fbWidth, mode->efbHeight);
    bind_texture(NULL);
    quad(0, 0, width, height, (GXColor){30, 8, 16, 235}, 0, 0, 1);
    if (!font.pixels) return;
    bind_texture(&font);
    label("Script error - game paused", 48, 32, (GXColor){255, 110, 110, 255});
    label("Press - to reload, HOME to exit", 48, height - 48, (GXColor){210, 210, 210, 255});

    char message[sizeof error->file + sizeof error->message + 32];
    if (error->line > 0)
        snprintf(message, sizeof message, "%s, line %d\n%s", error->file, error->line, error->message);
    else
        snprintf(message, sizeof message, "%s%s%s", error->file, *error->file ? "\n" : "", error->message);
    const char *s = message;
    int columns = (width - 96) / 16;
    for (int y = 64; *s && y <= height - 80; y += 20) {
        char line[64];
        int n = 0, space = 0;
        while (n < columns && s[n] && s[n] != '\n') {
            if (s[n] == ' ') space = n;
            n++;
        }
        if (s[n] && s[n] != ' ' && s[n] != '\n' && space) n = space;
        memcpy(line, s, n);
        line[n] = 0;
        s += n;
        if (*s == ' ' || *s == '\n') s++;
        if (*s && y + 20 > height - 80)
            strcpy(line + (n > columns - 3 ? columns - 3 : n), "...");
        label(line, 48, y, white);
    }
}

void platform_present(const CwCore *core, const CwError *error)
{
    viewport(mode->fbWidth, mode->efbHeight);
    bind_texture(NULL);
    quad(0, 0, width, height, (GXColor){0, 0, 0, 255}, 0, 0, 1);
    viewport(core->width, core->height);
    for (int i = 0; i < core->draw_count; i++) {
        const CwDrawCommand *d = &core->draws[i];
        if (d->kind == CW_DRAW_SPRITE) {
            Texture *sprite = &sprites[d->sprite_id];
            if (!sprite->pixels) continue;
            if (bound != sprite) bind_texture(sprite);
            quad(d->x, d->y, sprite->width, sprite->height, white, 0, 0, 1);
        } else {
            if (bound) bind_texture(NULL);
            GXColor color = {d->color.r, d->color.g, d->color.b, 255};
            if (d->kind == CW_DRAW_CLEAR) quad(0, 0, width, height, color, 0, 0, 1);
            else quad(d->x, d->y, d->w, d->h, color, 0, 0, 1);
        }
    }
    if (error) overlay(error);
    GX_CopyDisp(buffers[back], GX_TRUE);
    GX_DrawDone();
    VIDEO_SetNextFramebuffer(buffers[back]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    back ^= 1;
}
