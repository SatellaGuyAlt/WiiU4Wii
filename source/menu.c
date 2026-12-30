// The menu: a text screen laid out like the one of nullDC4Wii (MIT licence,
// (c) BenoitAdam94, https://github.com/BenoitAdam94/nullDC4Wii).
// Titles -> options -> controls -> start.
#include "cafe.h"
#include <fat.h>
#include <dirent.h>
#include <sys/stat.h>
#include <ogc/cache.h>
#ifdef ARMBOOT
#include "starlet_io.h"
#endif
#include "menu.h"
#include "opt.h"

#define NAME "WiiU4Wii"
#define VERSION "0.002"
VmExtent g_ext[256] ATTRIBUTE_ALIGN(32); int g_next, g_swapdev; u32 g_ram;

// ---- the text screen ------------------------------------------------------
// 77 x 28 characters at (20,20). The bytes 1-7 in a text choose the colour of what follows.
#define COLS 77
#define ROWS 28
#define GREEN  "\2"
#define RED    "\3"
#define YELLOW "\4"
#define CYAN   "\5"
#define OCHRE  "\6"
#define WHITE  "\7"
#define B_A(s) GREEN s WHITE
#define B_B(s) RED s WHITE
#define B_(s)  YELLOW s WHITE
#ifdef ARMBOOT                                         // GameCube pad only
#define N_1 "Y"
#define N_2 "X"
#define N_M "L"
#define N_P "R"
#define N_QUIT "Start + Z"
#else
#define N_1 "1"
#define N_2 "2"
#define N_M "(-)"
#define N_P "(+)"
#define N_QUIT "HOME"
#endif
static const u32 COLOUR[8] = { 0, 0, 0x55ff55ff, 0xff5555ff, 0xffff55ff, 0x55ffffff, 0xaaaa00ff, 0xffffffff };
static char s_ch[ROWS][COLS + 1]; static u8 s_col[ROWS][COLS]; static int s_x, s_y, s_c;
static void clear(void) { memset(s_ch, 0, sizeof s_ch); s_x = s_y = 0; s_c = 7; }
static void at(int row) { s_y = row; s_x = 0; s_c = 7; }
static void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *f, ...) {
    char b[256]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    for (const char *p = b; *p; p++) {
        if (*p == '\n') { s_y++; s_x = 0; continue; }
        if (*p < 8) { s_c = *p; continue; }
        if (s_y < ROWS && s_x < COLS) { while (s_x && !s_ch[s_y][s_x - 1]) s_x--; s_ch[s_y][s_x] = *p; s_col[s_y][s_x++] = s_c; }
    }
}
static void show(void) {
    gfx_begin2d(640, 480); gfx_quad(0, 0, 640, 480, 0x000000ff);
    for (int y = 0; y < ROWS; y++) for (int x = 0, e; s_ch[y][x]; x = e) {      // one text per colour
        for (e = x; s_ch[y][e] && s_col[y][e] == s_col[y][x]; ) e++;
        char t = s_ch[y][e]; s_ch[y][e] = 0; gfx_text(20 + x * 8, 20 + y * 16, 8, 16, COLOUR[s_col[y][x]], s_ch[y] + x); s_ch[y][e] = t;
    }
    video_present(true);
}
static u32 s_held = ~0u;
static u32 pressed(void) {                             // up and down repeat while held
    static u32 rep; u32 k = input_menu(), d = k & ~s_held;
    if (g_quit) k |= K_EXIT, d |= K_EXIT;
    if (d || !(k & (K_UP | K_DOWN))) rep = 0; else if (++rep > 24 && rep % 5 == 0) d = k & (K_UP | K_DOWN);
    s_held = k; return d;
}
static void released(void) {                           // what is still held must not count on the next screen, nor what left the last title
    for (int up = 0, n = 0; up < 3 && n < 600; n++) { Pad p; g_quit = false; input_read(&p); up = input_menu() || g_quit ? 0 : up + 1; VIDEO_WaitVSync(); }
    g_quit = false; s_held = ~0u;
}
void menu_say(const char *title, const char *msg) { clear(); say("\n" CYAN NAME WHITE " - " VERSION "\n\n    %.70s\n\n%s\n", title, msg); show(); }

