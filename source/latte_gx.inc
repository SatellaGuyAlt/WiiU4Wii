// The Wii's GPU draws the big picture. It cannot run the title's pixel shaders, so
// these run once per corner of a triangle instead of once per pixel: with the texture
// that matters most read as black, then as white. That gives picture = M * texture + A
// for each corner, which GX can do, with real filtering and depth, at 640x480.
// Small targets (shadows, lighting maps, text) are still drawn by the code above.

// ---- pictures of 1280x720 that live in the frame buffer, one at a time ----
typedef struct { const u8 *key; u16 w, h; u32 ver, pulled, used; void *save; u32 clr; bool saved, read, skip, pend, layer, empty; } Big;      // layer: cleared to see-through (the frame buffer keeps no alpha); empty: nothing drawn on it since
// pend: cleared to clr, but not in the frame buffer yet; read: someone looked at the saved copy; skip: nobody did last time, so do not make one
static Big s_big[6]; static Big *s_own, *s_same;               // what the frame buffer holds; another one with the same content
static const u8 *s_edb; static struct { const u8 *key; float z; bool todo; } s_zc[4]; static u32 s_gver, s_gdraws, s_gverts, s_gtris, s_gbad; static u64 s_gtex, s_gpull;
static bool big_ok(const Surf *s) { return g_opt.gx && s->img && s->w >= 960 && s->h >= 540 && s->w * 9 == s->h * 16; }
static Big *big_find(const void *k) { for (int i = 0; i < 6; i++) if (k && s_big[i].key == k) return &s_big[i]; return NULL; }
typedef struct { const u8 *img; u32 ver, map, used, size; u16 w, h, gw, gh, z; u8 fmt, mips, sfmt; bool stale, check, aonly; float lo[4], hi[4]; u32 sum; void *gx; } GTex;
#define NGT 192
static GTex s_gt[NGT]; static u32 s_gsync;                     // textures used after this stamp may still be waited for by the GPU
static void *s_gheap;                                          // memory of its own
static void gt_drop(GTex *t) { if (t->used > s_gsync) { GX_DrawDone(); s_gsync = s_skipd; } xheap_free(s_gheap, t->gx); memset(t, 0, sizeof *t); }
static bool gt_oldest(void) { GTex *o = NULL; for (int i = 0; i < NGT; i++) if (s_gt[i].gx && (!o || s_gt[i].used < o->used)) o = &s_gt[i]; if (!o) return false; gt_drop(o); return true; }
static void *g_room(u32 n) { if (!s_gheap && g_gpu.size) s_gheap = xheap_create(g_gpu.base, g_gpu.size); if (!s_gheap) s_gheap = s_heap; void *p; while (!(p = xheap_alloc(s_gheap, n, 32))) if (s_gheap == s_heap ? !tg_stale(NULL) && !lm_drop(false) && !gt_oldest() && !lm_drop(true) : !gt_oldest()) return NULL; return p; }

static void gx_quad(float x0, float y0, float x1, float y1, u32 c, bool tex) {      // in frame buffer pixels
    Mtx44 p; Mtx m; guOrtho(p, 0, 480, 0, 640, 0, 1); GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC); guMtxIdentity(m); GX_LoadPosMtxImm(m, GX_PNMTX0); GX_SetCurrentMtx(GX_PNMTX0);
    GX_SetViewport(0, 0, 640, 480, 0, 1); GX_SetScissor(0, 0, 640, 480); GX_SetCullMode(GX_CULL_NONE); GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0); GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY); GX_SetAlphaUpdate(GX_TRUE);
    GX_SetNumChans(1); GX_SetNumTevStages(1); GX_SetNumIndStages(0); GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_ClearVtxDesc(); GX_SetVtxDesc(GX_VA_POS, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT); GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_POS, GX_POS_XY, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    if (tex) GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT); GX_SetNumTexGens(tex); GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY); GX_SetTevOp(GX_TEVSTAGE0, tex ? GX_REPLACE : GX_PASSCLR); GX_SetTevOrder(GX_TEVSTAGE0, tex ? GX_TEXCOORD0 : GX_TEXCOORDNULL, tex ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_Begin(GX_QUADS, GX_VTXFMT5, 4);
    GX_Position2f32(x0, y0); GX_Color1u32(c); if (tex) GX_TexCoord2f32(0, 0); GX_Position2f32(x1, y0); GX_Color1u32(c); if (tex) GX_TexCoord2f32(1, 0);
    GX_Position2f32(x1, y1); GX_Color1u32(c); if (tex) GX_TexCoord2f32(1, 1); GX_Position2f32(x0, y1); GX_Color1u32(c); if (tex) GX_TexCoord2f32(0, 1); GX_End();
}
// A clear is only noted down: titles clear helper pictures in the middle of a scene, and
// the scene should not have to leave the frame buffer for that.
static bool big_fill(Big *b) {
    if (!b->pend) return b->saved; if (!b->save && !(b->save = g_room(320 * 240 * 2))) return false; GX_DrawDone(); s_gsync = s_skipd;
    u32 c = (b->clr >> 27) << 11 | (b->clr >> 18 & 63) << 5 | (b->clr >> 11 & 31), *d = b->save; c |= c << 16; for (int i = 0; i < 320 * 240 / 2; i++) d[i] = c;
    DCFlushRange(b->save, 320 * 240 * 2); GX_InvalidateTexAll(); b->pend = false; return b->saved = true;
}
static bool big_keep(Big *b, bool must) {                        // frame buffer -> memory, as a texture of half the size each way
    if (b && b->pend && !big_fill(b)) return false; if (!b || b->saved) { if (b && must) b->read = true; return b != NULL; } if (b->skip && !must) return false; if (!b->save && !(b->save = g_room(320 * 240 * 2))) return false;
    DCInvalidateRange(b->save, 320 * 240 * 2); GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL); GX_SetTexCopySrc(0, 0, 640, 480); GX_SetTexCopyDst(320, 240, GX_TF_RGB565, GX_TRUE); GX_CopyTex(b->save, GX_FALSE); GX_PixModeSync(); GX_InvalidateTexAll();
    GX_SetCopyFilter(g_rmode->aa, g_rmode->sample_pattern, GX_TRUE, g_rmode->vfilter); b->saved = true; b->read = must; return true;
}
static void big_tex(Big *b, u8 wr) { GXTexObj o; GX_InitTexObj(&o, b->save, 320, 240, GX_TF_RGB565, wr, wr, GX_FALSE); GX_LoadTexObj(&o, GX_TEXMAP0); b->read = true; }
static void big_new(Big *b) { if (b->saved && !(b->skip = !b->read)) ; else if (b->skip && b->save) { GX_DrawDone(); xheap_free(s_gheap, b->save); b->save = NULL; } b->saved = b->pend = false; b->ver = ++s_gver; }      // about to change
static void big_show(Big *b) { big_tex(b, GX_CLAMP); GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE); GX_SetColorUpdate(GX_TRUE); gx_quad(0, 0, 640, 480, 0xffffffff, true); }
static Big *big_get(const Surf *s) {
    Big *b = big_find(s->img); if (b) { b->w = s->w; b->h = s->h; b->used = ++s_skipd; return b; }
    for (int i = 0; i < 6; i++) if (&s_big[i] != s_own && &s_big[i] != s_same && (!b || !s_big[i].key || s_big[i].used < b->used)) { b = &s_big[i]; if (!b->key) break; }
    if (b->save) { GX_DrawDone(); xheap_free(s_gheap, b->save); } *b = (Big){ .key = s->img, .w = s->w, .h = s->h, .used = ++s_skipd, .ver = ++s_gver }; return b;
}
static void big_bind(const Surf *s) {                            // the frame buffer becomes this picture, about to be drawn on
    Big *b = big_get(s);
    if (b == s_own) { if (s_same) { big_keep(s_same, false); s_same = NULL; } }
    else if (b == s_same) { big_keep(s_own, false); s_own = b; s_same = NULL; }
    else { if (s_own) big_keep(s_own, false); if (s_same) big_keep(s_same, false); s_same = NULL; s_own = b; if (b->saved) big_show(b); else { if (!b->pend) b->skip = false; GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE); GX_SetColorUpdate(GX_TRUE); gx_quad(0, 0, 640, 480, b->pend ? b->clr : 0x000000ff, false); } }      // skip: it was needed after all
    big_new(b); b->empty = false;
}
static void big_depth(const u8 *k) {
    int i = 0; while (i < 3 && s_zc[i].key != k) i++; if (s_zc[i].key != k) i = 3; bool todo = s_zc[i].key == k && s_zc[i].todo; if (s_edb == k && !todo) return;
    float z = todo ? s_zc[i].z : 1; if (todo) s_zc[i].todo = false; s_edb = k;
    GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE); GX_SetColorUpdate(GX_FALSE);
    Mtx m; guMtxIdentity(m); m[2][3] = -z; gx_quad(0, 0, 0, 0, 0, false); GX_LoadPosMtxImm(m, GX_PNMTX0);
    GX_Begin(GX_QUADS, GX_VTXFMT5, 4); GX_Position2f32(0, 0); GX_Color1u32(0); GX_Position2f32(640, 0); GX_Color1u32(0); GX_Position2f32(640, 480); GX_Color1u32(0); GX_Position2f32(0, 480); GX_Color1u32(0); GX_End();
}
static void big_zclear(const u8 *k, float z) { TRACE("ZCLEAR %p %f (edb %p)\n", k, z, s_edb); int i = 0; while (i < 4 && s_zc[i].key != k) i++; if (i == 4) { for (i = 0; i < 3 && s_zc[i].key; i++); if (i == 3) i = s_skipd & 3; } s_zc[i].key = k; s_zc[i].z = z; s_zc[i].todo = true; }
static void big_clear(const Surf *s, const float *c) { TRACE("CLEAR %p %.2f %.2f %.2f\n", s->img, c[0], c[1], c[2]);
    Big *b = big_get(s); u32 v = 0; for (int i = 0; i < 4; i++) v = v << 8 | (i < 3 && s->flags & 4 ? s_enc[c[i] <= 0 ? 0 : c[i] >= 1 ? 1024 : (int)(c[i] * 1024)] : clamp255(c[i]));
    if (!s_own || (b == s_own && !s_same)) { s_own = b; big_new(b); b->layer = b->empty = c[3] <= 0; GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE); GX_SetColorUpdate(GX_TRUE); gx_quad(0, 0, 640, 480, v, false); return; }
    if (b == s_own) { s_own = s_same; s_same = NULL; } else if (b == s_same) s_same = NULL;
    big_new(b); b->pend = true; b->clr = v; b->layer = b->empty = c[3] <= 0;
}
// The code above wants to read one: it gets a small copy.
static Target *big_pull(const Surf *s) { if (big_find(s->img)) TRACE("PULL %p\n", s->img);
    Big *b = big_find(s->img); if (!b) return NULL; Target *t = find(s->img); if (t && b->pulled == b->ver) return t; u64 t0 = PPCGetTickCount();
    if ((b == s_own || b == s_same) && !big_keep(b, true)) return NULL; if (!big_fill(b)) { b->skip = false; return NULL; } b->read = true; Surf q = *s; q.w = b->w; q.h = b->h; q.fmt = 0x1a; q.flags = 0; if (!(t = target(&q, false))) return NULL; if (!b->saved) return NULL;
    GX_DrawDone(); s_gsync = s_skipd; const u16 *px = b->save; u32 *d = t->px;
    for (u32 y = 0; y < t->sh; y++) { u32 v = (y * 2 + 1) * 240 / (t->sh * 2); const u16 *r = px + (v >> 2) * 320 * 4 + (v & 3) * 4; for (u32 x = 0; x < t->sw; x++) { u32 u = (x * 2 + 1) * 320 / (t->sw * 2), c = r[(u >> 2) * 16 + (u & 3)]; *d++ = (c >> 11) * 255 / 31 << 24 | (c >> 5 & 63) * 255 / 63 << 16 | (c & 31) * 255 / 31 << 8 | 255; } }
    b->pulled = b->ver; s_gpull += PPCGetTickCount() - t0; return t;
}

