// Controllers -> GamePad. Wii Remote (sideways, +Nunchuk, Classic) and GameCube pad.
#include "cafe.h"
#include "opt.h"
#ifndef ARMBOOT                 // without IOS there is no Bluetooth stack: GameCube pad only
#include <wiiuse/wpad.h>
#endif
#include <vpad/input.h>
#include <math.h>

// Drawing a frame can take longer than a button is held. Look at the pad on
// every retrace, so that such a press still reaches the title once.
static vu32 s_seen;
static void look(u32 n) { PADStatus st[PAD_CHANMAX]; if (PAD_Read(st) & PAD_CHAN0_BIT) s_seen |= st[0].button; }
void input_init(void) {
    PAD_Init(); VIDEO_SetPostRetraceCallback(look);
#ifndef ARMBOOT
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, 1280, 720);
#endif
}
static float clampf(float v) { return v > 1 ? 1 : v < -1 ? -1 : fabsf(v) < 0.15f ? 0 : v; }
#ifndef ARMBOOT
static void stick(const joystick_t *j, float *x, float *y) {
    float m = j->mag > 1 ? 1 : j->mag, a = j->ang * (float)M_PI / 180.0f;
    if (!(m > 0.15f)) return;
    *x = m * sinf(a); *y = m * cosf(a);
}
#endif
#define M(have, bit, to) if ((have) & (bit)) p->hold |= VPAD_BUTTON_##to
void input_read(Pad *p) {
    static u32 prev;
    memset(p, 0, sizeof *p);
    PAD_ScanPads();
    u32 lv = IRQ_Disable(), g = PAD_ButtonsHeld(0) | s_seen; s_seen = 0; IRQ_Restore(lv);
    M(g, PAD_BUTTON_A, A); M(g, PAD_BUTTON_B, B); M(g, PAD_BUTTON_X, X); M(g, PAD_BUTTON_Y, Y);
    M(g, PAD_BUTTON_LEFT, LEFT); M(g, PAD_BUTTON_RIGHT, RIGHT); M(g, PAD_BUTTON_UP, UP); M(g, PAD_BUTTON_DOWN, DOWN);
    M(g, PAD_BUTTON_START, PLUS); M(g, PAD_TRIGGER_L, ZL); M(g, PAD_TRIGGER_R, ZR);
    p->lx = clampf(PAD_StickX(0) / 80.0f); p->ly = clampf(PAD_StickY(0) / 80.0f);
    p->rx = clampf(PAD_SubStickX(0) / 70.0f); p->ry = clampf(PAD_SubStickY(0) / 70.0f);
    u32 sys = g & PAD_TRIGGER_Z ? 1 : 0; if (sys && g & (PAD_TRIGGER_L | PAD_TRIGGER_R)) { p->hold &= ~(VPAD_BUTTON_ZL | VPAD_BUTTON_ZR); M(g, PAD_TRIGGER_L, L); M(g, PAD_TRIGGER_R, R); sys = 0; }      // with Z held: the upper pair

#ifndef ARMBOOT
    WPAD_ScanPads();
    WPADData *w = WPAD_Data(0); u32 b = WPAD_ButtonsHeld(0), type;
    if (WPAD_Probe(0, &type) == WPAD_ERR_NONE && w) {
        if (w->exp.type == WPAD_EXP_CLASSIC) {
            M(b, WPAD_CLASSIC_BUTTON_A, A); M(b, WPAD_CLASSIC_BUTTON_B, B); M(b, WPAD_CLASSIC_BUTTON_X, X); M(b, WPAD_CLASSIC_BUTTON_Y, Y);
            M(b, WPAD_CLASSIC_BUTTON_LEFT, LEFT); M(b, WPAD_CLASSIC_BUTTON_RIGHT, RIGHT); M(b, WPAD_CLASSIC_BUTTON_UP, UP); M(b, WPAD_CLASSIC_BUTTON_DOWN, DOWN);
            M(b, WPAD_CLASSIC_BUTTON_PLUS, PLUS); M(b, WPAD_CLASSIC_BUTTON_MINUS, MINUS); M(b, WPAD_CLASSIC_BUTTON_FULL_L, L); M(b, WPAD_CLASSIC_BUTTON_FULL_R, R);
            M(b, WPAD_CLASSIC_BUTTON_ZL, ZL); M(b, WPAD_CLASSIC_BUTTON_ZR, ZR);
            stick(&w->exp.classic.ljs, &p->lx, &p->ly); stick(&w->exp.classic.rjs, &p->rx, &p->ry);
            if (b & WPAD_CLASSIC_BUTTON_HOME) sys |= 2;
        } else if (w->exp.type == WPAD_EXP_NUNCHUK) {
            M(b, WPAD_BUTTON_A, A); M(b, WPAD_BUTTON_1, X); M(b, WPAD_NUNCHUK_BUTTON_Z, B); M(b, WPAD_NUNCHUK_BUTTON_C, Y);
            M(b, WPAD_BUTTON_LEFT, LEFT); M(b, WPAD_BUTTON_RIGHT, RIGHT); M(b, WPAD_BUTTON_UP, UP); M(b, WPAD_BUTTON_DOWN, DOWN);
            stick(&w->exp.nunchuk.js, &p->lx, &p->ly);
        } else {                                                    // sideways
            M(b, WPAD_BUTTON_2, A); M(b, WPAD_BUTTON_1, B); M(b, WPAD_BUTTON_A, X);
            M(b, WPAD_BUTTON_UP, LEFT); M(b, WPAD_BUTTON_DOWN, RIGHT); M(b, WPAD_BUTTON_RIGHT, UP); M(b, WPAD_BUTTON_LEFT, DOWN);
        }
        M(b, WPAD_BUTTON_PLUS, PLUS); M(b, WPAD_BUTTON_MINUS, MINUS);
        if (b & WPAD_BUTTON_HOME) sys |= 2;
        if (w->exp.type == WPAD_EXP_NUNCHUK && (b & WPAD_BUTTON_2)) sys |= 1;
        if (w->ir.valid && (b & WPAD_BUTTON_B)) { p->touch = true; p->tx = w->ir.x / 1280.0f; p->ty = w->ir.y / 720.0f; }
    }
#endif
    if ((g & (PAD_BUTTON_START | PAD_TRIGGER_Z)) == (PAD_BUTTON_START | PAD_TRIGGER_Z)) sys = 2;
    if (g_opt.ab) {                                                 // Xbox order: A and B, X and Y trade places
        u32 h = p->hold; p->hold &= ~(VPAD_BUTTON_A | VPAD_BUTTON_B | VPAD_BUTTON_X | VPAD_BUTTON_Y);
        M(h, VPAD_BUTTON_A, B); M(h, VPAD_BUTTON_B, A); M(h, VPAD_BUTTON_X, Y); M(h, VPAD_BUTTON_Y, X);
    }
    if (g_opt.dpad) {
        if (p->hold & VPAD_BUTTON_LEFT) p->lx = -1; if (p->hold & VPAD_BUTTON_RIGHT) p->lx = 1;
        if (p->hold & VPAD_BUTTON_DOWN) p->ly = -1; if (p->hold & VPAD_BUTTON_UP) p->ly = 1;
    }
    u32 down = sys & ~prev; prev = sys;
    if (down & 1) g_show_drc = !g_show_drc;                         // Z / 2: swap TV and GamePad picture
    if (down & 2) g_quit = true;                                    // HOME / Start+Z: leave the title
}

