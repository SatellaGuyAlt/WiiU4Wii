// Host video: framebuffers, 2D helpers and the built-in font.
#include "cafe.h"
#include "opt.h"
#include <malloc.h>
#include <ogc/cache.h>

GXRModeObj *g_rmode;
bool g_show_drc, g_quit, g_prog; u32 g_frames; bool g_in_menu = true;
static void *s_xfb[2], *s_fifo;
static int s_cur;
static u8 s_font[128 * 256 / 2] ATTRIBUTE_ALIGN(32);          // I4, 16x16 glyphs of 8x16
extern unsigned char console_font_8x16[];

void video_init(void) {
    VIDEO_Init();
    // 480p with a component cable, else 480i; also on PAL consoles, which would start in 576i.
    // 640 pixels stay 640 of the 720 of a TV line: no widening.
    u32 tv = VIDEO_GetCurrentTvMode(); g_prog = VIDEO_HaveComponentCable();
    static GXRModeObj mode; g_rmode = &mode;
    mode = tv == VI_PAL || tv == VI_EURGB60 ? (g_prog ? TVEurgb60Hz480Prog : TVEurgb60Hz480IntDf) : tv == VI_MPAL ? (g_prog ? TVMpal480Prog : TVMpal480IntDf) : (g_prog ? TVNtsc480Prog : TVNtsc480IntDf);
    mode.viWidth = 640; mode.viXOrigin = 40;
    s_xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(g_rmode)); s_xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(g_rmode));
    for (int i = 0; i < 2; i++) VIDEO_ClearFrameBuffer(g_rmode, s_xfb[i], COLOR_BLACK);
    VIDEO_Configure(g_rmode); VIDEO_SetNextFramebuffer(s_xfb[0]); VIDEO_SetBlack(false); VIDEO_Flush(); VIDEO_WaitVSync();
    s_fifo = memalign(32, 256 * 1024); memset(s_fifo, 0, 256 * 1024);
    GX_Init(s_fifo, 256 * 1024);
    GX_SetCopyClear((GXColor){ 0, 0, 0, 255 }, GX_MAX_Z24);
    GX_SetDispCopyYScale(GX_GetYScaleFactor(g_rmode->efbHeight, g_rmode->xfbHeight));
    GX_SetDispCopySrc(0, 0, g_rmode->fbWidth, g_rmode->efbHeight);
    GX_SetDispCopyDst(g_rmode->fbWidth, g_rmode->xfbHeight);
    GX_SetCopyFilter(g_rmode->aa, g_rmode->sample_pattern, GX_TRUE, g_rmode->vfilter);
    GX_SetFieldMode(g_rmode->field_rendering, ((g_rmode->viHeight == 2 * g_rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE); GX_SetDispCopyGamma(GX_GM_1_0);
    GX_CopyDisp(s_xfb[1], GX_TRUE); GX_DrawDone();
    for (int c = 0; c < 256; c++) for (int y = 0; y < 16; y++) for (int x = 0; x < 8; x++) {
        if (!(console_font_8x16[c * 16 + y] & (0x80 >> x))) continue;
        int px = (c & 15) * 8 + x, py = (c >> 4) * 16 + y;
        s_font[(py / 8) * (128 / 8) * 32 + (px / 8) * 32 + (py & 7) * 4 + (px & 7) / 2] |= px & 1 ? 0x0f : 0xf0;
    }
    DCFlushRange(s_font, sizeof s_font);
}
static void fps(void) {                                     // frames of the title, drawn or not
    static u64 t0; static u32 n0; static char s[24] = "FPS --"; u64 t = PPCGetTickCount(); u32 ms = PPCTicksToMs(t - t0);
    if (!t0) { t0 = t; n0 = g_frames; }
    else if (ms >= 1000) { u32 f = (g_frames - n0) * 100000ull / ms; snprintf(s, sizeof s, "FPS %u.%02u", (unsigned)f / 100, (unsigned)f % 100); t0 = t; n0 = g_frames; }
    gfx_begin2d(640, 480); gfx_quad(16, 18, 92, 20, 0x000000ff); gfx_text(20, 20, 8, 16, 0xffff00ff, s);
}
void video_copy(void) {                                     // the frame buffer as it is now will be the next picture
    if (g_opt.fps && !g_in_menu) fps();
    GX_DrawDone(); GX_CopyDisp(s_xfb[s_cur ^ 1], GX_FALSE); GX_DrawDone();
}
void video_present(bool vsync) { video_copy(); video_flip(vsync); }
void video_flip(bool vsync) {
    g_frames++; s_cur ^= 1;
    VIDEO_SetNextFramebuffer(s_xfb[s_cur]); VIDEO_Flush();
    static u64 last; u64 now = PPCGetTickCount(); if (vsync && now - last < PPCMsToTicks(34)) VIDEO_WaitVSync(); last = now;       // a slow picture has nothing to wait for
}
static void vtx(bool tex) {
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT7, GX_VA_POS, GX_POS_XY, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT7, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    if (tex) { GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT); GX_SetVtxAttrFmt(GX_VTXFMT7, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0); }
    GX_SetNumTexGens(tex ? 1 : 0);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetTevOp(GX_TEVSTAGE0, tex ? GX_MODULATE : GX_PASSCLR);
    GX_SetTevOrder(GX_TEVSTAGE0, tex ? GX_TEXCOORD0 : GX_TEXCOORDNULL, tex ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
}
void gfx_begin2d(float w, float h) {
    Mtx44 p; Mtx m;
    GX_SetViewport(0, 0, g_rmode->fbWidth, g_rmode->efbHeight, 0, 1);
    GX_SetScissor(0, 0, g_rmode->fbWidth, g_rmode->efbHeight);
    guOrtho(p, 0, h, 0, w, 0, 1); GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC);
    guMtxIdentity(m); GX_LoadPosMtxImm(m, GX_PNMTX0); GX_SetCurrentMtx(GX_PNMTX0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE); GX_SetCullMode(GX_CULL_NONE);
    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetNumChans(1); GX_SetNumTevStages(1); GX_SetNumIndStages(0);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetColorUpdate(GX_TRUE); GX_SetAlphaUpdate(GX_TRUE);
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
}
static void quad(float x, float y, float w, float h, u32 c, bool t, float u0, float v0, float u1, float v1) {
    GX_Position2f32(x, y); GX_Color1u32(c); if (t) GX_TexCoord2f32(u0, v0);
    GX_Position2f32(x + w, y); GX_Color1u32(c); if (t) GX_TexCoord2f32(u1, v0);
    GX_Position2f32(x + w, y + h); GX_Color1u32(c); if (t) GX_TexCoord2f32(u1, v1);
    GX_Position2f32(x, y + h); GX_Color1u32(c); if (t) GX_TexCoord2f32(u0, v1);
}
void gfx_quad(float x, float y, float w, float h, u32 c) {
    vtx(false); GX_Begin(GX_QUADS, GX_VTXFMT7, 4); quad(x, y, w, h, c, false, 0, 0, 0, 0); GX_End();
}
void gfx_tex2d(void *tex, u16 w, u16 h, u8 fmt, float dw, float dh) {
    GXTexObj o; GX_InitTexObj(&o, tex, w, h, fmt, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&o, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_InvalidateTexAll(); GX_LoadTexObj(&o, GX_TEXMAP0);
    vtx(true); GX_Begin(GX_QUADS, GX_VTXFMT7, 4); quad(0, 0, dw, dh, 0xffffffff, true, 0, 0, 1, 1); GX_End();
}
void gfx_text(float x, float y, float cw, float ch, u32 rgba, const char *s) {
    int n = 0; for (const char *p = s; *p; p++) n += *p != ' ' && *p != '\n';
    if (!n) return;
    GXTexObj o; GX_InitTexObj(&o, s_font, 128, 256, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&o, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_LoadTexObj(&o, GX_TEXMAP0);
    vtx(true); GX_Begin(GX_QUADS, GX_VTXFMT7, n * 4);
    for (float cx = x; *s; s++) {
        u8 c = *s;
        if (c == '\n') { cx = x; y += ch; continue; }
        if (c != ' ') quad(cx, y, cw, ch, rgba, true, (c & 15) / 16.0f, (c >> 4) / 16.0f, ((c & 15) + 1) / 16.0f, ((c >> 4) + 1) / 16.0f);
        cx += cw;
    }
    GX_End();
}