// ---- titles ---------------------------------------------------------------
#define MAXT 64
static struct { char path[256], name[72]; } s_list[MAXT];
static int s_n; static bool s_sd, s_usb;
static void plain(char *d, u32 n, const char *s) {     // the font has no UTF-8
    static const char L[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy"; u32 k = 0;
    for (; *s && k < n - 1; s++) {
        u8 c = *s;
        if (c < 0x80) { if (c < 32) c = ' '; if (c != ' ' || (k && d[k - 1] != ' ')) d[k++] = c; }
        else if (c == 0xc3 && (s[1] & 0xc0) == 0x80) d[k++] = L[*++s & 63];
        else while ((s[1] & 0xc0) == 0x80) s++;        // (tm) and the like
    }
    d[k] = 0;
}
static void scan(const char *dir, int depth) {
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return;
    while ((e = readdir(d)) && s_n < MAXT) {
        if (e->d_name[0] == '.') continue;
        char p[256]; struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p || stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 2) scan(p, depth + 1); continue; }
        const char *x = strrchr(p, '.');
        if (!x || (strcasecmp(x, ".wuhb") && strcasecmp(x, ".rpx"))) continue;
        Title t;
        if (!title_open(&t, p)) continue;
        strcpy(s_list[s_n].path, p); plain(s_list[s_n++].name, sizeof s_list->name, t.title);
        title_close(&t);
    }
    closedir(d);
}
static const char *dir(void) { return g_store_usb ? "usb:/wiiu/apps" : "sd:/wiiu/apps"; }
static int by_name(const void *a, const void *b) { return strcasecmp((const char *)a + 256, (const char *)b + 256); }
static void rescan(void) { s_n = 0; scan(dir(), 0); qsort(s_list, s_n, sizeof *s_list, by_name); LOG("%d titles in %s", s_n, dir()); }

// ---- the swap file ----------------------------------------------------------
#ifdef ARMBOOT
static u32 swap_mb(void) { u32 n = 0; for (int i = 0; i < g_next; i++) n += g_ext[i].count; return n >> 11; }
#endif
static void swap_find(void) {
#ifdef ARMBOOT
    for (int k = 0; k < 2; k++) {
        g_swapdev = k ^ !g_swap_sd; DCInvalidateRange(g_ext, sizeof g_ext);
        g_next = mail_call(NULL, MB_MAP, g_swapdev, 0, 256, MEM_VIRTUAL_TO_PHYSICAL(g_ext)); DCInvalidateRange(g_ext, sizeof g_ext);
        if (g_next > 0) return;
    }
#endif
    g_next = 0;
}
#ifdef ARMBOOT
static const int SIZES[] = { 80, 160, 512, 1024, 1536 };
static bool swap_make(bool usb, u32 mb) {              // reserves the space, contents do not matter
    char p[24]; snprintf(p, sizeof p, "%s:/wiiu", usb ? "usb" : "sd"); mkdir(p, 0777); strcat(p, "/swap.bin"); remove(p);
    FILE *f = fopen(p, "wb"); if (!f) return false;
    bool ok = !fseek(f, (mb << 20) - 1, SEEK_SET) && fputc(0, f) != EOF; ok = !fclose(f) && ok;
    if (!ok) remove(p);
    return ok;
}
static bool swap_there(bool usb) { struct stat st; return !stat(usb ? "usb:/wiiu/swap.bin" : "sd:/wiiu/swap.bin", &st); }
#endif
static void swap_state(char *b, u32 n) {
#ifdef ARMBOOT
    if (g_next) snprintf(b, n, "%u MB on %s", (unsigned)swap_mb(), g_swapdev ? "USB" : "SD CARD"); else snprintf(b, n, "NONE  (make it in the title list: " N_1 ")");
#else
    snprintf(b, n, "ONLY IN THE BOOTMII VERSION");
#endif
}