// The menu has its own names for the buttons: those of an upright Wii Remote.
#undef M
#define M(have, bit, to) if ((have) & (bit)) k |= K_##to
u32 input_menu(void) {
    u32 k = 0; PAD_ScanPads();
    u32 lv = IRQ_Disable(), g = PAD_ButtonsHeld(0) | s_seen; s_seen = 0; IRQ_Restore(lv);
    M(g, PAD_BUTTON_UP, UP); M(g, PAD_BUTTON_DOWN, DOWN); M(g, PAD_BUTTON_LEFT, LEFT); M(g, PAD_BUTTON_RIGHT, RIGHT);
    M(g, PAD_BUTTON_A, A); M(g, PAD_BUTTON_B, B); M(g, PAD_BUTTON_Y, ONE); M(g, PAD_BUTTON_X, TWO); M(g, PAD_TRIGGER_L, MINUS); M(g, PAD_TRIGGER_R, PLUS);
    if ((g & (PAD_BUTTON_START | PAD_TRIGGER_Z)) == (PAD_BUTTON_START | PAD_TRIGGER_Z)) k |= K_EXIT;
    int x = PAD_StickX(0), y = PAD_StickY(0); if (x < -40) k |= K_LEFT; if (x > 40) k |= K_RIGHT; if (y < -40) k |= K_DOWN; if (y > 40) k |= K_UP;
#ifndef ARMBOOT
    WPAD_ScanPads(); u32 b = WPAD_ButtonsHeld(0), type;
    if (WPAD_Probe(0, &type) == WPAD_ERR_NONE) {
        M(b, WPAD_BUTTON_UP, UP); M(b, WPAD_BUTTON_DOWN, DOWN); M(b, WPAD_BUTTON_LEFT, LEFT); M(b, WPAD_BUTTON_RIGHT, RIGHT);
        M(b, WPAD_BUTTON_A, A); M(b, WPAD_BUTTON_B, B); M(b, WPAD_BUTTON_1, ONE); M(b, WPAD_BUTTON_2, TWO); M(b, WPAD_BUTTON_MINUS, MINUS); M(b, WPAD_BUTTON_PLUS, PLUS); M(b, WPAD_BUTTON_HOME, EXIT);
        if (type == WPAD_EXP_CLASSIC) {
            M(b, WPAD_CLASSIC_BUTTON_UP, UP); M(b, WPAD_CLASSIC_BUTTON_DOWN, DOWN); M(b, WPAD_CLASSIC_BUTTON_LEFT, LEFT); M(b, WPAD_CLASSIC_BUTTON_RIGHT, RIGHT);
            M(b, WPAD_CLASSIC_BUTTON_A, A); M(b, WPAD_CLASSIC_BUTTON_B, B); M(b, WPAD_CLASSIC_BUTTON_Y, ONE); M(b, WPAD_CLASSIC_BUTTON_X, TWO);
            M(b, WPAD_CLASSIC_BUTTON_MINUS, MINUS); M(b, WPAD_CLASSIC_BUTTON_PLUS, PLUS); M(b, WPAD_CLASSIC_BUTTON_HOME, EXIT);
        }
    }
#endif
    if ((k & (K_MINUS | K_PLUS)) == (K_MINUS | K_PLUS)) k |= K_EXIT;
    return k;
}