// ---- textures ---------------------------------------------------------------------
static u32 gt_sum(const Surf *s) { u32 n = s->w * s->h * bits(s->fmt) / 8, h = 1; if (bc(s->fmt)) n /= 16; const u32 *p = (const u32 *)s->img; n /= 4; for (u32 i = 0; i < 16; i++) h = (h << 5 | h >> 27) * 5 + p[n / 16 * i]; return h; }
static u16 rgb5a3(const u8 *c) { return c[3] >= 0xf0 ? 0x8000 | c[0] >> 3 << 10 | c[1] >> 3 << 5 | c[2] >> 3 : c[3] >> 5 << 12 | c[0] >> 4 << 8 | c[1] >> 4 << 4 | c[2] >> 4; }
// One texel, swizzled. z: layer; bits 8..10: the one channel wanted + 1; bit 11: resampled to a power of two, which the GPU needs to repeat it.
#define GZ_POT 0x800
static void gt_px(Tx *t, const Lv *l, u32 sx, u32 sy, u32 z, u8 *r) {
    u8 c[6]; const u8 *q; u32 ch = z >> 8 & 7; z &= 255;
    switch (t->kind) {
    case K_BC: q = tiled(t, l, sx >> 2, sy >> 2); if (z) q += texel_off(t->s, sx >> 2, sy >> 2, z, t->bpp) - (q - l->img); q = bcfetch(q, t->s->fmt, (sx & 3) | (sy & 3) << 2, t->s->flags & 2); break;
    case K_RGBA: q = tiled(t, l, sx, sy); break;
    case K_R8: q = tiled(t, l, sx, sy); c[0] = q[0]; c[1] = c[2] = 0; c[3] = 255; q = c; break;
    case K_RG8: q = tiled(t, l, sx, sy); c[0] = q[0]; c[1] = q[1]; c[2] = 0; c[3] = 255; q = c; break;
    case K_T8: q = (const u8 *)t->t->px + (sy * t->t->sw + sx) * 4; break;
    default: { float f[4]; fetch(t, l, sx, sy, 0, f); for (int k = 0; k < 4; k++) c[k] = clamp255(f[k]); q = c; }
    }
    u8 a[6]; memcpy(a, q, 4); a[4] = 0; a[5] = 255; for (int k = 0; k < 4; k++) r[k] = a[t->m[k]]; if (ch) r[0] = r[1] = r[2] = r[3] = r[ch - 1];
}
static void gt_level(Tx *t, const Lv *l, u8 fmt, u32 gw, u32 gh, u32 step, u8 *o, bool aonly, u32 z) {
    if (fmt == GX_TF_CMPR) {
        for (u32 y = 0; y < gh; y += 8) for (u32 x = 0; x < gw; x += 8) for (int k = 0; k < 4; k++, o += 8) {
            u32 bx = x / 4 + (k & 1), by = y / 4 + (k >> 1); if (bx * 4 >= (u32)l->w) bx = (l->w - 1) / 4; if (by * 4 >= (u32)l->h) by = (l->h - 1) / 4; const u8 *q = tiled(t, l, bx, by);
            o[0] = q[1]; o[1] = q[0]; o[2] = q[3]; o[3] = q[2]; u32 v = *(const u32 *)(q + 4); v = (v & 0x33333333) << 2 | (v >> 2 & 0x33333333); *(u32 *)(o + 4) = (v & 0x0f0f0f0f) << 4 | (v >> 4 & 0x0f0f0f0f); }
        return;
    }
    u32 bw = fmt == GX_TF_I8 || fmt == GX_TF_I4 ? 8 : 4, th = fmt == GX_TF_I4 ? 8 : 4;
    for (u32 y = 0; y < gh; y += th) for (u32 x = 0; x < gw; x += bw) for (u32 j = 0; j < th; j++) for (u32 i = 0; i < bw; i++) {
        u8 r[4];
        if (z & GZ_POT) {                                       // between the four nearest, going round at the edges
            u32 fx = ((x + i) * 2 + 1) * l->w * 128 / gw + l->w * 256 - 128, fy = ((y + j) * 2 + 1) * l->h * 128 / gh + l->h * 256 - 128, x0 = (fx >> 8) % l->w, y0 = (fy >> 8) % l->h, x1 = (x0 + 1) % l->w, y1 = (y0 + 1) % l->h; fx &= 255; fy &= 255; u8 n[4][4];
            gt_px(t, l, x0, y0, z, n[0]); gt_px(t, l, x1, y0, z, n[1]); gt_px(t, l, x0, y1, z, n[2]); gt_px(t, l, x1, y1, z, n[3]);
            for (int k = 0; k < 4; k++) r[k] = ((n[0][k] * (256 - fx) + n[1][k] * fx) * (256 - fy) + (n[2][k] * (256 - fx) + n[3][k] * fx) * fy + 32768) >> 16;
        } else {
            u32 sx = (x + i) * step, sy = (y + j) * step; if (sx >= (u32)l->w) sx = l->w - 1; if (sy >= (u32)l->h) sy = l->h - 1;
            if (step == 2 && aonly && t->kind == K_BC) { const u8 *q = tiled(t, l, sx >> 2, sy >> 2); if (z) q += texel_off(t->s, sx >> 2, sy >> 2, z & 255, t->bpp) - (q - l->img); q = bcfetch(q, t->s->fmt, 0, false); u32 k = (sx & 2) | (sy & 2) << 2, ch = t->m[3]; r[3] = (q[k * 4 + ch] + q[k * 4 + 4 + ch] + q[k * 4 + 16 + ch] + q[k * 4 + 20 + ch] + 2) >> 2; }
            else gt_px(t, l, sx, sy, z, r);
        }
        if (aonly) r[0] = r[3];
        if (fmt == GX_TF_I8) *o++ = r[0]; else if (fmt == GX_TF_I4) { if (i & 1) *o++ |= r[0] >> 4; else *o = r[0] & 0xf0; } else if (fmt == GX_TF_IA8) { *o++ = r[3]; *o++ = r[0]; } else { *(u16 *)o = rgb5a3(r); o += 2; }
    }
}
static void stats(Tx *x, float *lo, float *hi);
static GTex *gt_get(u32 unit, u32 z) {
    Surf *s = &L.tex[1][unit]; Tx *x = &s_tx[1][unit]; if (!x->ok) tx_bind(1, unit); if (!s->img) return NULL;
    const Target *tg = x->t; u32 ver = tg ? tg->ver : 0; GTex *t = NULL, *fr = NULL;
    for (int i = 0; i < NGT; i++) { GTex *q = &s_gt[i]; if (!q->gx) { fr = q; continue; } if (q->img == s->img && q->map == s->map && q->w == s->w && q->h == s->h && q->z == z && q->sfmt == s->fmt) { t = q; break; } }
#ifdef PROF
    const char *why = !t ? "new" : t->stale ? "stale" : t->ver != ver ? "drawn" : "changed";
#endif
    if (t && t->check) { t->check = false; if (gt_sum(s) != t->sum) t->stale = true; }
    if (t && !t->stale && t->ver == ver) { t->used = ++s_skipd; return t; }
    u64 t0 = PPCGetTickCount(); if (t) { gt_drop(t); fr = t; }
    if (!fr) { gt_oldest(); for (int i = 0; i < NGT; i++) if (!s_gt[i].gx) fr = &s_gt[i]; if (!fr) return NULL; }
    u32 ch = z >> 8 & 7; bool mono = ch || (x->m[0] == x->m[1] && x->m[1] == x->m[2]), aonly = !ch && mono && x->m[0] == 5 && x->m[3] < 4, one = ch || aonly || (mono && x->m[3] == x->m[0]);
    u8 fmt = tg ? GX_TF_RGB5A3 : s->fmt == 0x31 && x->ident && x->kind == K_BC && !(z & 0xf00) ? GX_TF_CMPR : one ? GX_TF_I8 : mono ? GX_TF_IA8 : s->fmt == 1 || s->fmt == 0x34 ? GX_TF_I8 : s->fmt == 7 || s->fmt == 0x35 ? GX_TF_IA8 : GX_TF_RGB5A3;
    #define BYTES(w, h) (fmt == GX_TF_CMPR || fmt == GX_TF_I4 ? (w) * (h) / 2 : fmt == GX_TF_I8 ? (w) * (h) : (w) * (h) * 2)
    #define PADW(w) (fmt == GX_TF_CMPR || fmt == GX_TF_I8 || fmt == GX_TF_I4 ? ((w) + 7) & ~7 : ((w) + 3) & ~3)
    #define PADH(h) (fmt == GX_TF_CMPR || fmt == GX_TF_I4 ? ((h) + 7) & ~7 : ((h) + 3) & ~3)
    int l0 = 0; u32 step = 1, w0 = s->w; while (l0 + 1 < x->nlev && (x->l[l0].w > 256 || x->l[l0].h > 256 || BYTES(x->l[l0].w, x->l[l0].h) > 70000)) l0++;
    if (fmt == GX_TF_I8 && BYTES(x->l[l0].w, x->l[l0].h) > 270000) fmt = GX_TF_I4;       // fonts
    if (s->dim == 5 && aonly && w0 >= 1024) step = 2;
    while (fmt != GX_TF_CMPR && fmt != GX_TF_I4 && BYTES(x->l[l0].w / step, x->l[l0].h / step) > 270000) step *= 2; if (x->l[l0].w > 1024 || x->l[l0].h > 1024) { if (fmt == GX_TF_CMPR) fmt = GX_TF_RGB5A3; while (x->l[l0].w / step > 1024 || x->l[l0].h / step > 1024 || BYTES(x->l[l0].w / step, x->l[l0].h / step) > 540000) step *= 2; }
    u32 w = x->l[l0].w / step, h = x->l[l0].h / step; if (!w) w = 1; if (!h) h = 1; if (z & GZ_POT) { step = 1; u32 a = 1, b = 1; while (a < w && a < 512) a *= 2; while (b < h && b < 512) b *= 2; while (BYTES(a, b) > 140000) if (a > b) a /= 2; else b /= 2; w = a; h = b; } bool pot = !(z & GZ_POT) && !(w & (w - 1)) && !(h & (h - 1)); u32 n = 0; int k = 0;
    do { u32 a = w >> k, b = h >> k; if (!a) a = 1; if (!b) b = 1; n += (BYTES(PADW(a), PADH(b)) + 31) & ~31; k++; } while (pot && step == 1 && l0 + k < x->nlev && k < 5 && w >> k && h >> k);
    if (fr->gx) gt_drop(fr); u8 *p = g_room(n); if (!p) return NULL; if (!x->ok) tx_bind(1, unit);
    *fr = (GTex){ .img = s->img, .ver = ver, .map = s->map, .used = ++s_skipd, .size = n, .w = s->w, .h = s->h, .gw = w, .gh = h, .fmt = fmt, .mips = k, .aonly = aonly, .sfmt = s->fmt, .z = z, .sum = tg ? 0 : gt_sum(s), .gx = p };
    u8 *o = p; for (int i = 0; i < k; i++) { u32 a = w >> i, b = h >> i; if (!a) a = 1; if (!b) b = 1; a = PADW(a); b = PADH(b); gt_level(x, &x->l[l0 + i], fmt, a, b, step, o, aonly, z); o += (BYTES(a, b) + 31) & ~31; }
    if (!x->ok) tx_bind(1, unit); stats(x, fr->lo, fr->hi); DCFlushRange(p, n); GX_InvalidateTexAll(); s_gtex += PPCGetTickCount() - t0;
#ifdef PROF
    static u32 told; if (told++ < 1500) SYS_Report("GTEX %s %08x %ux%u f%02x k%d z%u -> %ux%u f%x mips %d, %u KB, %u us\n", why, (unsigned)s->img, s->w, s->h, s->fmt, x->kind, (unsigned)z, (unsigned)w, (unsigned)h, fmt, k, (unsigned)n >> 10, (unsigned)PPCTicksToUs(PPCGetTickCount() - t0));
#endif
    return fr;
}
static void gt_wrote(const u8 *p, u32 n) { bool all = n > 64u << 20 || !p; for (int i = 0; i < NGT; i++) if (s_gt[i].gx) { if (all) s_gt[i].check = true; else if (s_gt[i].img >= p ? (u32)(s_gt[i].img - p) < n : (u32)(p - s_gt[i].img) < s_gt[i].w * s_gt[i].h * bits(s_gt[i].sfmt) / (bc(s_gt[i].sfmt) ? 128u : 8u)) s_gt[i].stale = true; } }

