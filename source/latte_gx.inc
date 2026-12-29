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
typedef struct { const u8 *img; u32 ver, map, used, size; u16 w, h, gw, gh; u8 fmt, mips, sfmt, z; bool stale, check, aonly; float lo[4], hi[4]; u32 sum; void *gx; } GTex;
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
static void gt_level(Tx *t, const Lv *l, u8 fmt, u32 gw, u32 gh, u32 step, u8 *o, bool aonly, u32 z) {
    if (fmt == GX_TF_CMPR) {
        for (u32 y = 0; y < gh; y += 8) for (u32 x = 0; x < gw; x += 8) for (int k = 0; k < 4; k++, o += 8) {
            u32 bx = x / 4 + (k & 1), by = y / 4 + (k >> 1); if (bx * 4 >= (u32)l->w) bx = (l->w - 1) / 4; if (by * 4 >= (u32)l->h) by = (l->h - 1) / 4; const u8 *q = tiled(t, l, bx, by);
            o[0] = q[1]; o[1] = q[0]; o[2] = q[3]; o[3] = q[2]; u32 v = *(const u32 *)(q + 4); v = (v & 0x33333333) << 2 | (v >> 2 & 0x33333333); *(u32 *)(o + 4) = (v & 0x0f0f0f0f) << 4 | (v >> 4 & 0x0f0f0f0f); }
        return;
    }
    u32 bw = fmt == GX_TF_I8 || fmt == GX_TF_I4 ? 8 : 4, th = fmt == GX_TF_I4 ? 8 : 4; bool id = t->ident;
    for (u32 y = 0; y < gh; y += th) for (u32 x = 0; x < gw; x += bw) for (u32 j = 0; j < th; j++) for (u32 i = 0; i < bw; i++) {
        u32 sx = (x + i) * step, sy = (y + j) * step; if (sx >= (u32)l->w) sx = l->w - 1; if (sy >= (u32)l->h) sy = l->h - 1; u8 c[6]; const u8 *q;
        switch (t->kind) {
        case K_BC: q = tiled(t, l, sx >> 2, sy >> 2); if (z) q += texel_off(t->s, sx >> 2, sy >> 2, z, t->bpp) - (q - l->img);
            if (step == 2 && aonly) { q = bcfetch(q, t->s->fmt, 0, false); u32 k = (sx & 2) | (sy & 2) << 2, ch = t->m[3]; c[0] = c[1] = c[2] = c[3] = (q[k * 4 + ch] + q[k * 4 + 4 + ch] + q[k * 4 + 16 + ch] + q[k * 4 + 20 + ch] + 2) >> 2; q = c; break; }
            q = bcfetch(q, t->s->fmt, (sx & 3) | (sy & 3) << 2, t->s->flags & 2); break;
        case K_RGBA: q = tiled(t, l, sx, sy); break;
        case K_R8: q = tiled(t, l, sx, sy); c[0] = q[0]; c[1] = c[2] = 0; c[3] = 255; q = c; break;
        case K_RG8: q = tiled(t, l, sx, sy); c[0] = q[0]; c[1] = q[1]; c[2] = 0; c[3] = 255; q = c; break;
        case K_T8: q = (const u8 *)t->t->px + (sy * t->t->sw + sx) * 4; break;
        default: { float f[4]; fetch(t, l, sx, sy, 0, f); for (int k = 0; k < 4; k++) c[k] = clamp255(f[k]); q = c; }
        }
        u8 r[6]; if (id) memcpy(r, q, 4); else { memcpy(r, q, 4); r[4] = 0; r[5] = 255; u8 z[4]; for (int k = 0; k < 4; k++) z[k] = r[t->m[k]]; memcpy(r, z, 4); }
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
    bool mono = x->m[0] == x->m[1] && x->m[1] == x->m[2], aonly = mono && x->m[0] == 5 && x->m[3] < 4, one = aonly || (mono && x->m[3] == x->m[0]);
    u8 fmt = tg ? GX_TF_RGB5A3 : s->fmt == 0x31 && x->ident && x->kind == K_BC ? GX_TF_CMPR : one ? GX_TF_I8 : mono ? GX_TF_IA8 : s->fmt == 1 || s->fmt == 0x34 ? GX_TF_I8 : s->fmt == 7 || s->fmt == 0x35 ? GX_TF_IA8 : GX_TF_RGB5A3;
    #define BYTES(w, h) (fmt == GX_TF_CMPR || fmt == GX_TF_I4 ? (w) * (h) / 2 : fmt == GX_TF_I8 ? (w) * (h) : (w) * (h) * 2)
    #define PADW(w) (fmt == GX_TF_CMPR || fmt == GX_TF_I8 || fmt == GX_TF_I4 ? ((w) + 7) & ~7 : ((w) + 3) & ~3)
    #define PADH(h) (fmt == GX_TF_CMPR || fmt == GX_TF_I4 ? ((h) + 7) & ~7 : ((h) + 3) & ~3)
    int l0 = 0; u32 step = 1, w0 = s->w; while (l0 + 1 < x->nlev && (x->l[l0].w > 256 || x->l[l0].h > 256 || BYTES(x->l[l0].w, x->l[l0].h) > 70000)) l0++;
    if (fmt == GX_TF_I8 && BYTES(x->l[l0].w, x->l[l0].h) > 270000) fmt = GX_TF_I4;       // fonts
    if (s->dim == 5 && aonly && w0 >= 1024) step = 2;
    while (fmt != GX_TF_CMPR && fmt != GX_TF_I4 && BYTES(x->l[l0].w / step, x->l[l0].h / step) > 270000) step *= 2; if (x->l[l0].w > 1024 || x->l[l0].h > 1024) { if (fmt == GX_TF_CMPR) fmt = GX_TF_RGB5A3; while (x->l[l0].w / step > 1024 || x->l[l0].h / step > 1024 || BYTES(x->l[l0].w / step, x->l[l0].h / step) > 540000) step *= 2; }
    u32 w = x->l[l0].w / step, h = x->l[l0].h / step; if (!w) w = 1; if (!h) h = 1; bool pot = !(w & (w - 1)) && !(h & (h - 1)); u32 n = 0; int k = 0;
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
static void light(PVtx *v) {
    if (v->lit) return; v->lit = true; float a[4], b[4]; bool bent = s_pick && s_psh->bent && s_gtx && !s_gtx->aonly && !s_gcut; s_pu = s_pv_ = s_pz = 0; corner(v, bent ? s_gtx->hi : k_white, b); v->u = s_pu; v->v = s_pv_; v->layer = s_pick && L.tex[1][s_pick->unit].dim == 5 && s_pz > 0 ? (int)(s_pz + .5f) : 0; if (v->layer && v->layer >= L.tex[1][s_pick->unit].depth) v->layer = 0;
    if (s_pick && s_psh->pure && !s_gcut) memset(a, 0, 16); else if (s_pick) { corner(v, bent ? s_gtx->lo : k_black, a); if (s_gcut) { a[3] = 0; b[3] = 1; } } else { memcpy(a, b, 16); memset(b, 0, 16); goto out; }
    if (bent) { for (int i = 0; i < 4; i++) { float l = s_gtx->lo[i], h = s_gtx->hi[i], m = (l + h) / 2, o = (a[i] + b[i]) / 2; b[i] = (b[i] - a[i]) / (h - l); if (b[i] < 0) b[i] = 0; if (b[i] > 2) b[i] = 2; a[i] = o - b[i] * m; if (a[i] < 0) { a[i] = 0; b[i] = o / m; } } }
    else for (int i = 0; i < 4; i++) { b[i] = (b[i] - a[i]); if (b[i] < 0) { a[i] += b[i] * .5f; b[i] = 0; } }
    out: for (int i = 0; i < 4; i++) { a[i] *= .5f; b[i] *= .5f; } if (s_gfa) { a[3] = s_gconst * .5f; b[3] = 0; } v->cm = pack(b); v->ca = pack(a);
}
// The queue to the GPU holds 256 KB. libogc stops a full one by pausing the thread that
// started GX, which is not the one that draws: so look before it fills.
static u64 s_gwait;
static u32 fifo_fill(void) { volatile u16 *cp = (volatile u16 *)0xCC000000; return cp[25] << 16 | cp[24]; }
static void fifo_wait(void) { if (fifo_fill() < 150 * 1024) return; u64 t = PPCGetTickCount(); while (fifo_fill() >= 100 * 1024) for (int i = 0; i < 500; i++) asm volatile("nop"); s_gwait += PPCGetTickCount() - t; }
static inline void emit(PVtx *v) {
    if (s_gdiv) { float iw = 1 / v->p[3]; wgPipe->F32 = v->p[0] * iw; wgPipe->F32 = v->p[1] * iw; wgPipe->F32 = v->p[2] * iw + s_gz; wgPipe->U32 = v->cm; wgPipe->U32 = v->ca; wgPipe->F32 = v->u; wgPipe->F32 = v->v; return; }
    if (!s_gorth && fabsf(v->p[3] * s_ga + s_gb - v->p[2]) > 1e-3f * fabsf(v->p[3])) s_gbad++; wgPipe->F32 = v->p[0]; wgPipe->F32 = v->p[1]; wgPipe->F32 = s_gorth ? v->p[2] : -v->p[3]; wgPipe->U32 = v->cm; wgPipe->U32 = v->ca; wgPipe->F32 = v->u; wgPipe->F32 = v->v; }
static int s_layer = -1; static bool s_begin;                  // fonts: many sheets in one texture, GX gets those in use
static void gt_load(const GTex *gt) {
    static const u8 wm[8] = { GX_REPEAT, GX_MIRROR, GX_CLAMP, GX_MIRROR, GX_CLAMP, GX_MIRROR, GX_CLAMP, GX_MIRROR }; u32 sm = L.smp[1][s_pick->su][0]; GXTexObj o; bool px = !(gt->gw & (gt->gw - 1)), py = !(gt->gh & (gt->gh - 1)), mip = gt->mips > 1;
    GX_InitTexObj(&o, gt->gx, gt->gw, gt->gh, gt->fmt, px ? wm[sm & 7] : GX_CLAMP, py ? wm[sm >> 3 & 7] : GX_CLAMP, mip); GX_InitTexObjLOD(&o, mip ? GX_LIN_MIP_LIN : GX_LINEAR, GX_LINEAR, 0, mip ? gt->mips - 1 : 0, 0, GX_FALSE, mip, GX_ANISO_1); GX_LoadTexObj(&o, GX_TEXMAP0); s_begin = true;
}
static void gtri(const PVtx *a, const PVtx *b, const PVtx *c) {
    float aw = a->p[3], bw = b->p[3], cw = c->p[3];
    for (int k = 0; k < 2; k++) if ((a->p[k] > aw && b->p[k] > bw && c->p[k] > cw) || (a->p[k] < -aw && b->p[k] < -bw && c->p[k] < -cw)) return;
    if ((a->p[2] > aw && b->p[2] > bw && c->p[2] > cw) || (a->p[2] < -aw && b->p[2] < -bw && c->p[2] < -cw)) return;
    if (aw > EPS && bw > EPS && cw > EPS) {
        const SV *p = &a->s, *q = &b->s, *r = &c->s; float ar = (q->x - p->x) * (r->y - p->y) - (r->x - p->x) * (q->y - p->y); if (!(fabsf(ar) > 1e-6f)) return;
        bool ccw = ar < 0, front = (L.poly >> 2 & 1) ? !ccw : ccw; if (front ? L.poly & 1 : L.poly & 2) return;
        float x0 = fminf(p->x, fminf(q->x, r->x)), x1 = fmaxf(p->x, fmaxf(q->x, r->x)), y0 = fminf(p->y, fminf(q->y, r->y)), y1 = fmaxf(p->y, fmaxf(q->y, r->y));
        if (x0 >= s_x1 || y0 >= s_y1 || x1 <= s_x0 || y1 <= s_y0) return; if (x0 > -9999 && x1 < 9999 && y0 > -9999 && y1 < 9999 && (ifloor(x0 - .45f) == ifloor(x1 - .55f) || ifloor(y0 - .45f) == ifloor(y1 - .55f))) return;       // between the pixels
    }
    else if (s_gdiv) return;
    light((PVtx *)a); light((PVtx *)b); light((PVtx *)c); if (!(++s_gtris & 127)) fifo_wait();
    if (a->layer != s_layer) { GTex *t = gt_get(s_pick->unit, a->layer); if (!t) return; s_layer = a->layer; gt_load(t); }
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
    Tex *best = NULL, *first = NULL; float bs = 0; bool cut = false; int n = 0; float b0[4];
    for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) for (u32 k = 0; k < s_psh->cf[i].n; k++) {
        Tex *t = &s_psh->cf[i].t[k]; Surf *f = &L.tex[1][t->unit]; if (deep(f) && L.db.img && big_ok(&L.cb[0]) && f->w >= 960) return false; if (!t->simple || !f->img || (f->dim != 1 && f->dim != 5)) continue;
        Tx *x = &s_tx[1][t->unit]; if (!x->ok) tx_bind(1, t->unit); if (x->kind == K_TZ || x->kind == K_TW) continue; n++; if (!first) first = t;
        float s = 0, a[4], b[4]; bool c = false; s_pick = t; for (int j = 0; j < 3; j++) { corner(v[j], k_white, a); bool k1 = s_kill; corner(v[j], k_black, b); if (!k1 && s_kill) c = true; for (int q = 0; q < 4; q++) s += fabsf(a[q] - b[q]) * (q == 3 ? .5f : 1); if (c) s += 1; }
        if (s > 0) s *= vary(t); if (s > bs) { bs = s; best = t; cut = c; }
    }
    s_sure = bs > .05f; if (!best) best = first; s_pick = best; s_psh->pick = best; s_psh->cut = cut; s_psh->pure = best && bs > .05f; if (best) for (int j = 0; j < 3; j++) { corner(v[j], k_black, b0); for (int q = 0; q < 4; q++) if (b0[q] > .012f) s_psh->pure = false; }
    s_psh->bent = false; if (best) { Tx *x = &s_tx[1][best->unit]; if (x->kind != K_ANY) { float lo[4], hi[4], w[4], a[4], b[4]; stats(x, lo, hi); for (int j = 0; j < 3; j++) { corner(v[j], k_white, w); corner(v[j], k_black, b0); corner(v[j], lo, a); corner(v[j], hi, b); for (int q = 0; q < 4; q++) if (fabsf(a[q] - b0[q] - (w[q] - b0[q]) * lo[q]) > .04f || fabsf(b[q] - b0[q] - (w[q] - b0[q]) * hi[q]) > .04f) s_psh->bent = true; } } }
    return true;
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
    s_pick = NULL; s_gcut = s_gfa = false; bool bl = L.colorc >> 8 & 1; int ns = 0; if (color) { for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) ns += s_psh->cf[i].n; }
    const PVtx *cv[3] = { &c3[0], &c3[1], &c3[2] };
    if (ns) { if (count <= 6) s_psh->pickat = 0; if (!s_psh->pickat || s_frame - s_psh->pickat > 900) { if (!choose(cv)) return; s_psh->pickat = !s_sure ? 0 : s_frame ? s_frame : 1; } s_pick = s_psh->pick; s_gcut = s_psh->cut; if (s_pick && !L.tex[1][s_pick->unit].img) s_pick = NULL; }
    Big *sb = s_pick ? big_find(L.tex[1][s_pick->unit].img) : NULL;
    if (sb && count <= 6 && !bl && !depth && (sb == s_own || sb == s_same)) {
        float a[4], b[4], lx = 9, hx = -9, e = 0; for (int i = 0; i < 3; i++) { corner(cv[i], k_white, b); float u = s_pu, v = s_pv_; corner(cv[i], k_black, a); lx = fminf(lx, c3[i].p[0]); hx = fmaxf(hx, c3[i].p[0]); e += fabsf(u * 640 - c3[i].s.x) + fabsf(v * 480 - c3[i].s.y); for (int k = 0; k < 3; k++) e += 9 * (fabsf(b[k] - 1) + fabsf(a[k])); }
        if (e < 6 && lx <= -.99f && hx >= .99f) { Big *d = big_get(&L.cb[0]); TRACE("  copy %p -> %p\n", sb->key, d->key); if (d == sb) return; if (d == s_own || d == s_same) { if (d == s_own) s_own = sb; s_same = NULL; } if (s_same && s_same != d) big_keep(s_same == sb ? s_own : s_same, false); s_own = sb; s_same = d; big_new(d); s_gdraws++; return; }
    }
    if (sb && bl && sb->empty) return;                            // a see-through layer with nothing on it
    GTex *gt = NULL; if (sb) { if (sb != s_own && sb != s_same && !big_fill(sb)) { sb->skip = false; return; } if (!big_keep(sb, true)) return; } else if (s_pick && !(gt = gt_get(s_pick->unit, 0))) s_pick = NULL; s_gtx = gt;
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
    GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV); GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_RASA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV); GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV); GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
    s_layer = 0; if (sb) big_tex(sb, GX_CLAMP); else if (s_pick) gt_load(gt);
    GX_ClearVtxDesc(); GX_SetVtxDesc(GX_VA_POS, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT); GX_SetVtxDesc(GX_VA_CLR1, GX_DIRECT); GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_POS, GX_POS_XYZ, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