// ---- rows with a value --------------------------------------------------------
static int s_sel;
static void cursor(int row) { say("%s ", row == s_sel ? OCHRE ">" : WHITE " "); }
static void value(int row, const char *label, const char *val, const char *hint) { cursor(row); say("%-15s: [< %-18s>] %s\n", label, val, hint); }
static int turn(int i, int n, int by) { return (i + n + by) % n; }
static int find(const int *t, int n, int v) { for (int i = 0; i < n; i++) if (t[i] == v) return i; return 0; }
static void footer(const char *s) { at(ROWS - 1); say("%s", s); }

enum { BACK, NEXT, LEAVE };
#ifdef ARMBOOT
static void swap_screen(void) {                        // device, size, make
    s_sel = 0; int size = 3; bool usb = s_usb && !(s_sd && g_swap_sd); const char *msg = ""; released();
    for (;;) {
        char st[64], v[24]; swap_state(st, sizeof st);
        clear(); cursor(0); say("MAKE SWAP FILE\n" WHITE "    /wiiu/swap.bin on the disk below\n    * In use now: %s\n\n    " CYAN "-- SWAP FILE --" WHITE "\n\n", g_next ? st : "NONE");
        value(1, "DISK", usb ? "USB" : "SD CARD", "USB is usually faster");
        snprintf(v, sizeof v, "%d MB", SIZES[size]); value(2, "SIZE", v, "games need 1024, homebrew 160");
        say(WHITE "\n    A Wii has 88 MB of memory, a Wii U has 2048 MB. What does not fit is\n    compressed, and what still does not fit goes to this file.\n    Retail games need it, most homebrew does not.\n\n");
        if (swap_there(usb)) say("    " RED "There is a swap file on this disk: it will be replaced." WHITE "\n");
        say("\n    %s\n", msg);
        footer(B_A("A") ": Make | " B_B("B") ": Back"); show();
        u32 k = pressed();
        if (k & (K_B | K_EXIT)) return;
        if (k & K_UP) s_sel = turn(s_sel, 3, -1); if (k & K_DOWN) s_sel = turn(s_sel, 3, 1);
        if (k & (K_LEFT | K_RIGHT)) {
            if (s_sel == 1 && s_sd && s_usb) usb = !usb;
            if (s_sel == 2) size = turn(size, 5, k & K_LEFT ? -1 : 1);
        }
        if ((k & K_A) && s_sel == 0) {
            menu_say("Swap file", "Making the swap file. 1024 MB can take some minutes, please wait ...");
            bool ok = swap_make(usb, SIZES[size]); fatUnmount(usb ? "usb:" : "sd:"); fatMount(usb ? "usb" : "sd", usb ? &g_disk_usb : &g_disk_sd, 0, FAT_CACHE);   // on the disk before it is looked up
            g_swap_sd = !usb; swap_find(); if (ok) { opt_save_menu(); if (g_next <= 0) ok = false; }
            msg = ok ? GREEN "Done." WHITE : RED "ERROR:" WHITE " no room for it, or the disk cannot be written."; released();
        }
    }
}
#endif