static void stats(Tx *x, float *lo, float *hi);
// ---- corners -------------------------------------------------------------------------
static bool s_gsrgb, s_gcut, s_gorth, s_gfa; static float s_ga, s_gb, s_gconst; static double s_za, s_zb; static u32 s_gfit; static bool s_gdiv; static float s_gz, s_zr;      // z = a * w + b; blend factor that is a constant
static inline float genc(float v) { return s_gsrgb ? s_enc[v <= 0 ? 0 : v >= 1 ? 1024 : (int)(v * 1024)] * (1 / 255.f) : v; }
static const float k_white[4] = { 1, 1, 1, 1 }, k_black[4] = { 0 }; static const GTex *s_gtx;
static void corner(const PVtx *v, const float *raw, float *o) {  // the pixel shader at a corner, s_pick returning `raw`
    V (*R)[4] = s_R[1]; for (u32 i = 0; i < s_npar; i++) memcpy(R[i], v->par[i], 16);
    u32 ic = L.ps.in0; if (ic >> 8 & 1) { V *p = R[ic >> 10 & 31]; p[0].f = v->s.x * L.cb[0].w / 640; p[1].f = v->s.y * L.cb[0].h / 480; p[2].f = v->s.z; p[3].f = v->p[3]; }
    s_raw = raw; s_npix++; s_kill = false; s_bake = true; go(s_psh); s_bake = false;
    for (int i = 0; i < 4; i++) { float f = s_kill ? 0 : s_out[0][i].f; if (!(f > 0)) f = 0; if (f > 4) f = 4; o[i] = i < 3 ? genc(f) : f; }
}
static u32 pack(const float *f) { return clamp255(f[0]) << 24 | clamp255(f[1]) << 16 | clamp255(f[2]) << 8 | clamp255(f[3]); }
// Two textures at once. Six formulas the GPU can work out from two textures and two colours per
// corner; which one fits a shader is found by trying real texels (choose_two).
//   0: T1 * mix(a, b, T2)    2: a + b * T1 * T2    3: a * T1 + b * T2    4: mix(a, b * T1, T2)    5: mix(a * T1, b, T2)
// and for alpha also 8: a    9: a * T1    10: a * T2. The colours follow from two runs of the shader.
static float s_gl1[4], s_gh1[4], s_gl2[4], s_gh2[4];           // what the textures are said to read
static void probes(bool bent, const float *lo1, const float *hi1, int sel1, const float *lo2, const float *hi2, int sel2) {     // where one channel counts, the others stay at their average
    for (int k = 0; k < 4; k++) {
        float m1 = (lo1[k] + hi1[k]) / 2, m2 = (lo2[k] + hi2[k]) / 2; bool a = sel1 && k != sel1 - 1, b = sel2 && k != sel2 - 1;
        s_gl1[k] = a ? m1 : bent ? lo1[k] : 0; s_gh1[k] = a ? m1 : bent ? hi1[k] : 1; s_gl2[k] = b ? m2 : bent ? lo2[k] : 0; s_gh2[k] = b ? m2 : bent ? hi2[k] : 1;
    }
}
static void run2(const PVtx *v, const float *r1, const float *r2, float *o) { s_raw2 = r2; corner(v, r1, o); }
static void solve(int m, const float *x, const float *y, int k, int c1, int c2, float *a, float *b) {
    float l1 = s_gl1[c1], h1 = s_gh1[c1], l2 = s_gl2[c2], h2 = s_gh2[c2], d = h2 - l2, q = h1 * h2 - l1 * l2, X = x[k], Y = y[k], s;
    switch (m) {
    case 0: s = (Y - X) / (d * h1); *a = X / h1 - s * l2; *b = *a + s; break;
    case 2: *b = (Y - X) / q; *a = X - *b * l1 * l2; break;
    case 3: *a = (X * h2 - Y * l2) / q; *b = (Y * h1 - X * l1) / q; break;
    case 4: *a = (X * h2 - Y * l2) / d; *b = ((1 - l2) * Y - (1 - h2) * X) / (h1 * d); break;
    case 5: *a = (X * h2 - Y * l2) / (h1 * d); *b = ((1 - l2) * Y - (1 - h2) * X) / d; break;
    case 8: *a = Y; *b = 0; break;
    case 9: *a = Y / h1; *b = 0; break;
    default: *a = Y / h2; *b = 0;
    }
    if (!(*a > 0)) *a = 0; if (!(*b > 0)) *b = 0; if (*a > 2) *a = 2; if (*b > 2) *b = 2;
}
static float tmix(int m, float a, float b, float t1, float t2) { switch (m) { case 0: return t1 * (a + (b - a) * t2); case 2: return a + b * t1 * t2; case 3: return a * t1 + b * t2; case 4: return a + (b * t1 - a) * t2; case 5: return a * t1 + (b - a * t1) * t2; case 8: return a; case 9: return a * t1; default: return a * t2; } }
static void two(const PVtx *v, int m, float *x, float *y) { if (m == 2) run2(v, s_gl1, s_gl2, x); else run2(v, s_gh1, s_gl2, x); if (m == 3) run2(v, s_gl1, s_gh2, y); else run2(v, s_gh1, s_gh2, y); }
static void tev_two(int m, int am) {
    enum { C0 = GX_COLOR0A0, C1 = GX_COLOR1A1 }; int n = m ? 2 : 3; GX_SetNumTevStages(n); GX_SetNumTexGens(2); GX_SetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
    const u8 Z = GX_CC_ZERO, T = GX_CC_TEXC, R = GX_CC_RASC, P = GX_CC_CPREV, z = GX_CA_ZERO, t = GX_CA_TEXA, r = GX_CA_RASA, p = GX_CA_APREV;
    // stage: texture, colour, a, b, c, d
    static const u8 k_tx[6][3] = { { 1, 1, 0 }, { 0 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 } }, k_co[6][3] = { { 0, 1, 0 }, { 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 0, 1 } };
    const u8 cc[6][3][4] = { { { R, Z, T, Z }, { Z, R, T, P }, { Z, T, P, Z } }, { { 0 } }, { { Z, T, R, Z }, { Z, T, P, R } }, { { Z, T, R, Z }, { Z, T, R, P } }, { { Z, T, R, Z }, { R, P, T, Z } }, { { Z, T, R, Z }, { P, R, T, Z } } };
    const u8 ca[6][3][4] = { { { r, z, t, z }, { z, r, t, p }, { z, t, p, z } }, { { 0 } }, { { z, t, r, z }, { z, t, p, r } }, { { z, t, r, z }, { z, t, r, p } }, { { z, t, r, z }, { r, p, t, z } }, { { z, t, r, z }, { p, r, t, z } } };
    bool seen = false;                                          // plain alpha: its factor is in both colours
    for (int i = 0; i < n; i++) {
        int g = GX_TEVSTAGE0 + i, u = k_tx[m][i]; bool e = i == n - 1; GX_SetTevOrder(g, GX_TEXCOORD0 + u, GX_TEXMAP0 + u, k_co[m][i] ? C1 : C0); const u8 *c = cc[m][i], *a = ca[m][i]; u8 q[4] = { z, z, z, i ? p : z };
        if (am == 8 && !i) q[3] = r; else if (am > 8 && u == am - 9 && !seen) { seen = true; q[1] = t; q[2] = r; q[3] = z; }
        if (am >= 8) a = q;
        GX_SetTevColorIn(g, c[0], c[1], c[2], c[3]); GX_SetTevAlphaIn(g, a[0], a[1], a[2], a[3]);
        GX_SetTevColorOp(g, GX_TEV_ADD, GX_TB_ZERO, e ? GX_CS_SCALE_2 : GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV); GX_SetTevAlphaOp(g, GX_TEV_ADD, GX_TB_ZERO, e ? GX_CS_SCALE_2 : GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    }
}
static void light_(PVtx *v) {
    v->lit = true; float a[4], b[4];
    if (s_pick2) {
        float x[4], y[4]; int m = s_psh->p.mode & 7; s_pu = s_pv_ = s_pu2 = s_pv2 = 0; two(v, m, x, y); v->u = s_pu; v->v = s_pv_; v->u2 = s_pu2; v->v2 = s_pv2; v->layer = 0;
        for (int k = 0; k < 4; k++) solve(k == 3 ? s_psh->p.amode : m, x, y, k, s_psh->p.sel ? s_psh->p.sel - 1 : k, s_psh->p.sel2 ? s_psh->p.sel2 - 1 : k, &a[k], &b[k]);
        if (s_gcut) a[3] = 1; if (s_gfa) a[3] = s_gconst; if (s_gfa || s_psh->p.amode >= 8) b[3] = a[3]; for (int i = 0; i < 4; i++) { a[i] *= .5f; b[i] *= .5f; } v->cm = pack(a); v->ca = pack(b); return;
    } bool bent = s_pick && s_psh->p.bent && s_gtx && !s_gtx->aonly && !s_gcut; float k = bent && s_psh->p.wide ? 4 : 2; s_pu = s_pv_ = s_pz = 0; corner(v, bent ? s_gtx->hi : k_white, b); v->u = s_pu; v->v = s_pv_; v->layer = s_pick && L.tex[1][s_pick->unit].dim == 5 && s_pz > 0 ? (int)(s_pz + .5f) : 0; if (v->layer && v->layer >= L.tex[1][s_pick->unit].depth) v->layer = 0;
    if (s_pick && s_psh->p.pure && !s_gcut && !bent) memset(a, 0, 16);     // bent: `a` is for the dark end of the texture, not for black
    else if (s_pick) { corner(v, bent ? s_gtx->lo : k_black, a); if (s_gcut) { a[3] = 0; b[3] = 1; } } else { memcpy(a, b, 16); memset(b, 0, 16); goto out; }
    if (bent) { for (int i = 0; i < 4; i++) { int c = s_gtx->fmt == GX_TF_I8 || s_psh->p.one ? 0 : i; float l = s_gtx->lo[c], h = s_gtx->hi[c], m = (l + h) / 2, o = (a[i] + b[i]) / 2; b[i] = (b[i] - a[i]) / (h - l); if (b[i] < 0) b[i] = 0; if (b[i] > (i < 3 ? k : 2)) b[i] = i < 3 ? k : 2; a[i] = o - b[i] * m; if (a[i] < 0) { a[i] = 0; b[i] = o / m; } } }
    else for (int i = 0; i < 4; i++) { b[i] = (b[i] - a[i]); if (b[i] < 0) { a[i] += b[i] * .5f; b[i] = 0; } }
    out: for (int i = 0; i < 4; i++) { float f = i < 3 ? 1 / k : .5f; a[i] *= f; b[i] *= f; } if (s_gfa) { a[3] = s_gconst * .5f; b[3] = 0; } v->cm = pack(b); v->ca = pack(a);
}
// Corners of 3D things are remembered. One whose inputs are what they were gives what it gave; for
// the others each draw works its colours out in one picture and takes them from here in the next,
// half of the draws at a time. A draw's place among draws alike tells them apart.
typedef struct { u32 tag, in, cm, ca; float u, v, u2, v2; } Cc;
static Cc *s_cc; static u32 s_ckey, s_cin, s_gpic, s_chit, s_csame, s_cmiss; static bool s_cold, s_csoft; static u8 s_nth[256];
#define NCC 32768                 // a corner has four places
static inline u32 cmix(u32 h, const void *p, u32 n) { const u32 *q = p; for (n /= 4; n--; ) h = (h << 5 | h >> 27) * 5 + *q++; return h; }
// Corner values: distances (64 and up) count to about 3%, all else exactly. The camera is never quite still.
static inline u32 cnear(u32 h, const void *p, u32 n) { const u32 *q = p; for (n /= 4; n--; ) { u32 w = *q++; if ((w & 0x7fffffff) >= 0x42800000) w &= ~0x3ffff; h = (h << 5 | h >> 27) * 5 + w; } return h; }
static void cc_draw(const void *ix, u32 base, u32 count) {
    static u32 was; static bool tried; if (was != s_frame) { was = s_frame; s_gpic++; memset(s_nth, 0, sizeof s_nth); }
    s_ckey = 0; if (s_gorth || count <= 6 || !s_pick || !s_gtx || L.tex[1][s_pick->unit].dim != 1) return;
    if (!tried) { tried = true; if ((s_cc = xheap_alloc(s_heap, NCC * sizeof(Cc), 32))) memset(s_cc, 0, NCC * sizeof(Cc)); } if (!s_cc) return;
    u32 k = ((u32)ix * 31 + base) * 31 + count; k = (k ^ (u32)L.ps.prog) * 0x9E3779B1; k = (k ^ (u32)L.tex[1][s_pick->unit].img ^ (s_pick2 ? (u32)L.tex[1][s_pick2->unit].img >> 3 : 0) ^ s_psh->p.mode) * 0x85EBCA6B;
    u32 n = s_nth[k >> 24]++; s_ckey = (k ^ n * 0x01000193) | 1; s_cold = !((s_ckey >> 7 ^ s_gpic) & 1);
    // everything the shader reads besides the corner itself
    u32 h = cmix(0x811c9dc5, &s_psh->p, sizeof s_psh->p); h = h * 31 + s_psh->sum; h = h * 31 + (s_gsrgb | s_gcut << 1 | s_gfa << 2); h = cmix(h, &s_gconst, 4); h = cmix(h, s_gtx->lo, 16); h = cmix(h, s_gtx->hi, 16); if (s_pick2) { h = cmix(h, s_gl2, 16); h = cmix(h, s_gh2, 16); }
    s_csoft = false; bool ok = !s_psh->rel; for (u32 i = 0; i < 256; i++) if (s_psh->ur[i >> 5] >> (i & 31) & 1) h = cmix(h, L.ur[1][i], 16);
    for (int i = 0; i < s_psh->ncf; i++) { const Cf *c = &s_psh->cf[i]; if (c->type == C_VTX) ok = false; for (int q = 0; q < 2; q++) if (c->kc && c->km[q]) h = cmix(h, &c->kc[q * 128], c->km[q] == 1 ? 256 : 512);
        if (c->type == C_TEX) for (u32 q = 0; q < c->n; q++) { const Tex *t = &c->t[q]; Tx *x = &s_tx[1][t->unit]; if (t->op < 2) { ok = false; continue; } if (!x->ok) tx_bind(1, t->unit); h = cmix(h, &L.tex[1][t->unit], sizeof(Surf)); h = cmix(h, L.smp[1][t->su], 12); if (x->t && x->t->depth) s_csoft = true; else if (x->t) h = h * 31 + (x->t->sum ? x->t->sum : x->t->ver); } }
    s_cin = ok ? h | 1 : 0;
}
static void tsample(Tex *t, float u, float v, float *o) { Tx *x = &s_tx[1][t->unit]; if (!x->ok) tx_bind(1, t->unit); const Lv *l = &x->l[x->nlev > 2 ? 2 : x->nlev - 1]; float f[6]; fetch(x, l, (u - floorf(u)) * l->w, (v - floorf(v)) * l->h, 0, f); f[4] = 0; f[5] = 1; for (int k = 0; k < 4; k++) o[k] = f[x->m[k]]; }
#ifdef PROF
static void verify(PVtx *v) {                                   // the shader itself against what the GPU will make of it
    static u32 n, told; if (++n % 397 || told > 200) return; Tex *p = s_pick, *q = s_pick2; if (!p || !q || s_psh->p.sel == 9) return; PVtx w = *v; w.lit = false; light_(&w); float t1[4], t2[4], r[4], m[4], e = 0; tsample(p, w.u, w.v, t1); tsample(q, w.u2, w.v2, t2);
    s_pick = s_pick2 = NULL; corner(v, k_white, r); s_pick = p; s_pick2 = q; float same[4]; run2(v, t1, t2, same);
    for (int k = 0; k < 3; k++) { float a = (w.cm >> (24 - 8 * k) & 255) / 127.5f, b = (w.ca >> (24 - 8 * k) & 255) / 127.5f; m[k] = tmix(s_psh->p.mode & 7, a, b, t1[s_psh->p.sel ? s_psh->p.sel - 1 : k], t2[s_psh->p.sel2 ? s_psh->p.sel2 - 1 : k]); e += fabsf(m[k] - r[k]); }
    if (e > .15f || n % 9700 == 0) { told++; float X[4], Y[4]; two(v, s_psh->p.mode & 7, X, Y); SYS_Report("OFF %p u%d.%d u%d.%d mode %d: t1 %.2f %.2f %.2f t2 %.2f %.2f %.2f %.2f; real %.2f %.2f %.2f, given both %.2f %.2f %.2f, model %.2f %.2f %.2f; X %.2f %.2f %.2f Y %.2f %.2f %.2f\n", L.ps.prog, p->unit, s_psh->p.sel, q->unit, s_psh->p.sel2, s_psh->p.mode, t1[0], t1[1], t1[2], t2[0], t2[1], t2[2], t2[3], r[0], r[1], r[2], same[0], same[1], same[2], m[0], m[1], m[2], X[0], X[1], X[2], Y[0], Y[1], Y[2]); }
}
#endif
#ifdef PROF
static void verify1(PVtx *v) {                                  // the same for one texture: sums by shader, real against drawn
    static struct { u32 ps, n; float r[3], m[3], e; } w[40]; static u32 fr, say, c; if (fr != s_frame) { fr = s_frame; if (++say % 6 == 0) { for (int i = 0; i < 40; i++) if (w[i].n > 8) SYS_Report("ONE %08x n%u: real %.3f %.3f %.3f drawn %.3f %.3f %.3f, off %.3f\n", (unsigned)w[i].ps, (unsigned)w[i].n, w[i].r[0] / w[i].n, w[i].r[1] / w[i].n, w[i].r[2] / w[i].n, w[i].m[0] / w[i].n, w[i].m[1] / w[i].n, w[i].m[2] / w[i].n, w[i].e / w[i].n / 3); memset(w, 0, sizeof w); } }
    if (++c % 11 || !s_pick || !s_gtx || s_gtx->aonly || L.tex[1][s_pick->unit].dim != 1) return; Tex *p = s_pick; PVtx x = *v; x.lit = false; light_(&x); float t[4], r[4]; tsample(p, x.u, x.v, t); s_pick = NULL; corner(v, k_white, r); s_pick = p;
    float k = s_psh->p.bent && !s_gcut && s_psh->p.wide ? 4 : 2; int i = 0; while (i < 39 && w[i].ps && w[i].ps != (u32)L.ps.prog) i++; w[i].ps = (u32)L.ps.prog; w[i].n++;
    for (int q = 0; q < 3; q++) { float m = ((x.cm >> (24 - 8 * q) & 255) * t[s_gtx->fmt == GX_TF_I8 ? 0 : q] + (x.ca >> (24 - 8 * q) & 255)) * k / 255, o = r[q] > 1 ? 1 : r[q]; if (m > 1) m = 1; w[i].r[q] += o; w[i].m[q] += m; w[i].e += fabsf(o - m); }
}
#endif
static void light(PVtx *v) {
#ifdef PROF
    if (!v->lit && s_pick2) verify(v); else if (!v->lit) verify1(v);
#endif
    if (v->lit) return; if (!s_ckey) { light_(v); return; }
    u32 h = (s_ckey ^ v->idx) * 0x9E3779B1, tag = (s_ckey * 0x85EBCA6B ^ v->idx * 0x01000193) & ~255u, in = 0; Cc *a = &s_cc[(h >> 19) * 4], *c = NULL; for (int i = 0; i < 4; i++) if ((a[i].tag ^ tag) < 256) { c = &a[i]; break; }
    if (s_cin) { in = cnear(s_cin, v->par, s_npar * 16); if (L.ps.in0 >> 8 & 1) in = cmix(in, v->p, 16); in |= 1; }
    bool due = s_csoft && !((h >> 5 ^ s_gpic) & 3);              // shadow maps are new in every picture: a quarter of the corners look again each time
    if (c && ((in && c->in == in && !due) || (!s_cold && (c->tag & 255) == ((s_gpic - 1) & 255)))) {
        if (c->in == in && in && !due) { c->tag = tag | (s_gpic & 255); s_csame++; } else s_chit++;
        v->lit = true; v->cm = c->cm; v->ca = c->ca; v->u = c->u; v->v = c->v; v->u2 = c->u2; v->v2 = c->v2; v->layer = 0; return;
    }
#ifdef PROF
    { static struct { u32 ps, no, in, due, off; } w[24]; static u32 fr, say; static u32 cin[4096][2]; u32 q = (h >> 8) & 4095;
      if (fr != s_frame) { fr = s_frame; if (say++ % 3 == 2) for (int i = 0; i < 24; i++) if (w[i].no + w[i].in + w[i].due + w[i].off > 300) SYS_Report("MISS %08x: not there %u, state moved %u, corner moved %u, due %u\n", (unsigned)w[i].ps, (unsigned)w[i].no, (unsigned)w[i].off, (unsigned)w[i].in, (unsigned)w[i].due); memset(w, 0, sizeof w); }
      int i = 0; while (i < 23 && w[i].ps && w[i].ps != (u32)L.ps.prog) i++; w[i].ps = (u32)L.ps.prog;
      if (!c) w[i].no++; else if (in && c->in == in) w[i].due++; else if (!in || (cin[q][0] == tag && cin[q][1] != s_cin)) w[i].off++; else w[i].in++;
      cin[q][0] = tag; cin[q][1] = s_cin; }
#endif
    light_(v); s_cmiss++; if (!c) { c = a; for (int i = 1; i < 4; i++) if ((u8)(s_gpic - a[i].tag) > (u8)(s_gpic - c->tag)) c = &a[i]; }        // the place unused for longest
    *c = (Cc){ tag | (s_gpic & 255), in, v->cm, v->ca, v->u, v->v, v->u2, v->v2 };
}
// The queue to the GPU holds 256 KB. libogc stops a full one by pausing the thread that
// started GX, which is not the one that draws: so look before it fills.
static u64 s_gwait;
static u32 fifo_fill(void) { volatile u16 *cp = (volatile u16 *)0xCC000000; return cp[25] << 16 | cp[24]; }
static void fifo_wait(void) { if (fifo_fill() < 150 * 1024) return; u64 t = PPCGetTickCount(); while (fifo_fill() >= 100 * 1024) for (int i = 0; i < 500; i++) asm volatile("nop"); s_gwait += PPCGetTickCount() - t; }
static inline void emit(PVtx *v) {
    if (s_gdiv) { float iw = 1 / v->p[3]; wgPipe->F32 = v->p[0] * iw; wgPipe->F32 = v->p[1] * iw; wgPipe->F32 = v->p[2] * iw + s_gz; wgPipe->U32 = v->cm; wgPipe->U32 = v->ca; wgPipe->F32 = v->u; wgPipe->F32 = v->v; if (s_pick2) { wgPipe->F32 = v->u2; wgPipe->F32 = v->v2; } return; }
    if (!s_gorth && fabsf(v->p[3] * s_ga + s_gb - v->p[2]) > 1e-3f * fabsf(v->p[3])) s_gbad++; wgPipe->F32 = v->p[0]; wgPipe->F32 = v->p[1]; wgPipe->F32 = s_gorth ? v->p[2] : -v->p[3]; wgPipe->U32 = v->cm; wgPipe->U32 = v->ca; wgPipe->F32 = v->u; wgPipe->F32 = v->v; if (s_pick2) { wgPipe->F32 = v->u2; wgPipe->F32 = v->v2; } }
static int s_layer = -1; static bool s_begin;                  // fonts: many sheets in one texture, GX gets those in use
static u32 gt_key(const Tex *t, u32 sel, u32 layer) {           // odd sizes that repeat need another form
    const Surf *f = &L.tex[1][t->unit]; u32 sm = L.smp[1][t->su][0]; return layer | sel << 8 | (((f->w & (f->w - 1) && (sm & 7) < 2) || (f->h & (f->h - 1) && (sm >> 3 & 7) < 2)) && f->dim == 1 ? GZ_POT : 0);
}
static void gt_load(const GTex *gt, const Tex *tx, u8 map) {
    static const u8 wm[8] = { GX_REPEAT, GX_MIRROR, GX_CLAMP, GX_MIRROR, GX_CLAMP, GX_MIRROR, GX_CLAMP, GX_MIRROR }; u32 sm = L.smp[1][tx->su][0]; GXTexObj o; bool px = !(gt->gw & (gt->gw - 1)), py = !(gt->gh & (gt->gh - 1)), mip = gt->mips > 1;
    GX_InitTexObj(&o, gt->gx, gt->gw, gt->gh, gt->fmt, px ? wm[sm & 7] : GX_CLAMP, py ? wm[sm >> 3 & 7] : GX_CLAMP, mip); GX_InitTexObjLOD(&o, mip ? GX_LIN_MIP_LIN : GX_LINEAR, GX_LINEAR, 0, mip ? gt->mips - 1 : 0, 0, GX_FALSE, mip, GX_ANISO_1); GX_LoadTexObj(&o, map); s_begin = true;
}
static void gtri(const PVtx *a, const PVtx *b, const PVtx *c) {
    VN(0);
    float aw = a->p[3], bw = b->p[3], cw = c->p[3];
    for (int k = 0; k < 2; k++) if ((a->p[k] > aw && b->p[k] > bw && c->p[k] > cw) || (a->p[k] < -aw && b->p[k] < -bw && c->p[k] < -cw)) { VN(1); return; }
    if ((a->p[2] > aw && b->p[2] > bw && c->p[2] > cw) || (a->p[2] < -aw && b->p[2] < -bw && c->p[2] < -cw)) return;
    if (aw > EPS && bw > EPS && cw > EPS) {
        const SV *p = &a->s, *q = &b->s, *r = &c->s; float ar = (q->x - p->x) * (r->y - p->y) - (r->x - p->x) * (q->y - p->y); if (!(fabsf(ar) > 1e-6f)) return;
        bool ccw = ar < 0, front = (L.poly >> 2 & 1) ? !ccw : ccw; if (front ? L.poly & 1 : L.poly & 2) { VN(2); return; }
        float x0 = fminf(p->x, fminf(q->x, r->x)), x1 = fmaxf(p->x, fmaxf(q->x, r->x)), y0 = fminf(p->y, fminf(q->y, r->y)), y1 = fmaxf(p->y, fmaxf(q->y, r->y));
        if (x0 >= s_x1 || y0 >= s_y1 || x1 <= s_x0 || y1 <= s_y0) return; if (x0 > -9999 && x1 < 9999 && y0 > -9999 && y1 < 9999 && (ifloor(x0 - .65f) == ifloor(x1 - .45f) || ifloor(y0 - .65f) == ifloor(y1 - .45f))) { VN(3); return; }       // between the pixels
    }
    else if (s_gdiv) return;
    TIMED(2, light((PVtx *)a); light((PVtx *)b); light((PVtx *)c)); if (!(++s_gtris & 127)) fifo_wait();
    if (a->layer != s_layer) { GTex *t = gt_get(s_pick->unit, a->layer); if (!t) return; s_layer = a->layer; gt_load(t, s_pick, GX_TEXMAP0); }
    if (s_begin) { GX_Begin(GX_TRIANGLES, GX_VTXFMT6, 3); s_begin = false; } else { wgPipe->U8 = GX_TRIANGLES | GX_VTXFMT6; wgPipe->U16 = 3; } emit((PVtx *)a); emit((PVtx *)b); emit((PVtx *)c);
}
// Which texture is the picture, and which only light? The one whose black and white
// make the biggest difference, weighted by how much it varies.
static void stats(Tx *x, float *lo, float *hi) {                 // the range most of the texture lies in
    const Lv *l = &x->l[x->nlev > 2 ? 2 : x->nlev - 1]; float m[4] = { 0 }, q[4] = { 0 }, f[6]; f[4] = 0; f[5] = 1; for (int i = 0; i < 64; i++) { fetch(x, l, l->w * ((i & 7) * 2 + 1) / 16, l->h * ((i >> 3) * 2 + 1) / 16, 0, f); f[4] = 0; f[5] = 1; for (int k = 0; k < 4; k++) { float v = f[x->m[k]]; m[k] += v / 64; q[k] += v * v / 64; } }
    for (int k = 0; k < 4; k++) { float d = q[k] - m[k] * m[k]; d = d > 0 ? sqrtf(d) : 0; if (d < .06f) d = .06f; lo[k] = m[k] - d; hi[k] = m[k] + d; if (lo[k] < 0) { lo[k] = 0; if (hi[k] < .12f) hi[k] = .12f; } if (hi[k] > 1) { hi[k] = 1; if (lo[k] > .88f) lo[k] = .88f; } }
}
static float vary(Tex *t) { Tx *x = &s_tx[1][t->unit]; const Lv *l = &x->l[x->nlev > 2 ? 2 : x->nlev - 1]; float lo[4] = { 9, 9, 9, 9 }, hi[4] = { -9, -9, -9, -9 }, s = 0, f[4]; for (int i = 0; i < 16; i++) { fetch(x, l, l->w * ((i & 3) * 2 + 1) / 8, l->h * ((i >> 2) * 2 + 1) / 8, 0, f); for (int k = 0; k < 4; k++) { lo[k] = fminf(lo[k], f[k]); hi[k] = fmaxf(hi[k], f[k]); } } for (int k = 0; k < 4; k++) s += hi[k] - lo[k]; return s + .05f; }
static bool deep(const Surf *s) { return s->img && (s->img == s_edb || s->img == L.db.img); }
static bool s_sure;                                             // not while everything is faded out
static bool choose(const PVtx *v[3]) {                           // false: a pass over the depth picture, which is not to be had
    s_flatby = s_psh->p.flat = NULL; s_pick2 = NULL; s_psh->p.pick2 = NULL; Tex *best = NULL, *first = NULL; float bs = 0; bool cut = false; int n = 0; float b0[4];
    for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) for (u32 k = 0; k < s_psh->cf[i].n; k++) {
        Tex *t = &s_psh->cf[i].t[k]; Surf *f = &L.tex[1][t->unit]; if (deep(f) && L.db.img && big_ok(&L.cb[0]) && f->w >= 960) return false; if (!t->simple || !f->img || (f->dim != 1 && f->dim != 5)) continue;
        Tx *x = &s_tx[1][t->unit]; if (!x->ok) tx_bind(1, t->unit); if (x->kind == K_TZ || x->kind == K_TW) continue; n++; if (!first) first = t;
        float s = 0, a[4], b[4]; bool c = false; s_pick = t; for (int j = 0; j < 3; j++) { corner(v[j], k_white, a); bool k1 = s_kill; corner(v[j], k_black, b); if (!k1 && s_kill) c = true; for (int q = 0; q < 4; q++) s += fabsf(a[q] - b[q]) * (q == 3 ? .5f : 1); if (c) s += 1; }
        if (s > 0) s *= vary(t); if (s > bs) { bs = s; best = t; cut = c; }
    }
    s_sure = bs > .05f; if (!best) best = first; s_pick = best; s_psh->p.pick = best; s_psh->p.cut = cut; s_psh->p.pure = best && bs > .05f; if (best) for (int j = 0; j < 3; j++) { corner(v[j], k_black, b0); for (int q = 0; q < 4; q++) if (b0[q] > .012f) s_psh->p.pure = false; }
    s_psh->p.one = 0; if (best && !cut) { Tx *x = &s_tx[1][best->unit]; const Surf *f = &L.tex[1][best->unit]; if (f->dim == 1 && x->kind != K_ANY && !find(f->img) && !big_find(f->img) && x->m[0] < 4 && x->m[1] >= 4 && x->m[2] >= 4) s_psh->p.one = 1; }    // red alone: the GPU takes it for all three
    s_psh->p.bent = s_psh->p.wide = false; if (best) { Tx *x = &s_tx[1][best->unit]; if (x->kind != K_ANY) { float lo[4], hi[4], w[4], a[4], b[4]; stats(x, lo, hi); for (int j = 0; j < 3; j++) { corner(v[j], k_white, w); corner(v[j], k_black, b0); corner(v[j], lo, a); corner(v[j], hi, b); for (int q = 0; q < 4; q++) if (fabsf(a[q] - b0[q] - (w[q] - b0[q]) * lo[q]) > .04f || fabsf(b[q] - b0[q] - (w[q] - b0[q]) * hi[q]) > .04f) s_psh->p.bent = true; else ; for (int q = 0; q < 3; q++) if (b[q] - a[q] > 2 * (hi[q] - lo[q])) s_psh->p.wide = true; } } }
    return true;
}
// The pair of textures and the formula that come closest to the shader, tried with real texels.
static u32 s_two[2];
#define NH 4
static void choose_two(const PVtx *v[NH], bool alpha) {
    Sh *q = s_psh; q->p.pick2 = NULL; q->p.sel = q->p.sel2 = 0; Tex *c[5]; float sc[5]; int n = 0; Tex *one = q->p.pick; if (!one || L.tex[1][one->unit].dim != 1 || find(L.tex[1][one->unit].img) || big_find(L.tex[1][one->unit].img)) return;
    for (int i = 0; i < q->ncf; i++) if (q->cf[i].type == C_TEX) for (u32 k = 0; k < q->cf[i].n; k++) {
        Tex *t = &q->cf[i].t[k]; Surf *f = &L.tex[1][t->unit]; if (!t->simple || !f->img || f->dim != 1 || find(f->img) || big_find(f->img)) continue; int j = 0; while (j < n && c[j]->unit != t->unit) j++; if (j < n) continue;
        Tx *x = &s_tx[1][t->unit]; if (!x->ok) tx_bind(1, t->unit); if (x->kind == K_TZ || x->kind == K_TW) continue;
        float s = 0, a[4], b[4]; s_pick = t; s_pick2 = NULL; for (j = 0; j < NH; j++) { corner(v[j], k_white, a); corner(v[j], k_black, b); for (int z = 0; z < 4; z++) s += fabsf(a[z] - b[z]) * (z == 3 ? alpha : 1); } s *= vary(t); if (t == one) s = 99; if (s < .02f) continue;
        if (n == 5) { int w = 0; for (j = 1; j < 5; j++) if (sc[j] < sc[w]) w = j; if (sc[w] >= s) continue; c[w] = t; sc[w] = s; } else { c[n] = t; sc[n++] = s; }
    }
    if (n < 2) return;
    #define ND 5
    #define PA(a, b, d) (a < b ? d : (d + h) % ND)            // the same pairs of texels whichever comes first
    static float tx[5][ND][4], lo[5][4], hi[5][4]; u8 sel[5]; u32 rnd = 7;
    for (int i = 0; i < n; i++) {
        Tx *x = &s_tx[1][c[i]->unit]; const Lv *l = &x->l[x->nlev > 1 ? 1 : 0]; float f[6]; for (int d = 0; d < ND; d++) { rnd = rnd * 1664525 + 1013904223; fetch(x, l, (rnd >> 8 & 0xfff) * l->w >> 12, (rnd >> 20) * l->h >> 12, 0, f); f[4] = 0; f[5] = 1; for (int k = 0; k < 4; k++) tx[i][d][k] = f[x->m[k]]; }
        stats(x, lo[i], hi[i]); sel[i] = 0; s_pick = c[i]; s_pick2 = NULL; float in[4] = { 0 }, same = 0, all = 0;      // is one of its channels all that counts?
        for (int k = 0; k < 4; k++) for (int h = 0; h < NH; h++) { float p[4], a[4], b[4]; memcpy(p, lo[i], 16); corner(v[h], p, a); p[k] = hi[i][k]; corner(v[h], p, b); for (int z = 0; z < 3; z++) { float e = fabsf(a[z] - b[z]); in[k] += e; all += e; if (z == k) same += e; } if (alpha) { float e = fabsf(a[3] - b[3]); in[k] += e; all += e; if (k == 3) same += e; } }
        if (same < .7f * all) for (int k = 0; k < 4; k++) if (in[k] > .85f * all) sel[i] = k + 1;
    }
    float best = 0, g1 = 0, be = 0; int ba = 0, bb = 0, bm = 0, bam = 0;
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) if (i != j) {       // i is T1, j is T2
        float gone = 0, err[16] = { 0 }, ea[16][3] = { { 0 } }, tr[ND][4], x[4], y[4]; s_pick = c[i]; s_pick2 = c[j];
        for (int h = 0; h < NH; h++) {
            for (int d = 0; d < ND; d++) run2(v[h], tx[i][PA(i, j, d)], tx[j][PA(j, i, d)], tr[d]);
            for (int d = 0; d < ND; d++) for (int k = 0; k < (alpha ? 4 : 3); k++) gone += fabsf(tr[d][k] - tr[(d + 1) % ND][k]);
            for (int m = 0; m < 14; m++) { int mm = m & 7; if (mm == 1 || mm > 5) continue; probes(m & 8, lo[i], hi[i], sel[i], lo[j], hi[j], sel[j]);
                two(v[h], mm, x, y); for (int k = 0; k < (alpha ? 4 : 3); k++) { int c1 = sel[i] ? sel[i] - 1 : k, c2 = sel[j] ? sel[j] - 1 : k; for (int am = 7; am < (k == 3 ? 11 : 8); am++) { float a, b; int um = am == 7 ? mm : am; solve(um, x, y, k, c1, c2, &a, &b); for (int d = 0; d < ND; d++) { float e = fabsf(tmix(um, a, b, tx[i][PA(i, j, d)][c1], tx[j][PA(j, i, d)][c2]) - tr[d][k]); if (k < 3) err[m] += e; else if (am == 7) ea[m][0] += e; else if (am == 8) ea[m][1] += e; else if (am == 9) ea[m][2] += e; } } } }
        }
        for (int m = 0; m < 14; m++) { int mm = m & 7; if (mm == 1 || mm > 5) continue; int am = 0; float e = err[m]; if (alpha) { for (int z = 1; z < 3; z++) if (ea[m][z] < ea[m][am]) am = z; e += ea[m][am]; } e *= 2; if (gone - e > best + .01f) { best = gone - e; be = e; ba = i; bb = j; bm = m; bam = am ? am + 7 : mm; } }
    }
    { int i = 0; while (c[i] != one) i++; s_pick = one; s_pick2 = NULL; for (int h = 0; h < NH; h++) { float tr[ND][4]; for (int d = 0; d < ND; d++) corner(v[h], tx[i][d], tr[d]); for (int d = 0; d < ND; d++) for (int k = 0; k < (alpha ? 4 : 3); k++) g1 += fabsf(tr[d][k] - tr[(d + 1) % ND][k]); } }
    if (q->p.cut && c[ba] != one) best = 0;
    bool yes = best > g1 && best > be;                            // the second one costs next to nothing s_two[yes]++;