#ifdef PROF
    if (ns && !s_sure) { static const void *was[32]; static int nw; int k = 0; while (k < nw && was[k] != L.ps.prog) k++; if (k == nw && nw < 32) { was[nw++] = L.ps.prog; for (int i = 0; i < s_psh->ncf; i++) if (s_psh->cf[i].type == C_TEX) for (u32 q = 0; q < s_psh->cf[i].n; q++) { Tex *t = &s_psh->cf[i].t[q]; Surf *f = &L.tex[1][t->unit]; SYS_Report("UNSURE %p n%u: op %x simple %d unit %d in %d%d%d%d out %d%d%d%d %08x %ux%u f%02x dim %d depth %d map %08x\n", L.ps.prog, (unsigned)count, t->op, t->simple, t->unit, t->in[0], t->in[1], t->in[2], t->in[3], t->out[0], t->out[1], t->out[2], t->out[3], (unsigned)f->img, f->w, f->h, f->fmt, f->dim, f->depth, (unsigned)f->map); } } }
    { static const void *seen[96]; static int ns; int k = 0; while (k < ns && seen[k] != L.ps.prog) k++; if (k == ns && ns < 96 && s_sure && color && s_pick) { seen[ns++] = L.ps.prog; Surf *f = s_pick ? &L.tex[1][s_pick->unit] : NULL; float a[4] = { 0 }, b[4] = { 0 }; if (s_pick) { corner(cv[0], k_white, b); corner(cv[0], k_black, a); }
        SYS_Report("PICK %p n%u of %d reads: unit %d %ux%u f%02x map %08x -> gx %ux%u f%x mips %d; cut %d pure %d bent %d flat %d a %.3f b %.3f; white %.2f %.2f %.2f %.2f black %.2f %.2f %.2f %.2f\n", L.ps.prog, (unsigned)count, ns, s_pick ? s_pick->unit : -1, f ? f->w : 0, f ? f->h : 0, f ? f->fmt : 0, f ? (unsigned)f->map : 0, gt ? gt->gw : 0, gt ? gt->gh : 0, gt ? gt->fmt : 0, gt ? gt->mips : 0, s_gcut, s_psh->pure, s_psh->bent, s_gorth, s_ga, s_gb, b[0], b[1], b[2], b[3], a[0], a[1], a[2], a[3]); } }