// ---- options of one title ---------------------------------------------------------
static const char *const PAGE[] = { "GENERAL", "GRAPHICS", "MEMORY", "CORE" };
#define NPAGE 4
#ifdef SOFTDRAW
#define SOFT 1
#else
#define SOFT 0
#endif
static const int NROW[NPAGE] = { 2, 2 + 3 * SOFT, 1, 2 };
static int s_page;                                    // kept when B on the controls screen comes back here
static const int EVERY[] = { 0, 1, 2, 5, 10, 30, 60, 300 }, WIDTH[] = { 432, 320, 216 };
static const char *const SWAP[] = { "OFF", "AUTO", "FORCE (FOR TESTS)" }, *const ONOFF[] = { "OFF", "ON" };
static int options(const char *name, bool own) {
    s_sel = 0; released();
    for (;;) {
        char b[64]; clear();
        cursor(0); say("LAUNCH GAME\n" WHITE "    %.60s\n    %s\n\n    " CYAN "-- %s (PAGE %d/%d) --" WHITE "\n\n", name, own ? "* Saved settings applied" : "(no saved settings for this title)", PAGE[s_page], s_page + 1, NPAGE);
        switch (s_page) {
        case 0:
            value(1, "SCREEN", g_opt.drc ? "WII U GAMEPAD" : "TV", "which picture is shown");
            value(2, "SHOW FPS", ONOFF[g_opt.fps], "frames of the title per second");
            say(WHITE "\n    VIDEO          : %s, 640x480, not widened\n", g_prog ? "480p" : "480i");
            break;
        case 1:
#ifdef SOFTDRAW
            value(1, "3D DRAWING", g_opt.gx ? "WII GPU (FASTER)" : "SOFTWARE", "SOFTWARE if a title looks wrong");
#endif
            snprintf(b, sizeof b, !g_opt.every ? "AUTO" : g_opt.every == 1 ? "EVERY FRAME" : "1 FRAME IN %d", g_opt.every); value(1 + SOFT, "DRAW", b, "the game runs on in between");
            value(2 + SOFT, "RESOLUTION", g_opt.width >= 432 ? "427x240 (BEST)" : g_opt.width >= 320 ? "320x180" : "213x120 (FASTEST)", "of shadows and reflections");
#ifdef SOFTDRAW
            value(4, "SHADING", g_opt.shade == 0 ? "EVERY PIXEL (BEST)" : g_opt.shade == 1 ? "2x1 (FASTER)" : "2x2 (FASTEST)", "3D surfaces only, edges stay");
            value(5, "EDGE SMOOTHING", ONOFF[g_opt.aa], "the game's own FXAA, slow");
#endif
            say(WHITE "\n    Only for titles with shaders (retail games).\n");
            break;
        case 2:
            value(1, "SWAP", SWAP[g_opt.swap], "AUTO: what does not fit in RAM");
            swap_state(b, sizeof b); say(WHITE "\n    SWAP FILE      : %s\n", b);
            say("    FREE MEMORY    : %u MB before the title is loaded\n", (unsigned)(g_ram >> 20));
            break;
        case 3:
            value(1, "SPEED-UPS", ONOFF[g_opt.fast], "OFF if a title looks wrong");
            value(2, "CATCH UP", ONOFF[g_opt.catchup], "do not wait for the TV when late");
            say(WHITE "\n    CPU            : runs natively, 3 cores share the one of the Wii\n    SYSTEM         : replaced by our own (OS, GX2, AX, VPAD, FS)\n    SPEED-UPS      : shaders become PowerPC code, fonts and textures are kept\n");
            break;
        }
        footer(B_(N_1) ": Previous | " B_(N_2) ": Next | " B_B("B") ": Back | " NAME " " VERSION); show();
        u32 k = pressed(); int n = NROW[s_page] + 1;
        if (k & K_EXIT) return LEAVE; if (k & K_B) return BACK;
        if (k & (K_ONE | K_MINUS)) { s_page = turn(s_page, NPAGE, -1); s_sel = 0; }
        if (k & (K_TWO | K_PLUS)) { s_page = turn(s_page, NPAGE, 1); s_sel = 0; }
        if (k & K_UP) s_sel = turn(s_sel, n, -1); if (k & K_DOWN) s_sel = turn(s_sel, n, 1);
        if ((k & K_A) && !s_sel) return NEXT;
        if (!(k & (K_LEFT | K_RIGHT)) || !s_sel) continue;
        int by = k & K_LEFT ? -1 : 1;
        switch (s_page * 10 + s_sel + (s_page == 1 && !SOFT)) {
        case 1: g_opt.drc = !g_opt.drc; break;
        case 2: g_opt.fps = !g_opt.fps; break;
#ifdef SOFTDRAW
        case 11: g_opt.gx = !g_opt.gx; break;
        case 14: g_opt.shade = turn(g_opt.shade, 3, by); break;
        case 15: g_opt.aa = !g_opt.aa; break;
#endif
        case 12: g_opt.every = EVERY[turn(find(EVERY, 8, g_opt.every), 8, by)]; break;
        case 13: g_opt.width = WIDTH[turn(find(WIDTH, 3, g_opt.width), 3, by)]; break;
        case 21: g_opt.swap = turn(g_opt.swap, 3, by); break;
        case 31: g_opt.fast = !g_opt.fast; break;
        case 32: g_opt.catchup = !g_opt.catchup; break;
        }
    }
}
static int controls(const char *name) {
    s_sel = 0; released();
    for (;;) {
        clear(); cursor(0); say("LAUNCH GAME      (" B_A("A") "%s: Launch | " B_B("B") "%s: Back)\n" WHITE "    %.60s\n\n    " CYAN "-- CONTROLS --" WHITE "\n\n", s_sel ? "" : OCHRE, s_sel ? "" : OCHRE, name);
        value(1, "BUTTONS", g_opt.ab ? "A/B X/Y SWAPPED" : "STANDARD", "swapped: A acts as B, X as Y");
        value(2, "D-PAD", g_opt.dpad ? "ALSO LEFT STICK" : "STANDARD", "if a title only reads the stick");
        say(WHITE "\n    " CYAN "%-20s %-20s" WHITE "\n", "WII U GAMEPAD", "GAMECUBE PAD");
        static const char *const M[][2] = { { "A B X Y", "A B X Y" }, { "D-pad, left stick", "D-pad, stick" }, { "Right stick", "C-stick" }, { "ZL ZR (L R)", "L R (with Z held)" }, { "+", "Start" }, { "Swap TV / GamePad", "Z" }, { "Leave the title", "Start + Z" } };
#ifdef ARMBOOT
        for (int i = 0; i < 7; i++) say("    %-20s %s\n", M[i][0], M[i][1]);
        say("\n    Wii Remotes need the IOS version (Homebrew Channel).\n");
#else
        static const char *const R[] = { "2 1 A -", "D-pad", "-", "-", "+", "2 with a Nunchuk", "HOME" };
        s_y--; s_x = 45; memset(s_ch[s_y] + 4, ' ', 41); s_x = 4; say(CYAN "%-20s %-20s %s" WHITE "\n", "WII U GAMEPAD", "GAMECUBE PAD", "WII REMOTE, SIDEWAYS");
        for (int i = 0; i < 7; i++) say("    %-20s %-20s %s\n", M[i][0], M[i][1], R[i]);
        say("\n    Nunchuk and Classic Controller work too.\n    TOUCH SCREEN: point the Wii Remote and hold B.\n");
#endif
        footer("INGAME: Press " B_(N_QUIT) " to leave the title"); show();
        u32 k = pressed();
        if (k & K_EXIT) return LEAVE; if (k & K_B) return BACK;
        if (k & K_UP) s_sel = turn(s_sel, 3, -1); if (k & K_DOWN) s_sel = turn(s_sel, 3, 1);
        if ((k & K_A) && !s_sel) return NEXT;
        if (k & (K_LEFT | K_RIGHT)) { if (s_sel == 1) g_opt.ab = !g_opt.ab; if (s_sel == 2) g_opt.dpad = !g_opt.dpad; }
    }
}