#ifdef PROF
    SYS_Report("TWO %p: %d textures, one keeps %.2f, two %.2f (off by %.2f): unit %d ch %d %ux%u with %d ch %d %ux%u mode %d alpha %d %s\n", L.ps.prog, n, g1, best, be, c[ba]->unit, sel[ba], L.tex[1][c[ba]->unit].w, L.tex[1][c[ba]->unit].h, c[bb]->unit, sel[bb], L.tex[1][c[bb]->unit].w, L.tex[1][c[bb]->unit].h, bm, bam, yes ? "yes" : "no");
#endif
    if (yes) { q->p.pick = c[ba]; q->p.pick2 = c[bb]; q->p.mode = bm; q->p.amode = q->p.cut ? 9 : alpha ? bam : 8; q->p.sel = sel[ba]; q->p.sel2 = sel[bb]; }
}
// Answers are kept per shader and set of textures: many surfaces share a shader.
typedef struct { const void *prog; u32 key, at; Choice p; float err; u8 wait, tries; } Pick;           // err: how far off it was when new
static Pick s_pk[256], *s_pkc;
static Pick *pick_get(bool bl) {
    static u32 gen; if (gen != s_shgen) { memset(s_pk, 0, sizeof s_pk); gen = s_shgen; }
    u32 h = (u32)L.ps.prog ^ bl; for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) for (u32 k = 0; k < s_psh->cf[i].n; k++) h = (h << 7 | h >> 25) * 31 + (u32)L.tex[1][s_psh->cf[i].t[k].unit].img;
    Pick *q = &s_pk[(h ^ h >> 9 ^ h >> 18) & 255]; if (q->prog != L.ps.prog || q->key != h) *q = (Pick){ .prog = L.ps.prog, .key = h }; return q;
}
// A shader's constants move on: what fitted when it was chosen (say, while a glow was off) may not
// fit now. Every few draws a choice is held against the shader, and made again if it slipped.
static u32 s_again;
static bool audit(const PVtx *c, bool bl) {
    Pick *k = s_pkc; if (!k || !k->at || !s_pick || s_gcut || s_gfa || L.tex[1][s_pick->unit].dim != 1 || k->tries > 30) return false;
    if (k->wait) { k->wait--; return false; } float e = 0; k->wait = 13 + k->tries * 5;
    for (int n = 0; n < 2; n++) {
        PVtx v = c[0]; v.lit = false; v.s.par = (const float (*)[4])v.par; if (!n) for (u32 j = 0; j < s_npar; j++) for (int q = 0; q < 4; q++) v.par[j][q] = (c[0].par[j][q] + c[1].par[j][q] + c[2].par[j][q]) / 3;
        float t1[4], t2[4] = { 0 }, r[4]; light_(&v); Tex *p1 = s_pick, *p2 = s_pick2; tsample(p1, v.u, v.v, t1); if (p2) tsample(p2, v.u2, v.v2, t2);
        s_pick = s_pick2 = NULL; corner(&v, k_white, r); s_pick = p1; s_pick2 = p2; float w = bl ? r[3] < 1 ? r[3] : 1 : 1; int s1 = p2 ? s_psh->p.sel : s_psh->p.one, s2 = s_psh->p.sel2;
        for (int q = 0; q < (bl ? 4 : 3); q++) {
            float f = (q < 3 && !p2 && s_psh->p.bent && !s_gtx->aonly && s_psh->p.wide ? 4 : 2) / 255.f, a = (v.cm >> (24 - 8 * q) & 255) * f, b = (v.ca >> (24 - 8 * q) & 255) * f, x = t1[s1 ? s1 - 1 : q];
            float m = p2 ? tmix(q == 3 ? s_psh->p.amode : s_psh->p.mode & 7, a, b, x, t2[s2 ? s2 - 1 : q]) : a * x + b, h = r[q] > 1 ? 1 : r[q]; if (m > 1) m = 1; e += fabsf(m - h) * (q < 3 ? w : 1);
        }
    }
    if (k->err < 0) { k->err = e; return false; } if (e < k->err + .4f) return false;
#ifdef PROF
    if (s_again < 200) SYS_Report("AGAIN ps %08x: off by %.2f, was %.2f; try %d\n", (unsigned)L.ps.prog, e, k->err, k->tries);
#endif
    k->at = 0; k->tries++; s_again++; return true;
}
static const u8 k_cmp[8] = { GX_NEVER, GX_LESS, GX_EQUAL, GX_LEQUAL, GX_GREATER, GX_NEQUAL, GX_GEQUAL, GX_ALWAYS };
static u8 k_fac(u32 m, bool src) { switch (m) { case 0: case 7: return GX_BL_ZERO; case 4: case 19: return GX_BL_SRCALPHA; case 5: case 20: return GX_BL_INVSRCALPHA; case 2: return src ? GX_BL_ONE : GX_BL_SRCCLR; case 3: return src ? GX_BL_ZERO : GX_BL_INVSRCCLR; case 8: return src ? GX_BL_DSTCLR : GX_BL_ONE; case 9: return src ? GX_BL_INVDSTCLR : GX_BL_ZERO; default: return GX_BL_ONE; } }
#define VX(i) ((PVtx *)vertex(ix ? index_at(ix, type, i) + base : (i) + base, in))
static void gx_draw(u32 mode, u32 count, u32 type, const void *ix, u32 base, u32 inst) {
    TRACE("GXD n%u cb %p %ux%u f%02x db %p ps %p mask %x dc %x cc %x bl %x at %x vp %.0f %.0f %.0f %.0f sc %u %u %u %u ver %u own %p same %p\n", (unsigned)count, L.cb[0].img, L.cb[0].w, L.cb[0].h, L.cb[0].fmt, L.depthc & 6 ? L.db.img : NULL, L.ps.prog, (unsigned)L.mask & 15, (unsigned)L.depthc, (unsigned)L.colorc, (unsigned)L.blend[0], (unsigned)L.atest, L.vp[0], L.vp[1], L.vp[2], L.vp[3], (unsigned)L.sc[0], (unsigned)L.sc[1], (unsigned)L.sc[2], (unsigned)L.sc[3], (unsigned)s_gver, s_own ? s_own->key : NULL, s_same ? s_same->key : NULL);
    if (L.cb[0].fmt == 1) return;                                // brightness for FXAA: not needed
    bool depth = L.db.img && L.depthc & 6, color = (L.colorc >> 4 & 7) != 1 && (L.mask & 15) && (L.ps.cbmask & 15); if (!count || (!color && !depth)) return;
    for (int i = 0; i < 18; i++) if (big_find(L.tex[1][i].img)) { for (int c = 0; c < s_psh->ncf; c++) if (s_psh->cf[c].type == C_TEX) for (u32 k = 0; k < s_psh->cf[c].n; k++) if (s_psh->cf[c].t[k].unit == i) used(L.tex[1][i].img, L.tex[1][i].w, true); }
    s_vsx = L.vp[2] / 2 * 640 / L.cb[0].w; s_vox = (L.vp[0] + L.vp[2] / 2) * 640 / L.cb[0].w; s_vsy = -L.vp[3] / 2 * 480 / L.cb[0].h; s_voy = (L.vp[1] + L.vp[3] / 2) * 480 / L.cb[0].h; s_vsz = (L.vp[5] - L.vp[4]) / 2; s_voz = (L.vp[5] + L.vp[4]) / 2;
    s_x0 = L.sc[0] * 640 / L.cb[0].w; s_y0 = L.sc[1] * 480 / L.cb[0].h; s_x1 = ((L.sc[0] + L.sc[2]) * 640 + L.cb[0].w - 1) / L.cb[0].w; s_y1 = ((L.sc[1] + L.sc[3]) * 480 + L.cb[0].h - 1) / L.cb[0].h; if (s_x1 > 640) s_x1 = 640; if (s_y1 > 480) s_y1 = 480; if (s_x0 < 0) s_x0 = 0; if (s_y0 < 0) s_y0 = 0; if (s_x0 >= s_x1 || s_y0 >= s_y1) return;
    s_gsrgb = L.cb[0].flags & 4; u32 in = 0; memset(s_vi, 255, sizeof s_vi);
    // Perspective or flat, and how depth follows from distance: from a few corners.
    s_gorth = true; float w0 = 0, z0 = 0, w1 = 0, z1 = 0; PVtx c3[3]; for (u32 i = 0; i < 9 && i < count; i++) { u32 at = i < 3 ? i : count * i / 9; if (ix && index_at(ix, type, at) == (type == 4 ? 0xffff : L.restart)) continue; const PVtx *v = VX(at); if (i < 3) c3[i] = *v; float w = v->p[3]; if (fabsf(w - 1) > 1e-5f) s_gorth = false; if (!i) { w0 = w1 = w; z0 = z1 = v->p[2]; } else if (fabsf(w - w0) > fabsf(w1 - w0)) { w1 = w; z1 = v->p[2]; } }
    if (count < 3) return; for (int i = 0; i < 3; i++) c3[i].s.par = (const float (*)[4])c3[i].par;
    // Hardly any perspective within the draw (a figure): divided here, and depth is exact.
    double dz = s_vsz ? s_poff / s_vsz : 0; s_gz = dz;
    s_gdiv = !s_gorth && w0 > 1 && fabsf(w1 - w0) < .02f * w0;
    if (!s_gorth && !s_gdiv) {                                               // one formula for the whole scene, plus this draw's own nudge towards the eye
        double r0 = z0 - (s_za * w0 + s_zb), r1 = z1 - (s_za * w1 + s_zb); float zr = fabsf(w1 - w0) / (fabsf(w0) + fabsf(w1)); bool other = fabs(r0) > 1e-2 * fabsf(w0) || fabs(r1) > 1e-2 * fabsf(w1) || fabs(r0 - r1) > 1e-5 * (fabsf(w0) + fabsf(w1)); if (other || zr > s_zr * 1.5f) { s_zr = zr; if (fabsf(w1 - w0) > 1e-3f * fabsf(w0)) s_za = ((double)z1 - z0) / ((double)w1 - w0); s_zb = z0 - s_za * w0; r0 = r1 = 0; s_gfit++; }
        s_ga = s_za + dz; s_gb = s_zb + (r0 + r1) / 2; }                  // the widest range so far gives the most exact formula
    // A pass over the whole picture that reads another one whole: a copy.
    bool bl = L.colorc >> 8 & 1; int ns; again: s_pick = s_pick2 = NULL; s_flatby = NULL; s_gcut = s_gfa = false; ns = 0; if (color) { for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) ns += s_psh->cf[i].n; }
    const PVtx *cv[3] = { &c3[0], &c3[1], &c3[2] };
    s_pkc = NULL; if (ns) { Pick *k = s_pkc = pick_get(bl); if (!k->at || s_frame - k->at > 3600) { if (!choose(cv)) return;
            if (s_pick && !s_psh->p.cut && !s_gorth && L.tex[1][s_pick->unit].dim == 1 && !find(L.tex[1][s_pick->unit].img) && !big_find(L.tex[1][s_pick->unit].img)) {       // how much of its texture does a triangle span?
                float w = 0, u[3], v[3], o[4]; int n = 0; u32 mid = mode == 4 ? count / 6 * 3 : count / 2; if (mid + 3 > count) mid = 0;
                for (int j = 0; j < 2; j++) { bool ok = true; for (u32 i = 0; i < 3 && ok; i++) { if (j) { if (ix && index_at(ix, type, mid + i) == (type == 4 ? 0xffff : L.restart)) { ok = false; break; } PVtx t = *VX(mid + i); t.s.par = (const float (*)[4])t.par; corner(&t, k_white, o); } else corner(cv[i], k_white, o); u[i] = s_pu; v[i] = s_pv_; }
                    if (ok) { float a = fmaxf(fmaxf(u[0], u[1]), u[2]) - fminf(fminf(u[0], u[1]), u[2]), b = fmaxf(fmaxf(v[0], v[1]), v[2]) - fminf(fminf(v[0], v[1]), v[2]); w += fmaxf(a, b); n++; } }
#ifdef PROF
                SYS_Report("SPAN ps %08x: %.3f\n", (unsigned)L.ps.prog, n ? w / n : 0);
#endif
                if (n && w / n > .25f) s_flatby = s_psh->p.flat = s_pick; }
            if (s_sure && ns > 1) {               // corners from all over the thing
                static PVtx far[NH]; const PVtx *fv[NH]; for (int i = 0; i < NH; i++) { u32 at = count * (2 * i + 1) / (2 * NH); if (ix && index_at(ix, type, at) == (type == 4 ? 0xffff : L.restart)) at = i % 3; far[i] = *VX(at); far[i].s.par = (const float (*)[4])far[i].par; fv[i] = &far[i]; }
                choose_two(fv, bl || L.atest & 8); } k->at = !s_sure ? 0 : s_frame ? s_frame : 1; k->p = s_psh->p; k->err = -1; k->wait = 0; if (k->tries) k->p.pure = s_psh->p.pure = false; } else s_psh->p = k->p; s_pick = s_psh->p.pick; s_pick2 = s_psh->p.pick2; if (s_pick2 && (!L.tex[1][s_pick2->unit].img || !s_tx[1][s_pick2->unit].s || big_find(L.tex[1][s_pick2->unit].img) || find(L.tex[1][s_pick2->unit].img))) s_pick2 = NULL; s_gcut = s_psh->p.cut; s_flatby = s_psh->p.flat; if (s_pick && !L.tex[1][s_pick->unit].img) s_pick = NULL; }
    Big *sb = s_pick ? big_find(L.tex[1][s_pick->unit].img) : NULL; if (sb) s_pick2 = NULL;
    if (sb && count <= 6 && !bl && !depth && (sb == s_own || sb == s_same)) {
        float a[4], b[4], lx = 9, hx = -9, e = 0; for (int i = 0; i < 3; i++) { corner(cv[i], k_white, b); float u = s_pu, v = s_pv_; corner(cv[i], k_black, a); lx = fminf(lx, c3[i].p[0]); hx = fmaxf(hx, c3[i].p[0]); e += fabsf(u * 640 - c3[i].s.x) + fabsf(v * 480 - c3[i].s.y); for (int k = 0; k < 3; k++) e += 9 * (fabsf(b[k] - 1) + fabsf(a[k])); }
        if (e < 6 && lx <= -.99f && hx >= .99f) { Big *d = big_get(&L.cb[0]); TRACE("  copy %p -> %p\n", sb->key, d->key); if (d == sb) return; if (d == s_own || d == s_same) { if (d == s_own) s_own = sb; s_same = NULL; } if (s_same && s_same != d) big_keep(s_same == sb ? s_own : s_same, false); s_own = sb; s_same = d; big_new(d); s_gdraws++; return; }
    }
    if (sb && bl && sb->empty) return;                            // a see-through layer with nothing on it
    GTex *gt = NULL; if (sb) { if (sb != s_own && sb != s_same && !big_fill(sb)) { sb->skip = false; return; } if (!big_keep(sb, true)) return; } else if (s_pick && !(gt = gt_get(s_pick->unit, gt_key(s_pick, s_pick2 ? s_psh->p.sel : s_psh->p.one, 0)))) s_pick = NULL; s_gtx = gt; if (!s_pick) s_pick2 = NULL;
    GTex *gt2 = NULL; if (s_pick2 && !(gt2 = gt_get(s_pick2->unit, gt_key(s_pick2, s_psh->p.sel2, 0)))) s_pick2 = NULL;
    if (s_pick2) { probes(s_psh->p.mode & 8, gt->lo, gt->hi, s_psh->p.sel, gt2->lo, gt2->hi, s_psh->p.sel2); }
    if (!s_gorth && count > 6 && audit(c3, bl)) goto again;
    for (int i = 0; i < 18; i++) if (big_find(L.tex[1][i].img) && s_tx[1][i].ok) s_tx[1][i].ok = false;
    TRACE("  pick %d of tex %p sb %p saved %d\n", s_pick ? s_pick->unit : -1, s_pick ? L.tex[1][s_pick->unit].img : NULL, sb ? sb->key : NULL, sb ? sb->saved : -1);
    big_bind(&L.cb[0]); if (sb && !sb->saved) return; if (depth) big_depth(L.db.img);
    Mtx44 p; Mtx m; memset(p, 0, sizeof p); p[0][0] = p[1][1] = 1; if (s_gorth || s_gdiv) { p[2][2] = .5f; p[2][3] = -.5f; p[3][3] = 1; GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC); } else { p[2][2] = (1 - s_ga) / 2; p[2][3] = s_gb / 2; p[3][2] = -1; GX_LoadProjectionMtx(p, GX_PERSPECTIVE); }
    guMtxIdentity(m); GX_LoadPosMtxImm(m, GX_PNMTX0); GX_SetCurrentMtx(GX_PNMTX0); GX_SetViewport(s_vox - s_vsx, s_voy + s_vsy, s_vsx * 2, -s_vsy * 2, L.vp[4], L.vp[5]); GX_SetScissor(s_x0, s_y0, s_x1 - s_x0, s_y1 - s_y0); GX_SetCullMode(GX_CULL_NONE);
    bool test = depth && L.depthc & 2, wr = depth && L.depthc & 4; if (wr && color && count > 6) s_solid++; GX_SetZMode(test || wr, test ? k_cmp[L.depthc >> 4 & 7] : GX_ALWAYS, wr); GX_SetColorUpdate(color); GX_SetAlphaUpdate(GX_FALSE);
    u32 b0 = L.blend[0], cs = b0 & 31, cd = b0 >> 8 & 31; if (bl) { if (cs == 19 || cs == 20 || cd == 19 || cd == 20) { s_gfa = true; s_gconst = L.bcol[3]; } if ((b0 >> 5 & 7) == 4) GX_SetBlendMode(GX_BM_SUBTRACT, GX_BL_ONE, GX_BL_ONE, GX_LO_COPY); else GX_SetBlendMode(GX_BM_BLEND, k_fac(cs, true), k_fac(cd, false), GX_LO_COPY); } else GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
    if (sb && bl && sb->layer) GX_SetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_INVSRCCLR, GX_LO_COPY);       // black stands for see-through
    bool at = L.atest & 8; if (s_gcut) GX_SetAlphaCompare(GX_GEQUAL, 128, GX_AOP_AND, GX_ALWAYS, 0); else if (at) GX_SetAlphaCompare(k_cmp[L.atest & 7], clamp255(L.aref), GX_AOP_AND, GX_ALWAYS, 0); else GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0); GX_SetZCompLoc(!(s_gcut || at));
    GX_SetNumChans(2); GX_SetNumIndStages(0); GX_SetNumTevStages(2); GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE); GX_SetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(1); GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY); GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, s_pick ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0); GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);
    GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, s_pick ? GX_CC_TEXC : GX_CC_ZERO, GX_CC_RASC, GX_CC_ZERO); GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, s_pick ? GX_CA_TEXA : GX_CA_ZERO, GX_CA_RASA, GX_CA_ZERO); GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV); GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV); GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_RASA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV); GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, s_pick && s_gtx && !s_gtx->aonly && !s_gcut && s_psh->p.bent && s_psh->p.wide ? GX_CS_SCALE_4 : GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV); GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
    s_layer = 0; if (sb) big_tex(sb, GX_CLAMP); else if (s_pick) { gt_load(gt, s_pick, GX_TEXMAP0); if (s_pick2) { gt_load(gt2, s_pick2, GX_TEXMAP1); tev_two(s_psh->p.mode & 7, s_gfa ? 8 : s_psh->p.amode); } }
    GX_ClearVtxDesc(); GX_SetVtxDesc(GX_VA_POS, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR1, GX_DIRECT); GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_POS, GX_POS_XYZ, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0); if (s_pick2) { GX_SetVtxDesc(GX_VA_TEX1, GX_DIRECT); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_TEX1, GX_TEX_ST, GX_F32, 0); }