#endif
    fifo_wait(); s_gdraws++; memset(s_vi, 255, sizeof s_vi);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT6, 3); for (int i = 0; i < 21; i++) wgPipe->U32 = 0; GX_End();       // sends the state; no area
    u32 tr0 = s_gtris; (void)tr0; s_tri = gtri; primitives(mode, count, type, ix, base, inst); s_tri = tri;
#ifdef PROF
    TRACE("  drawn %u of %u: flat %d div %d a %f b %f nudge %g; p %f %f %f %f; cut %d bent %d\n", (unsigned)(s_gtris - tr0), (unsigned)count, s_gorth, s_gdiv, s_ga, s_gb, s_gz, c3[0].p[0], c3[0].p[1], c3[0].p[2], c3[0].p[3], s_gcut, s_psh->bent);
#endif
#ifdef PROF
    { static u32 was, told; if (s_gbad > was && told++ < 24) SYS_Report("OFFZ %p n%u: %u corners, a %f b %f w %f..%f z %f..%f\n", L.ps.prog, (unsigned)count, (unsigned)(s_gbad - was), s_ga, s_gb, w0, w1, z0, z1); was = s_gbad; }
#endif
}
static void gx_stat(void) { u32 n = 0, b = 0, sv = 0; for (int i = 0; i < NGT; i++) if (s_gt[i].gx) n++, b += s_gt[i].size; for (int i = 0; i < 6; i++) sv += s_big[i].save != NULL; if (s_gdraws) LOG("  GX: %u draws, %u triangles, %u off depth, %u formulas, textures %u ms, read back %u ms, waited for the GPU %u ms, %u corners; holds %u textures %u KB, %u copies", (unsigned)s_gdraws, (unsigned)s_gtris, (unsigned)s_gbad, (unsigned)s_gfit, (unsigned)PPCTicksToMs(s_gtex), (unsigned)PPCTicksToMs(s_gpull), (unsigned)PPCTicksToMs(s_gwait), (unsigned)s_nvs, (unsigned)n, (unsigned)b >> 10, (unsigned)sv); s_gdraws = s_gtris = s_gbad = s_gfit = 0; s_gtex = s_gpull = s_gwait = 0; s_nvs = 0; }
