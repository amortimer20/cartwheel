#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <math.h>
#include <string.h>

#include "../../player/player.h"
#include "../platform.h"
#include "wii.h"

static volatile bool quitting;
static volatile bool power_off;
static bool buttons[CW_BUTTON_COUNT];

static void power_pressed(void) { power_off = true; }
static void remote_power(s32 channel) { (void)channel; power_pressed(); }
static void reset_pressed(u32 irq, void *ctx)
{
    (void)irq;
    (void)ctx;
    quitting = true;
}

void platform_poll_input(bool held[CW_BUTTON_COUNT])
{
    memcpy(held, buttons, sizeof buttons);
}

/* Scan even while paused. All fixed steps this frame see the same state. */
static bool scan_controls(void)
{
    static bool chord[4];
    bool reload = false;
    WPAD_ScanPads();
    PAD_ScanPads();
    memset(buttons, 0, sizeof buttons);
    for (int i = 0; i < 4; i++) {
        u32 type;
        u32 mask = 0xffff;
        if (WPAD_Probe(i, &type) == WPAD_ERR_NONE && type == WPAD_EXP_CLASSIC)
            mask = UINT32_MAX;
        u32 held = WPAD_ButtonsHeld(i) & mask;
        u32 down = WPAD_ButtonsDown(i) & mask;
        u16 gc = PAD_ButtonsHeld(i);
        const int deadzone = 40;
        int x = PAD_StickX(i), y = PAD_StickY(i);
        if (x < -deadzone) gc |= PAD_BUTTON_LEFT;
        if (x > deadzone) gc |= PAD_BUTTON_RIGHT;
        if (y > deadzone) gc |= PAD_BUTTON_UP;
        if (y < -deadzone) gc |= PAD_BUTTON_DOWN;
        /* Sideways remote, D-pad at the left. */
        buttons[CW_LEFT]  |= (held & (WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_LEFT)) || (gc & PAD_BUTTON_LEFT);
        buttons[CW_RIGHT] |= (held & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_RIGHT)) || (gc & PAD_BUTTON_RIGHT);
        buttons[CW_UP]    |= (held & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_UP)) || (gc & PAD_BUTTON_UP);
        buttons[CW_DOWN]  |= (held & (WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_DOWN)) || (gc & PAD_BUTTON_DOWN);
        buttons[CW_A]     |= (held & (WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_A)) || (gc & PAD_BUTTON_A);
        buttons[CW_B]     |= (held & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_B)) || (gc & PAD_BUTTON_B);
        buttons[CW_START] |= (held & (WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS)) || (gc & PAD_BUTTON_START);

        reload |= (down & (WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS))
                  || (PAD_ButtonsDown(i) & PAD_TRIGGER_Z);
        const u16 combo = PAD_TRIGGER_L | PAD_TRIGGER_R | PAD_BUTTON_START;
        bool pressed = (gc & combo) == combo;
        if ((down & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) || (pressed && !chord[i]))
            quitting = true;
        chord[i] = pressed;
    }
    return reload;
}

int main(void)
{
    SYS_STDIO_Report(true);
    bool sixty_hz = video_init();
    audio_init();
    PAD_Init();
    WPAD_Init();
    SYS_SetPowerCallback(power_pressed);
    SYS_SetResetCallback(reset_pressed);
    WPAD_SetPowerButtonCallback(remote_power);

    static Player player;
    player_init(&player, game_mount());
    u64 previous = gettime();
    while (!quitting && !power_off) {
        bool reload = scan_controls();
        if (quitting || power_off) break;
        if (reload) {
            player_reload(&player);
            previous = gettime();
        }
        u64 now = gettime();
        double dt = ticks_to_microsecs(now - previous) / 1000000.0;
        previous = now;
        if (sixty_hz && fabs(dt - 1.0 / 60.0) <= 0.0005) dt = 1.0 / 60.0;
        player_frame(&player, dt);
    }
    player_shutdown(&player);
    audio_shutdown();
    WPAD_Shutdown();
    if (power_off) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    return 0;
}