#ifdef PROF
    if (ns && !s_sure) { static const void *was[32]; static int nw; int k = 0; while (k < nw && was[k] != L.ps.prog) k++; if (k == nw && nw < 32) { was[nw++] = L.ps.prog; for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) for (u32 q = 0; q < s_psh->cf[i].n; q++) { Tex *t = &s_psh->cf[i].t[q]; Surf *f = &L.tex[1][t->unit]; SYS_Report("UNSURE %p n%u: op %x simple %d unit %d in %d%d%d%d out %d%d%d%d %08x %ux%u f%02x dim %d depth %d map %08x\n", L.ps.prog, (unsigned)count, t->op, t->simple, t->unit, t->in[0], t->in[1], t->in[2], t->in[3], t->out[0], t->out[1], t->out[2], t->out[3], (unsigned)f->img, f->w, f->h, f->fmt, f->dim, f->depth, (unsigned)f->map); } } }
    { static const void *seen[96]; static int ns; int k = 0; while (k < ns && seen[k] != L.ps.prog) k++; if (k == ns && ns < 96 && s_sure && color && s_pick) { seen[ns++] = L.ps.prog; Surf *f = s_pick ? &L.tex[1][s_pick->unit] : NULL; float a[4] = { 0 }, b[4] = { 0 }; if (s_pick) { corner(cv[0], k_white, b); corner(cv[0], k_black, a); }
        SYS_Report("PICK %p n%u of %d reads: unit %d %ux%u f%02x map %08x -> gx %ux%u f%x mips %d; cut %d pure %d bent %d flat %d a %.3f b %.3f; white %.2f %.2f %.2f %.2f black %.2f %.2f %.2f %.2f\n", L.ps.prog, (unsigned)count, ns, s_pick ? s_pick->unit : -1, f ? f->w : 0, f ? f->h : 0, f ? f->fmt : 0, f ? (unsigned)f->map : 0, gt ? gt->gw : 0, gt ? gt->gh : 0, gt ? gt->fmt : 0, gt ? gt->mips : 0, s_gcut, s_psh->p.pure, s_psh->p.bent, s_gorth, s_ga, s_gb, b[0], b[1], b[2], b[3], a[0], a[1], a[2], a[3]); } }
