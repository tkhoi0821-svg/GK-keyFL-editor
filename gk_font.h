/* Bộ chữ TrueType tự viết (lấy từ hub GK KeyFL): đọc glyf, rasterize có khử răng cưa.
 * Cần định nghĩa trước khi include: typedef C3 {float r,g,b} và blend(int x,int y,C3 c,float alpha). */
#ifndef GK_FONT_H
#define GK_FONT_H
static int utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s; int cp;
    if (p[0] < 0x80) { cp = p[0]; *s += 1; }
    else if ((p[0] & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); *s += 2; }
    else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); *s += 3; }
    else { cp = '?'; *s += 1; }
    return cp;
}
typedef struct { float x, y; uint8_t on; } Pt;
typedef struct { Pt *p; int n, cap; int *e; int nc, capc; } Outline;
typedef struct { uint8_t *d; size_t n; int ok; uint32_t glyf, loca, head, maxp, hhea, hmtx, cmap, cm_off; int cm_fmt, upm, locfmt, nglyph, nhm; } FontT;
static FontT F;
static char font_name[300];

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static int16_t bes16(const uint8_t *p) { return (int16_t)be16(p); }
static uint32_t fbe32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static int font_parse(uint8_t *d, size_t n_, int own, FontT *out) {
    long n = (long)n_;
    FontT g; memset(&g, 0, sizeof g); g.d = d; g.n = (size_t)n;
    uint32_t off = 0; if (!memcmp(d, "ttcf", 4)) off = fbe32(d + 12);
    if (off + 12 > g.n || (fbe32(d + off) != 0x00010000 && memcmp(d + off, "true", 4))) { if (own) free(d); return 0; }
    int nt = be16(d + off + 4);
    for (int i = 0; i < nt; i++) {
        const uint8_t *e = d + off + 12 + 16 * i; if ((size_t)(e - d) + 16 > g.n) break;
        uint32_t tag = fbe32(e), o = fbe32(e + 8); if (o >= g.n) continue;
        switch (tag) {
        case 0x676c7966: g.glyf = o; break; case 0x6c6f6361: g.loca = o; break; case 0x68656164: g.head = o; break;
        case 0x6d617870: g.maxp = o; break; case 0x68686561: g.hhea = o; break; case 0x686d7478: g.hmtx = o; break;
        case 0x636d6170: g.cmap = o; break; default: break;
        }
    }
    if (!g.glyf || !g.loca || !g.head || !g.maxp || !g.hhea || !g.hmtx || !g.cmap) { if (own) free(d); return 0; }
    g.upm = be16(d + g.head + 18); g.locfmt = bes16(d + g.head + 50); g.nglyph = be16(d + g.maxp + 4); g.nhm = be16(d + g.hhea + 34);
    if (g.upm < 16 || g.nglyph < 2 || g.nhm < 1) { if (own) free(d); return 0; }
    int ns = be16(d + g.cmap + 2), bests = -1;
    for (int i = 0; i < ns; i++) {
        const uint8_t *e = d + g.cmap + 4 + 8 * i; int pid = be16(e), eid = be16(e + 2); uint32_t so = g.cmap + fbe32(e + 4);
        if (so + 16 >= g.n) continue;
        int fmt = be16(d + so), sc = -1;
        if (pid == 3 && eid == 10 && fmt == 12) sc = 4; else if (pid == 3 && eid == 1 && fmt == 4) sc = 3; else if (pid == 0 && (fmt == 4 || fmt == 12)) sc = 2;
        if (sc > bests) { bests = sc; g.cm_off = so; g.cm_fmt = fmt; }
    }
    if (bests < 0) { if (own) free(d); return 0; }
    g.ok = 1; *out = g; return 1;
}
static int font_load(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 256 || n > 60 * 1024 * 1024) { fclose(f); return 0; }
    uint8_t *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return 0; }
    fclose(f);
    FontT g; if (!font_parse(d, (size_t)n, 1, &g)) return 0;
    F = g; snprintf(font_name, sizeof font_name, "%s", path); return 1;
}
static FontT FS[3];   /* 0 = chữ hệ thống (có tiếng Việt), 1 = Poppins Regular, 2 = Poppins Bold (nhúng) */
static void fsel(int i) { if (i == 0 || FS[i].ok) F = FS[i]; }

