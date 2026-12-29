#pragma once
enum { SWAP_OFF, SWAP_AUTO, SWAP_FORCE };
typedef struct {
    int swap; bool fast; int every; bool aa;                   // see opt.c
    int width;                                                 // software GPU: widest picture it draws
    bool gx;                                                   // the Wii's GPU draws the big picture (latte_gx.inc)
    int shade;                                                 // software GPU: 0 every pixel, 1 2x1, 2 2x2 pixels share a shader run
    bool drc, fps, ab, dpad, catchup;
} Options;
extern Options g_opt, g_opt_all;                               // for this title; for titles without settings
extern bool g_store_usb, g_swap_sd;                            // what the menu shows; where the swap file is looked for first
extern u32 g_font_skips;
void opt_load(const char *root);
void opt_save_menu(void);
bool opt_title(const char *title);                             // g_opt for one title; true if it has settings of its own
void opt_save_title(const char *title);
void opt_patch(u32 *setsize, u32 *close);