#endif
    cc_draw(ix, base, count); fifo_wait(); s_gdraws++; memset(s_vi, 255, sizeof s_vi);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT6, 3); for (int i = s_pick2 ? 27 : 21; i--; ) wgPipe->U32 = 0; GX_End();       // sends the state; no area
    u32 tr0 = s_gtris; (void)tr0; lin_start(count, type, ix, base, inst, true);
    s_tri = gtri; TIMED(3, primitives(mode, count, type, ix, base, inst)); s_tri = tri; s_lin.on = false;
#ifdef PROF
    if (s_pick2 && s_psh->p.sel2) { static u32 told; static const void *seen[40]; u32 q = 0; while (q < told && seen[q] != gt2->img) q++; if (q == told && told < 40) { seen[told++] = gt2->img;
        PVtx w = c3[0]; w.lit = false; light_(&w); Tx *x = &s_tx[1][s_pick2->unit]; if (!x->ok) tx_bind(1, s_pick2->unit); const Lv *l = &x->l[0]; float fu = w.u2 - floorf(w.u2), fv = w.v2 - floorf(w.v2), f[6]; fetch(x, l, fu * l->w, fv * l->h, 0, f); f[4] = 0; f[5] = 1;
        u32 gu = fu * gt2->gw, gv = fv * gt2->gh, off = gt2->fmt == GX_TF_I8 ? (gv >> 2) * ((gt2->gw + 7) & ~7) * 4 + (gu >> 3) * 32 + (gv & 3) * 8 + (gu & 7) : 0;
        SYS_Report("SEE2 %p mode %d sel %d: tex %08x f%02x map %08x kind %d gx f%x %ux%u mips %d lo %.2f hi %.2f; uv %.3f %.3f: soft %.2f %.2f %.2f %.2f gx %.2f; cm %08x ca %08x uv1 %.3f %.3f; srgb %d\n", L.ps.prog, s_psh->p.mode, s_psh->p.sel2, (unsigned)gt2->img, gt2->sfmt, (unsigned)gt2->map, x->kind, gt2->fmt, gt2->gw, gt2->gh, gt2->mips, gt2->lo[s_psh->p.sel2 - 1], gt2->hi[s_psh->p.sel2 - 1], w.u2, w.v2, f[x->m[0]], f[x->m[1]], f[x->m[2]], f[x->m[3]], ((u8 *)gt2->gx)[off] / 255.f, (unsigned)w.cm, (unsigned)w.ca, w.u, w.v, s_gsrgb); } }
    TRACE("  drawn %u of %u: flat %d div %d a %f b %f nudge %g; p %f %f %f %f; cut %d bent %d\n", (unsigned)(s_gtris - tr0), (unsigned)count, s_gorth, s_gdiv, s_ga, s_gb, s_gz, c3[0].p[0], c3[0].p[1], c3[0].p[2], c3[0].p[3], s_gcut, s_psh->p.bent);