static int font_gid(int cp) {
    const uint8_t *t = F.d + F.cm_off;
    if (F.cm_fmt == 4) {
        if (cp > 0xFFFF) return 0;
        int segx2 = be16(t + 6), segs = segx2 / 2;
        const uint8_t *endc = t + 14, *startc = endc + segx2 + 2, *delta = startc + segx2, *ro = delta + segx2;
        for (int i = 0; i < segs; i++) {
            int e = be16(endc + 2 * i); if (cp > e) continue;
            int s = be16(startc + 2 * i); if (cp < s) return 0;
            int r = be16(ro + 2 * i), dl = bes16(delta + 2 * i);
            if (r == 0) return (cp + dl) & 0xFFFF;
            int g = be16(ro + 2 * i + r + 2 * (cp - s)); return g ? ((g + dl) & 0xFFFF) : 0;
        }
        return 0;
    }
    uint32_t ng = fbe32(t + 12);
    for (uint32_t i = 0; i < ng; i++) {
        const uint8_t *gr = t + 16 + 12 * i; uint32_t s = fbe32(gr), e = fbe32(gr + 4);
        if ((uint32_t)cp < s) return 0;
        if ((uint32_t)cp <= e) return (int)(fbe32(gr + 8) + (uint32_t)cp - s);
    }
    return 0;
}
static float font_adv(int gid) { int i = gid < F.nhm ? gid : F.nhm - 1; return (float)be16(F.d + F.hmtx + 4 * i); }
static int glyph_loc(int gid, const uint8_t **g, uint32_t *len) {
    if (gid < 0 || gid >= F.nglyph) return 0;
    uint32_t a, b;
    if (F.locfmt == 0) { a = be16(F.d + F.loca + 2 * gid) * 2u; b = be16(F.d + F.loca + 2 * gid + 2) * 2u; }
    else { a = fbe32(F.d + F.loca + 4 * gid); b = fbe32(F.d + F.loca + 4 * gid + 4); }
    if (b <= a + 10 || F.glyf + b > F.n) return 0;
    *g = F.d + F.glyf + a; *len = b - a; return 1;
}
static void ol_pt(Outline *o, float x, float y, int on) {
    if (o->n == o->cap) { o->cap = o->cap ? o->cap * 2 : 256; o->p = realloc(o->p, o->cap * sizeof(Pt)); }
    o->p[o->n].x = x; o->p[o->n].y = y; o->p[o->n].on = (uint8_t)on; o->n++;
}
static void ol_end(Outline *o) {
    if (o->nc == o->capc) { o->capc = o->capc ? o->capc * 2 : 32; o->e = realloc(o->e, o->capc * sizeof(int)); }
    o->e[o->nc++] = o->n;
}
static void ol_glyph(Outline *o, int gid, float ma, float mb, float mc, float md, float tx, float ty, int depth) {
    const uint8_t *g; uint32_t len; if (depth > 5 || !glyph_loc(gid, &g, &len)) return;
    int nc = bes16(g);
    if (nc >= 0) {
        if (nc == 0) return;
        const uint8_t *ends = g + 10, *lim = g + len;
        int np = be16(ends + 2 * (nc - 1)) + 1, il = be16(ends + 2 * nc);
        const uint8_t *p = ends + 2 * nc + 2 + il;
        uint8_t *fl = malloc(np); float *xs = malloc(np * sizeof(float)), *ys = malloc(np * sizeof(float));
        int i = 0, bad = 0;
        while (i < np && !bad) {
            if (p >= lim) { bad = 1; break; }
            uint8_t f = *p++; fl[i++] = f;
            if (f & 8) { if (p >= lim) { bad = 1; break; } int r = *p++; while (r-- > 0 && i < np) fl[i++] = f; }
        }
        int v = 0;
        for (i = 0; i < np && !bad; i++) {
            uint8_t f = fl[i];
            if (f & 2) { if (p >= lim) { bad = 1; break; } int dx = *p++; v += (f & 16) ? dx : -dx; }
            else if (!(f & 16)) { if (p + 1 >= lim) { bad = 1; break; } v += bes16(p); p += 2; }
            xs[i] = (float)v;
        }
        v = 0;
        for (i = 0; i < np && !bad; i++) {
            uint8_t f = fl[i];
            if (f & 4) { if (p >= lim) { bad = 1; break; } int dy = *p++; v += (f & 32) ? dy : -dy; }
            else if (!(f & 32)) { if (p + 1 >= lim) { bad = 1; break; } v += bes16(p); p += 2; }
            ys[i] = (float)v;
        }
        if (!bad) {
            int s = 0;
            for (int c = 0; c < nc; c++) {
                int e = be16(ends + 2 * c) + 1; if (e > np) break;
                for (i = s; i < e; i++) ol_pt(o, ma * xs[i] + mc * ys[i] + tx, mb * xs[i] + md * ys[i] + ty, fl[i] & 1);
                ol_end(o); s = e;
            }
        }
        free(fl); free(xs); free(ys);
    } else {
        const uint8_t *p = g + 10, *lim = g + len; int flags;
        do {
            if (p + 4 > lim) return;
            flags = be16(p); int gi = be16(p + 2); p += 4; float dx = 0, dy = 0;
            if (flags & 1) { if (p + 4 > lim) return; if (flags & 2) { dx = bes16(p); dy = bes16(p + 2); } p += 4; }
            else { if (p + 2 > lim) return; if (flags & 2) { dx = (int8_t)p[0]; dy = (int8_t)p[1]; } p += 2; }
            float a = 1, b = 0, c = 0, d = 1;
            if (flags & 8) { if (p + 2 > lim) return; a = d = bes16(p) / 16384.f; p += 2; }
            else if (flags & 0x40) { if (p + 4 > lim) return; a = bes16(p) / 16384.f; d = bes16(p + 2) / 16384.f; p += 4; }
            else if (flags & 0x80) { if (p + 8 > lim) return; a = bes16(p) / 16384.f; b = bes16(p + 2) / 16384.f; c = bes16(p + 4) / 16384.f; d = bes16(p + 6) / 16384.f; p += 8; }
            ol_glyph(o, gi, ma * a + mc * b, mb * a + md * b, ma * c + mc * d, mb * c + md * d, ma * dx + mc * dy + tx, mb * dx + md * dy + ty, depth + 1);
        } while (flags & 0x20);
    }
}
/* cộng dồn diện tích có dấu theo từng dòng (thuật toán kiểu font-rs) */
static void acc_line(float *a, int stride, int w, int h, float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    float dir = 1; if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
    float dxdy = (x1 - x0) / (y1 - y0), x = x0; int ys = (int)floorf(y0);
    if (y0 < 0) { x -= y0 * dxdy; ys = 0; }
    int ye = (int)ceilf(y1); if (ye > h) ye = h;
    for (int y = ys; y < ye; y++) {
        float *row = a + (size_t)y * stride;
        float dy = fminf((float)(y + 1), y1) - fmaxf((float)y, y0), xn = x + dxdy * dy, d = dy * dir;
        float xa = x < xn ? x : xn, xb = x < xn ? xn : x;
        xa = clampf(xa, 0, (float)w); xb = clampf(xb, 0, (float)w);
        float xaf = floorf(xa); int xai = (int)xaf; float xbc = ceilf(xb); int xbi = (int)xbc;
        if (xbi <= xai + 1) { float xmf = 0.5f * (xa + xb) - xaf; row[xai] += d - d * xmf; row[xai + 1] += d * xmf; }
        else {
            float s = 1.f / (xb - xa), xf = xa - xaf, a0 = 0.5f * s * (1 - xf) * (1 - xf), xbf = xb - xbc + 1, am = 0.5f * s * xbf * xbf;
            row[xai] += d * a0;
            if (xbi == xai + 2) row[xai + 1] += d * (1 - a0 - am);
            else {
                float a1 = s * (1.5f - xf); row[xai + 1] += d * (a1 - a0);
                for (int xi = xai + 2; xi < xbi - 1; xi++) row[xi] += d * s;
                float a2 = a1 + (xbi - xai - 3) * s; row[xbi - 1] += d * (1 - a2 - am);
            }
            row[xbi] += d * am;
        }
        x = xn;
    }
}
static void raster_contour(float *acc, int stride, int w, int h, const Pt *p, int n, float sc, float dx, float dy, float x0, float top) {
    if (n < 2) return;
    Pt *L = malloc(sizeof(Pt) * (n * 2 + 2)); int m = 0;
    for (int i = 0; i < n; i++) {
        Pt a = p[i], b = p[(i + 1) % n]; L[m++] = a;
        if (!a.on && !b.on) { Pt mid = {(a.x + b.x) * .5f, (a.y + b.y) * .5f, 1}; L[m++] = mid; }
    }
    int s = -1; for (int i = 0; i < m; i++) if (L[i].on) { s = i; break; }
    if (s < 0) { free(L); return; }
#define PX(P_) ((P_).x * sc + dx - x0)
#define PY(P_) (top - ((P_).y * sc + dy))
    Pt cur = L[s];
    for (int k = 1; k <= m;) {
        Pt a = L[(s + k) % m];
        if (a.on) { acc_line(acc, stride, w, h, PX(cur), PY(cur), PX(a), PY(a)); cur = a; k++; }
        else {
            Pt b = L[(s + k + 1) % m];
            float len = fabsf(PX(a) - PX(cur)) + fabsf(PY(a) - PY(cur)) + fabsf(PX(b) - PX(a)) + fabsf(PY(b) - PY(a));
            int ns = clampf(len / 3.f + 2, 4, 24), i;
            float lx = PX(cur), ly = PY(cur);
            for (i = 1; i <= ns; i++) {
                float t = (float)i / ns, u = 1 - t;
                float qx = u * u * PX(cur) + 2 * u * t * PX(a) + t * t * PX(b), qy = u * u * PY(cur) + 2 * u * t * PY(a) + t * t * PY(b);
                acc_line(acc, stride, w, h, lx, ly, qx, qy); lx = qx; ly = qy;
            }
            cur = b; k += 2;
        }
    }
    free(L);
}
typedef struct { uint8_t *bm; int w, h, ox, oy, gid, px4, phase, bold, used; const uint8_t *fd; } GBmp;
#define GC_N 2048
static GBmp gcache[GC_N];
static uint8_t gamma_lut[256];