// ---- the list ------------------------------------------------------------------------
#define FOOT 8
#define PER (ROWS - 5 - FOOT - 1)
void menu_init(bool sd, bool usb) {
    s_sd = sd; s_usb = usb; swap_find();
    if (g_store_usb ? !usb : !sd) g_store_usb = usb;
    rescan();
    if (!s_n && sd && usb) { g_store_usb = !g_store_usb; rescan(); if (!s_n) { g_store_usb = !g_store_usb; } }   // start where the titles are
}
bool menu_run(char *path, u32 size) {
    int sel = 0; released();
    for (;;) {
        int pages = s_n ? (s_n + PER - 1) / PER : 1, page = sel / PER;
        clear(); say("\n" CYAN NAME WHITE " - " VERSION "   Current directory: %s\nSelect a Wii U title: (WUHB/RPX/game folders work)\n\n", s_sd || s_usb ? dir() : "none");
        for (int i = page * PER; i < s_n && i < (page + 1) * PER; i++) say("%s %s\n" WHITE, i == sel ? OCHRE ">" : " ", s_list[i].name);
        if (!s_n) say("  No titles found. Copy them to %s\n", s_sd || s_usb ? dir() : "/wiiu/apps on an SD card.");
        at(ROWS - FOOT);
        say("--- Page %02d/%02d ---  " B_(N_M) ": Prev page | " B_(N_P) ": Next page\n\n", page + 1, pages);
        char b[64]; swap_state(b, sizeof b);
        say("Runs Wii U games and homebrew on your Wii\n");
#ifdef ARMBOOT
        say("Swap file: %s%s\n", g_next ? b : "none", !g_next ? "  (retail games need one of 1024 MB)" : swap_mb() < 1000 ? "  (too small for retail games: 1024 MB)" : "");
#else
        say("Swap file: only in the BootMii version, which retail games need\n");
#endif
        say("\nStorage: %s\n", !g_store_usb ? "[SD CARD]  (" N_2 ": Switch to USB)" : "[USB]      (" N_2 ": Switch to SD)");
#ifdef ARMBOOT
        say(B_A("A") ": Select | " B_(N_1) ": Swap file | " B_(N_M " + " N_P) ": Exit\n");
#else
        say(B_A("A") ": Select | " B_(N_M " + " N_P) ": Exit\n");
#endif
        say("INGAME: Press " B_(N_QUIT) " to leave the title"); show();
        u32 k = pressed();
        if (k & K_EXIT) return false;
#ifdef ARMBOOT
        if (k & K_ONE) { swap_screen(); released(); continue; }
#endif
        if (k & K_TWO) {
            if (g_store_usb ? s_sd : s_usb) { menu_say(g_store_usb ? "Switching to the SD card ..." : "Switching to USB ...", ""); g_store_usb = !g_store_usb; rescan(); sel = 0; opt_save_menu(); }
            else { menu_say("Storage", g_store_usb ? RED "ERROR:" WHITE " No SD card mounted." : RED "ERROR:" WHITE " Could not mount USB device."); for (int i = 0; i < 90; i++) VIDEO_WaitVSync(); }
            released(); continue;
        }
        if (!s_n) continue;
        if ((k & K_UP) && sel) sel--;
        if ((k & K_DOWN) && sel < s_n - 1) sel++;
        if ((k & (K_LEFT | K_MINUS)) && page) sel = (page - 1) * PER;
        if ((k & (K_RIGHT | K_PLUS)) && page < pages - 1) sel = (page + 1) * PER;
        if (!(k & K_A)) continue;
        const char *name = s_list[sel].name; bool own = opt_title(name); s_page = 0; int r;
        while ((r = options(name, own)) == NEXT && (r = controls(name)) == BACK) ;
        if (r == LEAVE) return false;
        if (r == BACK) { released(); continue; }
        opt_save_title(name); released(); snprintf(path, size, "%s", s_list[sel].path); return true;
    }
}