#endif
#ifdef PROF
    { static u32 was, told; if (s_gbad > was && told++ < 24) SYS_Report("OFFZ %p n%u: %u corners, a %f b %f w %f..%f z %f..%f\n", L.ps.prog, (unsigned)count, (unsigned)(s_gbad - was), s_ga, s_gb, w0, w1, z0, z1); was = s_gbad; }
#endif
}
static void gx_stat(void) {
#ifdef PROF
    if (s_gdraws) SYS_Report("VTIME fetch %u shader %u light %u ms, gtri draws %u ms; %u vertices; triangles %u: outside %u, backs %u, tiny %u; early %u\n", (unsigned)PPCTicksToMs(s_vt[0]), (unsigned)PPCTicksToMs(s_vt[1]), (unsigned)PPCTicksToMs(s_vt[2]), (unsigned)PPCTicksToMs(s_vt[3]), (unsigned)s_nvs, (unsigned)s_vn[0], (unsigned)s_vn[1], (unsigned)s_vn[2], (unsigned)s_vn[3], (unsigned)s_nout); s_nout = 0; memset(s_vt, 0, sizeof s_vt); memset(s_vn, 0, sizeof s_vn);
#endif
    u32 n = 0, b = 0, sv = 0; for (int i = 0; i < NGT; i++) if (s_gt[i].gx) n++, b += s_gt[i].size; for (int i = 0; i < 6; i++) sv += s_big[i].save != NULL; if (s_gdraws) LOG("  GX: %u draws, %u triangles, %u off depth, %u formulas, textures %u ms, read back %u ms, waited for the GPU %u ms, %u corners; holds %u textures %u KB, %u copies; colours %u same %u kept %u new", (unsigned)s_gdraws, (unsigned)s_gtris, (unsigned)s_gbad, (unsigned)s_gfit, (unsigned)PPCTicksToMs(s_gtex), (unsigned)PPCTicksToMs(s_gpull), (unsigned)PPCTicksToMs(s_gwait), (unsigned)s_nvs, (unsigned)n, (unsigned)b >> 10, (unsigned)sv, (unsigned)s_csame, (unsigned)s_chit, (unsigned)s_cmiss); s_csame = s_chit = s_cmiss = 0; s_gdraws = s_gtris = s_gbad = s_gfit = 0; s_gtex = s_gpull = s_gwait = 0; s_nvs = 0; }