static void make_bmp(GBmp *b, int gid, float px, int ph, int bold) {
    float sc = px / F.upm; const uint8_t *g; uint32_t len; b->w = b->h = 0; b->bm = NULL;
    if (!glyph_loc(gid, &g, &len)) return;
    float xmin = bes16(g + 2), ymin = bes16(g + 4), xmax = bes16(g + 6), ymax = bes16(g + 8);
    int x0 = (int)floorf(xmin * sc) - 3, top = (int)ceilf(ymax * sc) + 3, bot = (int)floorf(ymin * sc) - 3, xr = (int)ceilf(xmax * sc) + 4;
    int w = xr - x0, h = top - bot; if (w <= 0 || h <= 0 || w > 600 || h > 600) return;
    Outline o; memset(&o, 0, sizeof o); ol_glyph(&o, gid, 1, 0, 0, 1, 0, 0, 0);
    int stride = w + 3; float *acc = malloc((size_t)stride * h * sizeof(float)); uint8_t *bm = calloc((size_t)w * h, 1);
    float bo = px * 0.028f; int passes = bold ? 3 : 1;
    float offx[3] = {0, bo, bo * 0.5f}, offy[3] = {0, 0, bo * 0.6f};
    for (int ps = 0; ps < passes; ps++) {
        memset(acc, 0, (size_t)stride * h * sizeof(float));
        int s = 0;
        for (int c = 0; c < o.nc; c++) { raster_contour(acc, stride, w, h, o.p + s, o.e[c] - s, sc, ph / 4.f + offx[ps], offy[ps], (float)x0, (float)top); s = o.e[c]; }
        for (int y = 0; y < h; y++) {
            float a = 0; const float *row = acc + (size_t)y * stride;
            for (int x = 0; x < w; x++) { a += row[x]; float cv = fabsf(a); if (cv > 1) cv = 1; uint8_t v = (uint8_t)(cv * 255.f + .5f); if (v > bm[y * w + x]) bm[y * w + x] = v; }
        }
    }
    free(acc); free(o.p); free(o.e);
    b->bm = bm; b->w = w; b->h = h; b->ox = x0; b->oy = -top;
}
static GBmp *glyph_get(int gid, float px, int ph, int bold) {
    int px4 = (int)(px * 4 + .5f);
    unsigned hs = ((unsigned)gid * 2654435761u + (unsigned)px4 * 40503u + (unsigned)ph * 977u + (unsigned)bold * 131u + (unsigned)((uintptr_t)F.d >> 4) * 7919u) % GC_N;
    for (int i = 0; i < 8; i++) {
        GBmp *b = &gcache[(hs + i) % GC_N];
        if (b->used && b->gid == gid && b->px4 == px4 && b->phase == ph && b->bold == bold && b->fd == F.d) return b;
        if (!b->used) { make_bmp(b, gid, px, ph, bold); b->used = 1; b->gid = gid; b->px4 = px4; b->phase = ph; b->bold = bold; b->fd = F.d; return b; }
    }
    GBmp *b = &gcache[hs]; free(b->bm); make_bmp(b, gid, px, ph, bold); b->used = 1; b->gid = gid; b->px4 = px4; b->phase = ph; b->bold = bold; b->fd = F.d; return b;
}
static int cp_gid(int cp) { int g = font_gid(cp); if (!g && cp != ' ' && cp != 0xA0) g = font_gid('?'); return g; }
static float fnt_w(const char *s, float px, int bold) {
    float sc = px / F.upm, w = 0;
    while (*s) { int cp = utf8_next(&s); w += font_adv(cp_gid(cp)) * sc + (bold ? px * 0.03f : 0); }
    return w;
}
static float fnt_draw(float x, float by, float px, const char *s, C3 c, float a, int bold) {
    float sc = px / F.upm; int iby = (int)floorf(by + .5f);
    while (*s) {
        int cp = utf8_next(&s), gid = cp_gid(cp), ix = (int)floorf(x), ph = (int)((x - ix) * 4);
        if (ph > 3) ph = 3;
        GBmp *b = glyph_get(gid, px, ph, bold);
        if (b->bm) for (int r = 0; r < b->h; r++) for (int q = 0; q < b->w; q++) {
            uint8_t cv = b->bm[r * b->w + q]; if (cv) blend(ix + b->ox + q, iby + b->oy + r, c, a * gamma_lut[cv] * (1.f / 255.f));
        }
        x += font_adv(gid) * sc + (bold ? px * 0.03f : 0);
    }
    return x;
}
static void font_setup(const unsigned char *reg, unsigned nreg, const unsigned char *bold, unsigned nbold) {
    for (int i = 0; i < 256; i++) gamma_lut[i] = (uint8_t)(powf(i / 255.f, 0.82f) * 255.f + .5f);
    font_parse((uint8_t *)reg, nreg, 0, &FS[1]); font_parse((uint8_t *)bold, nbold, 0, &FS[2]);
}
#endif
