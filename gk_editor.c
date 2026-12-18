/* GK KeyFL Editor 0.1 - editor 2D bằng C thuần (lõi không cần thư viện; cửa sổ dùng SDL3 khi build với -DGK_SDL3).
 * Định dạng .gkproj v1: xem FORMAT.md. Giấy phép MIT. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>
#ifdef GK_SDL3
#include <SDL3/SDL.h>
#endif
#if defined(__has_include)
#if __has_include("stb_truetype.h")
#define GK_HAVE_TTF
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#endif
#endif
#if defined(__has_include)
#if __has_include("stb_image.h")
#define GK_HAVE_IMG
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "stb_image.h"
#endif
#endif
#define GK_VERSION "0.27.0"
typedef uint32_t u32; typedef uint8_t u8;

/* ================= tài liệu ================= */
#define MAXL 16
#define UNDOMAX 32
typedef struct { char name[32]; u32 *px; int vis; } Layer;
typedef struct { char type[4]; u32 len; u8 *data; } Chunk;
typedef struct { int w, h, n, cur; Layer l[MAXL]; Chunk *ext; int next; } Doc;
typedef struct { int layer; u32 *px; } Snap;
static Doc D; static Snap us[UNDOMAX], rs[UNDOMAX]; static int un, rn;
static u32 *comp; static int comp_dirty = 1;

static u32 over(u32 d, u32 s) {
    int sa = s >> 24; if (sa == 255) return s; if (!sa) return d;
    int da = d >> 24, oa = sa + da * (255 - sa) / 255; if (!oa) return 0;
#define CH(sh) ((u32)((((s >> sh) & 255) * sa * 255 + ((d >> sh) & 255) * da * (255 - sa)) / (oa * 255)))
    return ((u32)oa << 24) | (CH(16) << 16) | (CH(8) << 8) | CH(0);
#undef CH
}
static void snap_free(Snap *s, int *n) { for (int i = 0; i < *n; i++) free(s[i].px); *n = 0; }
static void undo_clear(void) { snap_free(us, &un); snap_free(rs, &rn); }
static void doc_free(Doc *d) {
    for (int i = 0; i < d->n; i++) free(d->l[i].px);
    for (int i = 0; i < d->next; i++) free(d->ext[i].data);
    free(d->ext); memset(d, 0, sizeof *d);
}
static int layer_add(Doc *d, const char *name, u32 fill) {
    if (d->n >= MAXL) return 0;
    u32 *p = malloc((size_t)d->w * d->h * 4); if (!p) return 0;
    for (size_t i = 0; i < (size_t)d->w * d->h; i++) p[i] = fill;
    int at = d->n ? d->cur + 1 : 0;
    memmove(&d->l[at + 1], &d->l[at], sizeof(Layer) * (d->n - at));
    memset(&d->l[at], 0, sizeof(Layer)); snprintf(d->l[at].name, 32, "%s", name); d->l[at].px = p; d->l[at].vis = 1;
    d->n++; d->cur = at; return 1;
}
static void doc_new(int w, int h) {
    doc_free(&D); undo_clear(); D.w = w; D.h = h;
    layer_add(&D, "BACKGROUND", 0xffffffffu); layer_add(&D, "LAYER 1", 0); comp_dirty = 1;
}
static void layer_del(void) {
    if (D.n <= 1) return; undo_clear(); free(D.l[D.cur].px);
    memmove(&D.l[D.cur], &D.l[D.cur + 1], sizeof(Layer) * (D.n - D.cur - 1)); D.n--;
    if (D.cur >= D.n) D.cur = D.n - 1; comp_dirty = 1;
}
/* hoàn tác theo ảnh chụp lớp hiện tại */
static u32 *dup_layer(int li) { size_t b = (size_t)D.w * D.h * 4; u32 *p = malloc(b); if (p) memcpy(p, D.l[li].px, b); return p; }
static void push_undo(void) {
    snap_free(rs, &rn);
    if (un == UNDOMAX) { free(us[0].px); memmove(&us[0], &us[1], sizeof(Snap) * (UNDOMAX - 1)); un--; }
    us[un].layer = D.cur; us[un].px = dup_layer(D.cur); if (us[un].px) un++;
}
static int do_undo(int redo) {
    Snap *from = redo ? rs : us, *to = redo ? us : rs; int *nf = redo ? &rn : &un, *nt = redo ? &un : &rn;
    if (!*nf) return 0; Snap s = from[--*nf];
    if (s.layer >= D.n) { free(s.px); return 0; }
    if (*nt == UNDOMAX) { free(to[0].px); memmove(&to[0], &to[1], sizeof(Snap) * (UNDOMAX - 1)); (*nt)--; }
    to[*nt].layer = s.layer; to[*nt].px = dup_layer(s.layer); if (to[*nt].px) (*nt)++;
    memcpy(D.l[s.layer].px, s.px, (size_t)D.w * D.h * 4); free(s.px); D.cur = s.layer; comp_dirty = 1; return 1;
}

/* ================= công cụ vẽ ================= */
enum { T_PEN, T_ERASE, T_FILL, T_LINE, T_RECT, T_PICK, T_N };
static int tool = T_PEN, bsize = 4; static u32 color = 0xff202020u;
static void stamp(int cx, int cy, int size, u32 c, int erase) {
    u32 *p = D.l[D.cur].px; int r = size / 2;
    for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
        if (size > 2 && dx * dx + dy * dy > r * r + r) continue;
        int x = cx + dx, y = cy + dy; if (x < 0 || y < 0 || x >= D.w || y >= D.h) continue;
        u32 *q = &p[(size_t)y * D.w + x]; *q = erase ? 0 : over(*q, c);
    }
    comp_dirty = 1;
}
static void draw_line(int x0, int y0, int x1, int y1, int size, u32 c, int erase) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        stamp(x0, y0, size, c, erase); if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void draw_rect(int x0, int y0, int x1, int y1, int size, u32 c) {
    draw_line(x0, y0, x1, y0, size, c, 0); draw_line(x1, y0, x1, y1, size, c, 0);
    draw_line(x1, y1, x0, y1, size, c, 0); draw_line(x0, y1, x0, y0, size, c, 0);
}
static void flood(int x, int y, u32 c) {
    if (x < 0 || y < 0 || x >= D.w || y >= D.h) return;
    u32 *p = D.l[D.cur].px, t = p[(size_t)y * D.w + x]; if (t == c) return;
    size_t cap = 1024, n = 0; int *st = malloc(cap * 2 * sizeof(int)); if (!st) return;
    st[0] = x; st[1] = y; n = 1;
    while (n) {
        n--; int px = st[n * 2], py = st[n * 2 + 1]; int l = px; if (p[(size_t)py * D.w + px] != t) continue;
        while (l > 0 && p[(size_t)py * D.w + l - 1] == t) l--;
        int r = px; while (r < D.w - 1 && p[(size_t)py * D.w + r + 1] == t) r++;
        for (int i = l; i <= r; i++) p[(size_t)py * D.w + i] = c;
        for (int dy = -1; dy <= 1; dy += 2) { int yy = py + dy; if (yy < 0 || yy >= D.h) continue; int in = 0;
            for (int i = l; i <= r; i++) { int m = p[(size_t)yy * D.w + i] == t;
                if (m && !in) { if (n + 1 > cap) { cap *= 2; int *q = realloc(st, cap * 2 * sizeof(int)); if (!q) { free(st); return; } st = q; }
                    st[n * 2] = i; st[n * 2 + 1] = yy; n++; }
                in = m; } }
    }
    free(st); comp_dirty = 1;
}
static void flatten(u32 *out, int checker) {
    for (int y = 0; y < D.h; y++) for (int x = 0; x < D.w; x++) {
        size_t i = (size_t)y * D.w + x; u32 b = checker ? ((((x >> 3) + (y >> 3)) & 1) ? 0xffc8c8c8u : 0xffffffffu) : 0;
        for (int k = 0; k < D.n; k++) if (D.l[k].vis) b = over(b, D.l[k].px[i]);
        out[i] = b;
    }
}
static void rebuild_comp(void) {
    comp = realloc(comp, (size_t)D.w * D.h * 4); if (comp) flatten(comp, 1); comp_dirty = 0;
}

/* ================= tệp .gkproj ================= */
typedef struct { u8 *p; size_t n, cap; } Buf;
static void bput(Buf *b, const void *d, size_t n) { if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 256; b->p = realloc(b->p, b->cap); } memcpy(b->p + b->n, d, n); b->n += n; }
static void b32(Buf *b, u32 v) { u8 t[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)}; bput(b, t, 4); }
static u32 r32(const u8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }
static u32 fnv(const char *k, u32 salt) { u32 h = 2166136261u ^ salt; for (; *k; k++) { h ^= (u8)*k; h *= 16777619u; } return h; }
static void ks_xor(u32 *s, u8 *d, size_t n) { for (size_t i = 0; i < n; i++) { u32 x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; d[i] ^= (u8)(x >> 11); } }
static void put_chunk(Buf *o, const char *t, const u8 *d, u32 n, u32 *st) {
    bput(o, t, 4); b32(o, n); size_t at = o->n; bput(o, d, n); if (*st) ks_xor(st, o->p + at, n);
}
static void rand_bytes(void *p, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb"); if (f) { size_t k = fread(p, 1, n, f); fclose(f); if (k == n) return; }
    u32 t = (u32)time(NULL) ^ (u32)clock(); memcpy(p, &t, n < 4 ? n : 4);
}
/* key: 4 ký tự (hoặc NULL/rỗng = không khoá). Đây là khoá nhẹ chống mở nhầm, KHÔNG phải mã hoá mạnh. */
static int doc_save(const char *path, const char *key) {
    int enc = key && *key; u32 salt = 0, st = 0; if (enc) { rand_bytes(&salt, 4); st = fnv(key, salt) | 1; }
    Buf o = {0}; bput(&o, "GKPJ", 4); u8 hd[4] = {1, (u8)enc, 0, 0}; bput(&o, hd, 4); b32(&o, D.w); b32(&o, D.h);
    if (enc) { b32(&o, salt); b32(&o, fnv(key, salt ^ 0x5bd1e995u)); }
    const char *meta = "GK KeyFL Editor " GK_VERSION; put_chunk(&o, "META", (const u8 *)meta, (u32)strlen(meta), &st);
    for (int i = 0; i < D.n; i++) {
        Buf lb = {0}; u8 v = (u8)D.l[i].vis; bput(&lb, &v, 1); bput(&lb, D.l[i].name, 32);
        size_t total = (size_t)D.w * D.h, k = 0; u32 *px = D.l[i].px;
        while (k < total) { size_t r = 1; while (k + r < total && r < 255 && px[k + r] == px[k]) r++; u8 c = (u8)r; bput(&lb, &c, 1); b32(&lb, px[k]); k += r; }
        put_chunk(&o, "LAYR", lb.p, (u32)lb.n, &st); free(lb.p);
    }
    for (int i = 0; i < D.next; i++) put_chunk(&o, D.ext[i].type, D.ext[i].data, D.ext[i].len, &st);
    FILE *f = fopen(path, "wb"); int ok = f && fwrite(o.p, 1, o.n, f) == o.n; if (f) fclose(f); free(o.p); return ok;
}
/* 0 ok, 1 lỗi đọc, 2 sai định dạng, 3 cần/ sai khoá */
static int doc_load(const char *path, const char *key) {
    FILE *f = fopen(path, "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n < 20 || n > (1L << 30)) { fclose(f); return 2; }
    u8 *b = malloc(n); if (!b || fread(b, 1, n, f) != (size_t)n) { fclose(f); free(b); return 1; } fclose(f);
    int rc = 2; Doc T; memset(&T, 0, sizeof T);
    if (memcmp(b, "GKPJ", 4) || b[4] != 1) goto done;
    int enc = b[5] & 1; T.w = (int)r32(b + 8); T.h = (int)r32(b + 12); size_t pos = 16;
    if (T.w <= 0 || T.h <= 0 || T.w > 8192 || T.h > 8192 || (size_t)T.w * T.h > (16u << 20)) goto done;
    u32 st = 0;
    if (enc) {
        if (!key || !*key) { rc = 3; goto done; } if (pos + 8 > (size_t)n) goto done;
        u32 salt = r32(b + pos), chk = r32(b + pos + 4); pos += 8;
        if (fnv(key, salt ^ 0x5bd1e995u) != chk) { rc = 3; goto done; } st = fnv(key, salt) | 1;
    }
    while (pos + 8 <= (size_t)n) {
        u32 len = r32(b + pos + 4); if (len > (size_t)n - pos - 8) goto done;
        u8 *pl = malloc(len ? len : 1); memcpy(pl, b + pos + 8, len); if (st) ks_xor(&st, pl, len);
        const char *t = (const char *)b + pos; pos += 8 + len;
        if (!memcmp(t, "META", 4)) { free(pl); }
        else if (!memcmp(t, "LAYR", 4)) {
            size_t total = (size_t)T.w * T.h; if (len < 33 || T.n >= MAXL) { free(pl); goto done; }
            u32 *px = malloc(total * 4); size_t k = 0, q = 33;
            while (px && q + 5 <= len && k < total) { size_t r = pl[q]; u32 v = r32(pl + q + 1); q += 5; if (!r || k + r > total) break; while (r--) px[k++] = v; }
            if (!px || k != total) { free(px); free(pl); goto done; }
            Layer *L = &T.l[T.n++]; L->px = px; L->vis = pl[0] & 1; memcpy(L->name, pl + 1, 31); L->name[31] = 0; free(pl);
        } else {
            T.ext = realloc(T.ext, sizeof(Chunk) * (T.next + 1));
            memcpy(T.ext[T.next].type, t, 4); T.ext[T.next].len = len; T.ext[T.next].data = pl; T.next++;
        }
    }
    if (!T.n) goto done;
    doc_free(&D); D = T; D.cur = D.n - 1; undo_clear(); comp_dirty = 1; free(b); return 0;
done:
    doc_free(&T); free(b); return rc;
}
/* ================= xuất PNG (không nén, tự viết) ================= */
static u32 crc_tab[256];
static u32 crc32u(u32 c, const u8 *p, size_t n) {
    if (!crc_tab[1]) for (u32 i = 0; i < 256; i++) { u32 x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xedb88320u ^ (x >> 1) : x >> 1; crc_tab[i] = x; }
    c = ~c; while (n--) c = crc_tab[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}
static void be32(Buf *b, u32 v) { u8 t[4] = {(u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v}; bput(b, t, 4); }
static void png_chunk(Buf *o, const char *t, const u8 *d, size_t n) { be32(o, (u32)n); size_t at = o->n; bput(o, t, 4); if (n) bput(o, d, n); be32(o, crc32u(0, o->p + at, n + 4)); }
static int png_write(const char *path, const u32 *fl, int pw, int ph) {
    size_t rl = (size_t)pw * 4 + 1, rawn = rl * ph; u8 *raw = malloc(rawn);
    for (int y = 0; y < ph; y++) { u8 *r = raw + rl * y; *r++ = 0; for (int x = 0; x < pw; x++) { u32 c = fl[(size_t)y * pw + x]; *r++ = c >> 16; *r++ = c >> 8; *r++ = c; *r++ = c >> 24; } }
    Buf z = {0}; u8 zh[2] = {0x78, 0x01}; bput(&z, zh, 2); u32 a = 1, bb = 0;
    for (size_t i = 0; i < rawn; i++) { a = (a + raw[i]) % 65521; bb = (bb + a) % 65521; }
    for (size_t i = 0; i < rawn || !i;) { size_t n = rawn - i > 65535 ? 65535 : rawn - i; u8 h[5] = {(u8)(i + n >= rawn), (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8)}; bput(&z, h, 5); bput(&z, raw + i, n); i += n; if (!n) break; }
    be32(&z, (bb << 16) | a); free(raw);
    Buf o = {0}; static const u8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; bput(&o, sig, 8);
    Buf ih = {0}; be32(&ih, pw); be32(&ih, ph); u8 t[5] = {8, 6, 0, 0, 0}; bput(&ih, t, 5);
    png_chunk(&o, "IHDR", ih.p, ih.n); png_chunk(&o, "IDAT", z.p, z.n); png_chunk(&o, "IEND", NULL, 0);
    FILE *f = fopen(path, "wb"); int ok = f && fwrite(o.p, 1, o.n, f) == o.n; if (f) fclose(f); free(ih.p); free(z.p); free(o.p); return ok;
}

/* ================= giao diện (vẽ phần mềm vào fb) ================= */
static u32 *fb; static int W = 1280, H = 720, S = 2;
static float zoom = 1, offx, offy; static int mx, my, panning, pan_ox, pan_oy, pan_mx, pan_my;
static char cur_path[512] = "untitled.gkproj", key4[8]; static char msg[96]; static int msg_ttl;
#define LOGN 64
static char conlog[LOGN][96]; static int logn;   /* nhật ký hiển thị ở tab Console */
static void set_msg(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(msg, sizeof msg, f, a); va_end(a); msg_ttl = 240; snprintf(conlog[logn % LOGN], 96, "%s", msg); logn++; }
/* ================= chuyển động mượt =================
 * g_gui = 1 chỉ khi chạy trong cửa sổ SDL. Khi không có cửa sổ (headless, xuất ảnh/video, kiểm thử) mọi giá trị nhảy thẳng tới đích
 * nên kết quả giữ nguyên như trước. g_busy = 1 nghĩa là còn hiệu ứng đang chạy: vòng lặp tiếp tục vẽ thay vì ngủ. */
static int play_mode, play_dir = 1, pose_has; static float play_speed = 1, pose_clip[9];
static int whats_open, autokey, g_gui, g_busy, g_pid = -1, g_ctrl, interp_smooth = 1; static float g_dt = 1.f / 60;
static float dlg_a, dd_a, play_a, tab_fade = 1, hv_a[1024], pr_a[1024], ac_a[1024];
static double now_ms(void);
static float tween(float *v, float tgt, float rate) {   /* làm mượt theo hàm mũ, không phụ thuộc tốc độ khung hình */
    if (!g_gui) { *v = tgt; return *v; }
    float d = tgt - *v; if (fabsf(d) < 0.004f) { *v = tgt; return *v; }
    *v += d * (1.f - expf(-rate * g_dt)); g_busy = 1; return *v;
}
static float smoothstep1(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
static u32 *snapb; static size_t snapcap; static int sn_x, sn_y, sn_w, sn_h;
static void snap_save(int x, int y, int w, int h) {   /* chụp vùng nền trước khi vẽ lớp nổi (menu, hộp thoại) để pha trộn mờ dần */
    sn_w = sn_h = 0; if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > W) w = W - x; if (y + h > H) h = H - y; if (w <= 0 || h <= 0) return;
    size_t need = (size_t)w * h; if (need > snapcap) { free(snapb); snapb = malloc(need * 4); snapcap = snapb ? need : 0; if (!snapb) return; }
    for (int j = 0; j < h; j++) memcpy(snapb + (size_t)j * w, fb + (size_t)(y + j) * W + x, (size_t)w * 4);
    sn_x = x; sn_y = y; sn_w = w; sn_h = h;
}
static void snap_blend(float a) {   /* a = 0: chỉ thấy nền cũ; a = 1: lớp mới hoàn toàn */
    if (!sn_w || a >= .999f) return; int ia = (int)(a * 256); if (ia < 0) ia = 0;
    for (int j = 0; j < sn_h; j++) {
        u32 *d = fb + (size_t)(sn_y + j) * W + sn_x; const u32 *o = snapb + (size_t)j * sn_w;
        for (int i = 0; i < sn_w; i++) {
            u32 c0 = o[i], c1 = d[i]; if (c0 == c1) continue;
            u32 r = (((c0 >> 16 & 255) * (256 - ia) + (c1 >> 16 & 255) * ia) >> 8), g = (((c0 >> 8 & 255) * (256 - ia) + (c1 >> 8 & 255) * ia) >> 8), b = (((c0 & 255) * (256 - ia) + (c1 & 255) * ia) >> 8);
            d[i] = 0xff000000u | r << 16 | g << 8 | b;
        }
    }
}
static int export_png(const char *path) {
    u32 *fl = malloc((size_t)D.w * D.h * 4); if (!fl) return 0; flatten(fl, 0);
    int ok = png_write(path, fl, D.w, D.h); free(fl); return ok;
}
static float *zb; static int *ib; static unsigned char *sm;   /* z-buffer (1/z) và id-buffer của khung nhìn */
static void fb_resize(int w, int h) { free(fb); free(zb); free(ib); free(sm); W = w; H = h; fb = calloc((size_t)w * h, 4); zb = calloc((size_t)w * h, sizeof *zb); ib = calloc((size_t)w * h, sizeof *ib); sm = calloc((size_t)w * h, 1); S = h / 360; if (S < 1) S = 1; if (S > 4) S = 4; }
static int cl_on, cl_x0, cl_y0, cl_x1, cl_y1;   /* vùng cắt tuỳ chọn (cl_on = 1): mọi hàm vẽ chỉ tô trong [cl_x0,cl_x1) x [cl_y0,cl_y1) */
static int clip_rect(int *x, int *y, int *w, int *h) {   /* thu hình chữ nhật vào vùng cắt; trả về 0 nếu nằm hẳn ngoài */
    if (!cl_on) return 1; int x1 = *x + *w, y1 = *y + *h; if (*x < cl_x0) *x = cl_x0; if (*y < cl_y0) *y = cl_y0; if (x1 > cl_x1) x1 = cl_x1; if (y1 > cl_y1) y1 = cl_y1;
    *w = x1 - *x; *h = y1 - *y; return *w > 0 && *h > 0;
}
static void fbrect(int x, int y, int w, int h, u32 c) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > W) w = W - x; if (y + h > H) h = H - y;
    if (cl_on) { if (x < cl_x0) { w -= cl_x0 - x; x = cl_x0; } if (y < cl_y0) { h -= cl_y0 - y; y = cl_y0; } if (x + w > cl_x1) w = cl_x1 - x; if (y + h > cl_y1) h = cl_y1 - y; }
    for (int j = 0; j < h; j++) { u32 *p = fb + (size_t)(y + j) * W + x; for (int i = 0; i < w; i++) p[i] = c; }
}
static const char GL[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-.:/ _";
static const u8 FNT[][5] = {
{0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},
{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},
{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},
{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},
{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
{0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},
{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},
{0x61,0x51,0x49,0x45,0x43},{0x08,0x08,0x3E,0x08,0x08},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x00,0x36,0x36,0x00,0x00},
{0x20,0x10,0x08,0x04,0x02},{0,0,0,0,0},{0x40,0x40,0x40,0x40,0x40}};
static int text_w_bmp(const char *s, int sc) { return (int)strlen(s) * 6 * sc; }
static void fbtext_bmp(int x, int y, const char *s, int sc, u32 c) {
    for (; *s; s++, x += 6 * sc) {
        char ch = *s; if (ch >= 'a' && ch <= 'z') ch -= 32; const char *g = strchr(GL, ch); if (!g || !ch) g = GL + 41;
        const u8 *f = FNT[g - GL];
        for (int i = 0; i < 5; i++) for (int j = 0; j < 7; j++) if (f[i] >> j & 1) fbrect(x + i * sc, y + j * sc, sc, sc, c);
    }
}

/* ---- font thật (TrueType) qua stb_truetype; không có thì dùng font 5x7 ở trên ---- */
static int font_ok, font2_ok, g_fw = 1;   /* g_fw: 1 = nét vừa (nội dung), 0 = nét đậm (tiêu đề, nút) */
static void fbpx(int x, int y, u32 c, float a) {
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    if (cl_on && (x < cl_x0 || x >= cl_x1 || y < cl_y0 || y >= cl_y1)) return;
    u32 *p = fb + (size_t)y * W + x; if (a >= .999f) { *p = c | 0xff000000u; return; }
    int ia = (int)(a * 256), d = 256 - ia; u32 o = *p;
    *p = 0xff000000u | ((((c >> 16 & 255) * ia + (o >> 16 & 255) * d) >> 8) << 16) | ((((c >> 8 & 255) * ia + (o >> 8 & 255) * d) >> 8) << 8) | (((c & 255) * ia + (o & 255) * d) >> 8);
}
#ifdef GK_HAVE_TTF
static stbtt_fontinfo FI, FI2; static unsigned char *FD, *FD2;
typedef struct { int cp, px, fw, w, h, xo, yo; float adv; unsigned char *bm; } GC;
#define GCN 1536
static GC gcache[GCN]; static int gcn;
static int u8next(const char **p) {
    const unsigned char *q = (const unsigned char *)*p; int c = q[0], n = 1;
    if (c >= 0xF0 && (q[1] & 0xC0) == 0x80 && (q[2] & 0xC0) == 0x80 && (q[3] & 0xC0) == 0x80) { c = ((c & 7) << 18) | ((q[1] & 63) << 12) | ((q[2] & 63) << 6) | (q[3] & 63); n = 4; }
    else if (c >= 0xE0 && (q[1] & 0xC0) == 0x80 && (q[2] & 0xC0) == 0x80) { c = ((c & 15) << 12) | ((q[1] & 63) << 6) | (q[2] & 63); n = 3; }
    else if (c >= 0xC0 && (q[1] & 0xC0) == 0x80) { c = ((c & 31) << 6) | (q[1] & 63); n = 2; }
    else if (c >= 0x80) c = '?';
    *p += n; return c;
}
static GC *glyph(int cp, int px) {
    int fw = g_fw && font2_ok ? 1 : 0;
    for (int i = 0; i < gcn; i++) if (gcache[i].cp == cp && gcache[i].px == px && gcache[i].fw == fw) return &gcache[i];
    if (gcn == GCN) { for (int i = 0; i < GCN; i++) if (gcache[i].bm) stbtt_FreeBitmap(gcache[i].bm, NULL); gcn = 0; }
    stbtt_fontinfo *fi = fw ? &FI2 : &FI;
    GC *g = &gcache[gcn++]; int adv, lsb; float sc = stbtt_ScaleForPixelHeight(fi, (float)px);
    stbtt_GetCodepointHMetrics(fi, cp, &adv, &lsb); g->cp = cp; g->px = px; g->fw = fw; g->adv = adv * sc;
    g->bm = stbtt_GetCodepointBitmap(fi, 0, sc, cp, &g->w, &g->h, &g->xo, &g->yo); return g;
}
static int fcp(int cp) { return stbtt_FindGlyphIndex(&FI, cp) ? cp : '?'; }
static int tw_px(const char *s, int px) { float w = 0; while (*s) w += glyph(fcp(u8next(&s)), px)->adv; return (int)(w + .5f); }
static void tdraw(int x, int base, const char *s, int px, u32 c) {
    float pen = (float)x;
    while (*s) {
        GC *g = glyph(fcp(u8next(&s)), px);
        for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) { int v = g->bm[j * g->w + i]; if (v) fbpx((int)(pen + .5f) + g->xo + i, base + g->yo + j, c, v / 255.f); }
        pen += g->adv;
    }
}
static void font_init(void) {
    char path[512] = "", *cand[] = {"gk_font.ttf", "/usr/share/fonts/google-poppins-fonts/Poppins-SemiBold.ttf", "/usr/share/fonts/google-noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf", "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf", NULL};
    const char *e = getenv("GK_FONT"); if (e) snprintf(path, sizeof path, "%s", e);
    for (int pass = 0; pass < 8 && !font_ok; pass++) {
        if (pass == 0 && !path[0]) continue;
        if (pass == 1) { FILE *p = popen("fc-match -f '%{file}' 'Poppins:bold' 2>/dev/null", "r"); if (p) { if (!fgets(path, sizeof path, p)) path[0] = 0; pclose(p); } if (!path[0]) continue; }
        if (pass >= 2) { if (!cand[pass - 2]) break; snprintf(path, sizeof path, "%s", cand[pass - 2]); }
        FILE *f = fopen(path, "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); unsigned char *d = n > 0 && n < (64L << 20) ? malloc(n) : NULL;
        if (d && fread(d, 1, n, f) == (size_t)n && stbtt_InitFont(&FI, d, stbtt_GetFontOffsetForIndex(d, 0))) { FD = d; font_ok = 1; } else free(d);
        fclose(f);
    }
    if (font_ok) {   /* font thứ hai: nét Medium cùng họ (Poppins-SemiBold/Bold -> Poppins-Medium), dùng cho chữ nội dung; không có thì dùng chung font đậm */
        char p2[512] = ""; const char *e2 = getenv("GK_FONT2"), *nd[2] = {"SemiBold", "Bold"};
        if (e2) snprintf(p2, sizeof p2, "%s", e2);
        else if (!strcmp(path, "gk_font.ttf")) snprintf(p2, sizeof p2, "gk_font_medium.ttf");
        else for (int k = 0; k < 2 && !p2[0]; k++) { char *q = strstr(path, nd[k]); if (q) snprintf(p2, sizeof p2, "%.*sMedium%s", (int)(q - path), path, q + strlen(nd[k])); }
        FILE *f = p2[0] ? fopen(p2, "rb") : NULL;
        if (f) {
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); unsigned char *d = n > 0 && n < (64L << 20) ? malloc(n) : NULL;
            if (d && fread(d, 1, n, f) == (size_t)n && stbtt_InitFont(&FI2, d, stbtt_GetFontOffsetForIndex(d, 0))) { FD2 = d; font2_ok = 1; } else free(d);
            fclose(f);
        }
    }
}
#else
static void font_init(void) {}
#endif
static int textwf(const char *s, float fsc) {
#ifdef GK_HAVE_TTF
    if (font_ok) return tw_px(s, (int)(9 * fsc + .5f));
#endif
    return text_w_bmp(s, fsc < 1 ? 1 : (int)(fsc + .5f));
}
static void fbtextf(int x, int y, const char *s, float fsc, u32 c) {
#ifdef GK_HAVE_TTF
    if (font_ok) { tdraw(x, y + (int)(6.7f * fsc + .5f), s, (int)(9 * fsc + .5f), c); return; }
#endif
    fbtext_bmp(x, y, s, fsc < 1 ? 1 : (int)(fsc + .5f), c);
}
static int text_w(const char *s, int sc) { return textwf(s, (float)sc); }
static void fbtext(int x, int y, const char *s, int sc, u32 c) { fbtextf(x, y, s, (float)sc, c); }
#define NIP 10   /* số kiểu easing keyframe */
enum { B_NEW = 1, B_OPEN, B_SAVE, B_PNG, B_UNDO, B_REDO, B_ZOUT, B_ZIN, B_FIT, B_ADDL, B_DELL, B_SZM, B_SZP, B_TOOL = 20, B_PAL = 100, B_SEL = 200, B_EYE = 230, B_TABS = 320, B_MENU = 340, B_SOON = 360, B_ABOUT, B_RUNP, B_PLGRL, B_PLG0, B_ASSET = 400, B_ADD = 2000, B_DUP = 461, B_DELO, B_FRAME, B_RESETV, B_ACT, B_PARP, B_PARN, B_SHP, B_SHN, B_PLAY = 470, B_STOP, B_KEY, B_DKEY, B_DURM, B_DURP, B_RULER, B_IMPORT, B_ANIM, B_IMPZIP, B_COL = 480, B_FLD = 500, B_SL = 520, B_TG = 530, B_EDIT = 600, B_EM0, B_EM1, B_EM2, B_EEXT, B_EINS, B_EBEV, B_EDEL, B_EGRAB, B_ESCL, B_EROT, B_SHADE, B_CAMV, B_SPLIT, B_SPLV, B_CONE, B_TORUS, B_SUBM, B_SUBP, B_MIRX, B_MIRY, B_MIRZ, B_ARRM, B_ARRP, B_MAPPLY, B_BIND, B_UNBIND, B_ADDBONE, B_GRP, B_GRPX1, B_GRPX2, B_GRPX3, B_SKY, B_SUNV, B_FXM, B_FXAO, B_FXBL, B_FXSR, B_FXSH, B_FXAE, B_FXLK, B_FXEM, B_FXEP, B_FXDF, B_PHYS, B_WATER, B_TERR, B_WATERADD, B_TREES, B_GRASS, B_ROCKS, B_RENDER = 540, B_DENOISE, B_VIDEO, B_INTERP, B_WHATS, B_AUTO, B_LOOP, B_SPEED, B_IP0, B_IPX = B_IP0 + NIP - 1 };
typedef struct { int x, y, w, h, id; } Btn; static Btn btns[256]; static int nb;
static const u32 PAL[16] = {0xff202020,0xff808080,0xffc0c0c0,0xffffffff,0xffe53935,0xfff4511e,0xfffdd835,0xff7cb342,
                            0xff00897b,0xff039be5,0xff3949ab,0xff8e24aa,0xffd81b60,0xff6d4c41,0xff3e2723,0xfff8bbd0};
static const u32 C_BG = 0xff0b0d11, C_PANEL = 0xff161a22, C_HEAD = 0xff1d222c, C_LINE = 0xff2a303c, C_TXT = 0xffe8ebf1, C_DIM = 0xff8f98ab, C_ACC = 0xff22d3dd, C_ACC2 = 0xff6a35ff,
    C_IN = 0xff1d222c, C_SEL = 0xff113c43, C_BTN = 0xff222833, C_BTNH = 0xff2d3543, C_ACCD = 0xff0f6f78;
static void fbrr(int x, int y, int w, int h, int r, u32 c);
static u32 mixc(u32 a, u32 b, float t);
static int g_flat;   /* 1 = nút phẳng bên trong nhóm phân đoạn (không viền, nền trùng nền nhóm) */
static void ui_btn(int id, int x, int y, int w, int h, const char *label, int active) {
    int rx = x, ry = y, rw = w, rh = h, vis = clip_rect(&rx, &ry, &rw, &rh); if (nb < 256 && vis) btns[nb++] = (Btn){rx, ry, rw, rh, id};
    int hov = vis && mx >= rx && mx < rx + rw && my >= ry && my < ry + rh, k = id & 1023;
    float hv = tween(&hv_a[k], hov ? 1.f : 0.f, hov ? 26.f : 11.f), ac = tween(&ac_a[k], active ? 1.f : 0.f, 16.f), pr = tween(&pr_a[k], hov && g_pid == id ? 1.f : 0.f, 34.f);
    u32 c = mixc(mixc(g_flat ? 0xff12151b : C_BTN, C_BTNH, hv), mixc(C_ACCD, 0xff138590, hv), ac); if (pr > .01f) c = mixc(c, 0xff000000, pr * .3f);
    if (g_flat) fbrr(x, y, w, h, 3 * S, c);
    else { fbrr(x, y, w, h, 3 * S, mixc(mixc(0xff2c3340, 0xff3b4455, hv), 0xff1fb0bb, ac)); fbrr(x + 1, y + 1, w - 2, h - 2, 3 * S - 1, c); }   /* viền 1px: nút nổi rõ hơn */
    if (label) { int fw0 = g_fw; g_fw = 0; fbtext(x + (w - text_w(label, S)) / 2, y + (h - 7 * S) / 2 + (pr > .5f ? S / 2 : 0), label, S, mixc(0xffe3e7ee, 0xffffffff, ac)); g_fw = fw0; }
}
#define MBH (15 * S)      /* thanh menu */
#define TBH (22 * S)      /* thanh công cụ */
#define TOP (MBH + TBH)
#define LB (98 * S)       /* bảng lớp (trái) */
#define GAP (3 * S)       /* khoảng cách giữa các thẻ */
#define RB (134 * S)      /* inspector (phải) */
#define ST (12 * S)       /* thanh trạng thái */
static int btab = 3;
#define BH (btab == 6 ? 150 * S : 88 * S)       /* bảng dưới (tab Graph cao hơn) */
#define VB (H - ST - BH)  /* đáy khung nhìn */
static void fit(void);
/* ================= CẢNH (scene): đối tượng, ma trận, camera, vẽ 3D/2D phần mềm ================= */
#define MAXO 1024
enum { SH_EMPTY, SH_CUBE, SH_SPHERE, SH_PLANE, SH_CYL, SH_QUAD, SH_CIRCLE, SH_TRI, SH_LIGHT, SH_MESH, SH_CAMERA, SH_BONE, SH_STAR, SH_HEX, SH_RING, SH_HEART, SH_ARROW, SH_N };
static const char *SHN[SH_N] = {"Empty", "Cube", "Sphere", "Plane", "Cylinder", "Quad", "Circle", "Triangle", "Light", "Mesh", "Camera", "Bone", "Star", "Hexagon", "Ring", "Heart", "Arrow"};
static const int ALLOW3[8] = {SH_EMPTY, SH_CUBE, SH_SPHERE, SH_PLANE, SH_CYL, SH_LIGHT, SH_CAMERA, SH_BONE}, ALLOW2[9] = {SH_EMPTY, SH_QUAD, SH_CIRCLE, SH_TRI, SH_STAR, SH_HEX, SH_RING, SH_HEART, SH_ARROW};
typedef struct { char name[32]; int parent, shape, active; float p[3], r[3], s[3]; u32 col; float spec, emit, inten, range; int mesh; int sub, mir, arr; float aoff[3]; int bind; float metal; int phys; float bounce, mass; int water; float alpha, grad; } Obj;   /* phys: 0 tắt, 1 động, 2 tĩnh */   /* spec/emit: vật liệu; inten/range: đèn điểm */
#define MAXK 512
typedef struct { int obj; float t, v[9]; int ip; float c[4]; } Key;   /* ip: kiểu easing của đoạn bắt đầu từ key này (0 = theo nút Smooth/Linear chung); c: 2 tay cầm Bezier (x1,y1,x2,y2) */
static const char *IPN[NIP] = {"Auto", "Linear", "Constant", "Smooth", "Ease In", "Ease Out", "Ease In-Out", "Bounce", "Back", "Bezier"};   /* keyframe: p[3], r[3], s[3] của một đối tượng tại thời điểm t (giây) */
typedef struct { Obj o[MAXO]; int n, sel, nk; Key k[MAXK]; } Scene;
static Scene sc; static int mode2d;
static float dur = 5, ptime; static int playing, fpsv = 30; static int hier_off, hier_rows = 20;
typedef struct { float yaw, pit, inten, amb; int shadows, spec, fog; int sky, nosun; float cloud; } Light;   /* ánh sáng mặt trời của cảnh 3D */
typedef struct { int on, ao, bloom, ssr, shafts, aexp, look; float ev; int dof; } Fx;   /* hậu kỳ siêu thực (chế độ GPU) */
static Fx fxc = {1, 1, 1, 1, 1, 1, 0, 0.f};
static int ph_on; static void phys_end(void); static void phys_swap(int to_initial);   /* vật lý (gk_phys.h) */
static int cli_fx = -1, cli_dof = -1, cli_look = -1;   /* tuỳ chọn dòng lệnh, áp sau khi cảnh đã nạp */
static float snap_time = -1; static int snap_sel = -1; static float snap_phys = 0; static int snap_terrain = 0;
static int snap_mi = -1; static float snap_ms, snap_mm;
static const char *LOOKN[4] = {"Cinematic", "Natural", "Vivid", "Neutral"};
static Light lt = {1.9f, 0.85f, 1.0f, 0.35f, 1, 1, 1, 0, 0, .6f}; static int show_sun;   /* thời lượng, vị trí đầu phát, đang phát, số khung hình/giây */           /* mode2d: 0 = 3D-LPEP, 1 = 2D-ONPN */
static Scene *su[UNDOMAX], *sr_[UNDOMAX]; static int sun, srn;
static void sc_clear_undo(void) { for (int i = 0; i < sun; i++) free(su[i]); for (int i = 0; i < srn; i++) free(sr_[i]); sun = srn = 0; }
static unsigned g_gen;   /* tăng mỗi khi cảnh đổi (dùng cho autosave) */
static void sc_push(void) {
    g_gen++; for (int i = 0; i < srn; i++) free(sr_[i]); srn = 0;
    if (sun == UNDOMAX) { free(su[0]); memmove(su, su + 1, sizeof su[0] * (UNDOMAX - 1)); sun--; }
    Scene *c = malloc(sizeof *c); *c = sc; su[sun++] = c;
}
static int sc_undo(int redo) {
    Scene **from = redo ? sr_ : su, **to = redo ? su : sr_; int *nf = redo ? &srn : &sun, *nt = redo ? &sun : &srn;
    if (!*nf) return 0;
    Scene *c = malloc(sizeof *c); *c = sc;
    if (*nt == UNDOMAX) { free(to[0]); memmove(to, to + 1, sizeof to[0] * (UNDOMAX - 1)); (*nt)--; }
    to[(*nt)++] = c; (*nf)--; sc = *from[*nf]; free(from[*nf]); return 1;
}
/* ---- ma trận 4x4 (hàng trước, vector cột) ---- */
typedef struct { float m[16]; } M4;
static M4 m4_id(void) { M4 r = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; return r; }
static M4 m4_mul(M4 a, M4 b) { M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float v = 0; for (int k = 0; k < 4; k++) v += a.m[i * 4 + k] * b.m[k * 4 + j]; r.m[i * 4 + j] = v; } return r; }
static void m3mul(const float *a, const float *b, float *o) { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { float v = 0; for (int k = 0; k < 3; k++) v += a[i * 3 + k] * b[k * 3 + j]; o[i * 3 + j] = v; } }
static M4 m4_trs(const float *p, const float *r, const float *s_) {   /* R = Ry * Rx * Rz (như Unity) */
    float a = r[0] * 0.0174533f, b = r[1] * 0.0174533f, c = r[2] * 0.0174533f, cx = cosf(a), sx = sinf(a), cy = cosf(b), sy = sinf(b), cz = cosf(c), sz = sinf(c);
    float Rx[9] = {1, 0, 0, 0, cx, -sx, 0, sx, cx}, Ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy}, Rz[9] = {cz, -sz, 0, sz, cz, 0, 0, 0, 1}, T[9], R[9];
    m3mul(Ry, Rx, T); m3mul(T, Rz, R);
    M4 m = m4_id(); for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m.m[i * 4 + j] = R[i * 3 + j] * s_[j];
    m.m[3] = p[0]; m.m[7] = p[1]; m.m[11] = p[2]; return m;
}
static void m4_pt(const M4 *m, const float *p, float *o) { for (int i = 0; i < 3; i++) o[i] = m->m[i * 4] * p[0] + m->m[i * 4 + 1] * p[1] + m->m[i * 4 + 2] * p[2] + m->m[i * 4 + 3]; }
static void m3_inv_apply(const M4 *w, const float *v, float *o) {   /* nhân vector với nghịch đảo phần xoay/co giãn của w */
    float a = w->m[0], b = w->m[1], c = w->m[2], d = w->m[4], e = w->m[5], f = w->m[6], g = w->m[8], h = w->m[9], i = w->m[10];
    float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g, det = a * A + b * B + c * C;
    if (fabsf(det) < 1e-9f) { o[0] = v[0]; o[1] = v[1]; o[2] = v[2]; return; }
    float k = 1 / det, m00 = A * k, m01 = -(b * i - c * h) * k, m02 = (b * f - c * e) * k, m10 = B * k, m11 = (a * i - c * g) * k, m12 = -(a * f - c * d) * k,
          m20 = C * k, m21 = -(a * h - b * g) * k, m22 = (a * e - b * d) * k;
    o[0] = m00 * v[0] + m01 * v[1] + m02 * v[2]; o[1] = m10 * v[0] + m11 * v[1] + m12 * v[2]; o[2] = m20 * v[0] + m21 * v[1] + m22 * v[2];
}
static M4 wm[MAXO]; static int vis[MAXO];
static void mods_update(void);
static void world_all(void) {   /* cha luôn có chỉ số nhỏ hơn con */
    for (int i = 0; i < sc.n; i++) {
        Obj *o = &sc.o[i]; M4 l = m4_trs(o->p, o->r, o->s);
        int hp = o->parent >= 0 && o->parent < i; wm[i] = hp ? m4_mul(wm[o->parent], l) : l; vis[i] = o->active && (!hp || vis[o->parent]);
    }
    mods_update();
}
/* ---- mesh dựng sẵn ---- */
#define MAXMESH 512
#define MESH0 SH_N                 /* mã mesh: 0..SH_N-1 là hình dựng sẵn, MESH0+i là mesh nhập từ FBX */
#define DER0 (SH_N + MAXMESH)      /* DER0 + i: mesh dẫn xuất (sau Modifier / skin) của đối tượng i */
#define NMESHES (DER0 + MAXO)
static unsigned MVER[NMESHES]; static u8 dvalid[MAXO]; static unsigned long long dsig[MAXO]; static int g_edit_obj = -1, em_op;
static float *MVp[NMESHES], *MCn[NMESHES]; static int *MTp[NMESHES], MNV[NMESHES], MNT[NMESHES], mesh_ready, nmesh; static char MNAME[MAXMESH][32];
#define VTX(m, t, k) (&MVp[m][3 * MTp[m][3 * (t) + (k)]])
/* ---- texture + UV + vật liệu theo mặt cho mesh nhập vào ---- */
#define MAXTEX 256
#define MAXSLOT 16
typedef struct { char name[64]; u8 *raw; size_t rawn; int w, h, nm, cut; u32 *mip[12]; int mw[12], mh[12]; } Tex;   /* raw = ảnh gốc (lưu trong .gkproj); mip = bản giải mã ARGB */
typedef struct { u32 col; int tex, nrm; } Slot;   /* nrm = chỉ số texture normal + 1 (0 = không có) */
static Tex TX[MAXTEX]; static int ntex;
static Slot MSL[NMESHES][MAXSLOT]; static int MNS[NMESHES]; static u8 *MTs[NMESHES]; static float *MUV[NMESHES]; static float MBB[NMESHES][6]; static char MBBok[NMESHES]; static unsigned mesh_gen;
static void tex_free_all(void) { for (int i = 0; i < ntex; i++) { free(TX[i].raw); for (int l = 0; l < TX[i].nm; l++) free(TX[i].mip[l]); } memset(TX, 0, sizeof TX); ntex = 0; }
static int tex_find(const char *name) { for (int i = 0; i < ntex; i++) if (!strcmp(TX[i].name, name)) return i; return -1; }
static u32 *img_halve(const u32 *a, int w, int h, int *nw, int *nh) {
    int w2 = w > 1 ? w / 2 : 1, h2 = h > 1 ? h / 2 : 1; u32 *o = malloc((size_t)w2 * h2 * 4); if (!o) return NULL;
    for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) {
        int x0 = x * 2, x1 = x0 + 1 < w ? x0 + 1 : x0, y0 = y * 2, y1 = y0 + 1 < h ? y0 + 1 : y0; u32 p[4] = {a[(size_t)y0 * w + x0], a[(size_t)y0 * w + x1], a[(size_t)y1 * w + x0], a[(size_t)y1 * w + x1]}, r = 0;
        for (int sh = 0; sh <= 24; sh += 8) r |= (((p[0] >> sh & 255) + (p[1] >> sh & 255) + (p[2] >> sh & 255) + (p[3] >> sh & 255) + 2) / 4) << sh;
        o[(size_t)y * w2 + x] = r;
    }
    *nw = w2; *nh = h2; return o;
}
static int tex_add(const char *name, const u8 *raw, size_t n) {   /* giải mã ảnh (png/jpg/bmp/tga), dựng mipmap; trả về chỉ số hoặc -1 */
#ifdef GK_HAVE_IMG
    int e = tex_find(name); if (e >= 0) return e; if (ntex >= MAXTEX || n > 0x7fffffffu) return -1;
    int w, h, c; u8 *px = stbi_load_from_memory(raw, (int)n, &w, &h, &c, 4); if (!px || w < 1 || h < 1) { if (px) stbi_image_free(px); return -1; }
    size_t np = (size_t)w * h; u32 *a = malloc(np * 4); if (!a) { stbi_image_free(px); return -1; } size_t lo = 0;
    for (size_t i = 0; i < np; i++) { u8 *q = px + 4 * i; a[i] = (u32)q[3] << 24 | (u32)q[0] << 16 | (u32)q[1] << 8 | q[2]; if (q[3] < 128) lo++; }
    stbi_image_free(px);
    int maxd = ntex < 32 ? 1024 : 512; while (w > maxd || h > maxd) { int nw, nh; u32 *b = img_halve(a, w, h, &nw, &nh); free(a); if (!b) return -1; a = b; w = nw; h = nh; }
    Tex *t = &TX[ntex]; memset(t, 0, sizeof *t); snprintf(t->name, sizeof t->name, "%s", name); t->raw = malloc(n ? n : 1); if (!t->raw) { free(a); return -1; } memcpy(t->raw, raw, n); t->rawn = n;
    t->cut = lo * 100 >= np && lo * 10 < np * 9; t->w = w; t->h = h; t->mip[0] = a; t->mw[0] = w; t->mh[0] = h; t->nm = 1;
    while ((w > 1 || h > 1) && t->nm < 12) { int nw, nh; u32 *b = img_halve(t->mip[t->nm - 1], w, h, &nw, &nh); if (!b) break; w = nw; h = nh; t->mip[t->nm] = b; t->mw[t->nm] = w; t->mh[t->nm] = h; t->nm++; }
    return ntex++;
#else
    (void)name; (void)raw; (void)n; return -1;
#endif
}
static inline void tex_sample(const Tex *t, float u, float v, int lv, float *o) {   /* song tuyến tính, lặp; r,g,b,a trong 0..1 (gamma) */
    int w = t->mw[lv], h = t->mh[lv]; const u32 *p = t->mip[lv]; u -= floorf(u); v = 1.f - v; v -= floorf(v);
    float fx = u * w - .5f, fy = v * h - .5f; int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float ax = fx - x0, ay = fy - y0; int x1 = x0 + 1, y1 = y0 + 1;
    x0 = (x0 % w + w) % w; x1 = (x1 % w + w) % w; y0 = (y0 % h + h) % h; y1 = (y1 % h + h) % h;
    u32 c00 = p[(size_t)y0 * w + x0], c10 = p[(size_t)y0 * w + x1], c01 = p[(size_t)y1 * w + x0], c11 = p[(size_t)y1 * w + x1];
    for (int j = 0; j < 4; j++) { int sh = j == 3 ? 24 : 16 - 8 * j; float t0 = (c00 >> sh & 255) * (1 - ax) + (c10 >> sh & 255) * ax, t1 = (c01 >> sh & 255) * (1 - ax) + (c11 >> sh & 255) * ax; o[j] = (t0 * (1 - ay) + t1 * ay) * (1.f / 255.f); }
}
static int mesh_of(const Obj *o) { if (o >= sc.o && o < sc.o + MAXO && dvalid[o - sc.o]) return DER0 + (int)(o - sc.o); return o->shape == SH_MESH ? MESH0 + (o->mesh >= 0 && o->mesh < nmesh ? o->mesh : 0) : o->shape; }
static void mv_add(int h, float x, float y, float z) { float *q = &MVp[h][3 * MNV[h]++]; q[0] = x; q[1] = y; q[2] = z; }
static void mt_add(int h, int a, int b, int c) { int *t = &MTp[h][3 * MNT[h]++]; t[0] = a; t[1] = b; t[2] = c; }
static void mesh_init(void) {
    mesh_ready = 1;
    for (int h = 0; h < SH_N; h++) { MVp[h] = malloc(120 * 3 * sizeof(float)); MTp[h] = malloc(200 * 3 * sizeof(int)); MNV[h] = MNT[h] = 0; }
    for (int i = 0; i < 8; i++) mv_add(SH_CUBE, (i & 1) ? .5f : -.5f, (i & 2) ? .5f : -.5f, (i & 4) ? .5f : -.5f);
    static const int cf[12][3] = {{0, 3, 1}, {0, 2, 3}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    for (int i = 0; i < 12; i++) mt_add(SH_CUBE, cf[i][0], cf[i][1], cf[i][2]);
    for (int i = 0; i <= 8; i++) for (int j = 0; j <= 12; j++) { float ph = 3.14159265f * i / 8, th = 6.2831853f * j / 12; mv_add(SH_SPHERE, .5f * sinf(ph) * cosf(th), .5f * cosf(ph), .5f * sinf(ph) * sinf(th)); }
    for (int i = 0; i < 8; i++) for (int j = 0; j < 12; j++) { int a = i * 13 + j, b = a + 1, c = a + 13, d = c + 1; mt_add(SH_SPHERE, a, c, b); mt_add(SH_SPHERE, b, c, d); }
    mv_add(SH_PLANE, -.5f, 0, -.5f); mv_add(SH_PLANE, .5f, 0, -.5f); mv_add(SH_PLANE, .5f, 0, .5f); mv_add(SH_PLANE, -.5f, 0, .5f); mt_add(SH_PLANE, 0, 1, 2); mt_add(SH_PLANE, 0, 2, 3);
    for (int k = 0; k < 16; k++) { float an = 6.2831853f * k / 16; mv_add(SH_CYL, .5f * cosf(an), -.5f, .5f * sinf(an)); }
    for (int k = 0; k < 16; k++) { float an = 6.2831853f * k / 16; mv_add(SH_CYL, .5f * cosf(an), .5f, .5f * sinf(an)); }
    mv_add(SH_CYL, 0, -.5f, 0); mv_add(SH_CYL, 0, .5f, 0);
    for (int k = 0; k < 16; k++) { int k2 = (k + 1) % 16; mt_add(SH_CYL, k, k2, 16 + k2); mt_add(SH_CYL, k, 16 + k2, 16 + k); mt_add(SH_CYL, 32, k2, k); mt_add(SH_CYL, 33, 16 + k, 16 + k2); }
    mv_add(SH_QUAD, -.5f, -.5f, 0); mv_add(SH_QUAD, .5f, -.5f, 0); mv_add(SH_QUAD, .5f, .5f, 0); mv_add(SH_QUAD, -.5f, .5f, 0); mt_add(SH_QUAD, 0, 1, 2); mt_add(SH_QUAD, 0, 2, 3);
    mv_add(SH_CIRCLE, 0, 0, 0); for (int k = 0; k < 24; k++) { float an = 6.2831853f * k / 24; mv_add(SH_CIRCLE, .5f * cosf(an), .5f * sinf(an), 0); }
    for (int k = 0; k < 24; k++) mt_add(SH_CIRCLE, 0, 1 + k, 1 + (k + 1) % 24);
    mv_add(SH_TRI, 0, .5f, 0); mv_add(SH_TRI, -.5f, -.4f, 0); mv_add(SH_TRI, .5f, -.4f, 0); mt_add(SH_TRI, 0, 1, 2);
    { int n = 0; mv_add(SH_STAR, 0, 0, 0); for (int k = 0; k < 10; k++) { float an = 1.5707963f + 6.2831853f * k / 10, rr = k & 1 ? .21f : .5f; mv_add(SH_STAR, rr * cosf(an), rr * sinf(an) - .03f, 0); n++; }
      for (int k = 0; k < 10; k++) mt_add(SH_STAR, 0, 1 + k, 1 + (k + 1) % 10); }
    mv_add(SH_HEX, 0, 0, 0); for (int k = 0; k < 6; k++) { float an = 6.2831853f * k / 6; mv_add(SH_HEX, .5f * cosf(an), .5f * sinf(an), 0); }
    for (int k = 0; k < 6; k++) mt_add(SH_HEX, 0, 1 + k, 1 + (k + 1) % 6);
    for (int k = 0; k < 24; k++) { float an = 6.2831853f * k / 24; mv_add(SH_RING, .5f * cosf(an), .5f * sinf(an), 0); mv_add(SH_RING, .3f * cosf(an), .3f * sinf(an), 0); }
    for (int k = 0; k < 24; k++) { int k2 = (k + 1) % 24, a = 2 * k, b = 2 * k + 1, c = 2 * k2, d = 2 * k2 + 1; mt_add(SH_RING, a, c, b); mt_add(SH_RING, b, c, d); }
    mv_add(SH_HEART, 0, 0, 0); for (int k = 0; k < 32; k++) { float t = 6.2831853f * k / 32, sn = sinf(t), hx = 16 * sn * sn * sn, hy = 13 * cosf(t) - 5 * cosf(2 * t) - 2 * cosf(3 * t) - cosf(4 * t); mv_add(SH_HEART, hx / 34.f, (hy - 2.f) / 34.f, 0); }
    for (int k = 0; k < 32; k++) mt_add(SH_HEART, 0, 1 + k, 1 + (k + 1) % 32);
    mv_add(SH_ARROW, -.5f, -.15f, 0); mv_add(SH_ARROW, .1f, -.15f, 0); mv_add(SH_ARROW, .1f, .15f, 0); mv_add(SH_ARROW, -.5f, .15f, 0); mv_add(SH_ARROW, .1f, -.4f, 0); mv_add(SH_ARROW, .5f, 0, 0); mv_add(SH_ARROW, .1f, .4f, 0);
    mt_add(SH_ARROW, 0, 1, 2); mt_add(SH_ARROW, 0, 2, 3); mt_add(SH_ARROW, 4, 5, 6);
}
/* ---- thư viện mesh nhập vào (nằm trong tệp .gkproj, chunk MESH) ---- */
static void mesh_lib_clear(void) { for (int m = MESH0; m < NMESHES; m++) { free(MVp[m]); free(MTp[m]); free(MCn[m]); free(MUV[m]); free(MTs[m]); MVp[m] = NULL; MTp[m] = NULL; MCn[m] = NULL; MUV[m] = NULL; MTs[m] = NULL; MNV[m] = MNT[m] = 0; MNS[m] = 0; MBBok[m] = 0; } nmesh = 0; memset(dvalid, 0, sizeof dvalid); g_edit_obj = -1; em_op = 0; tex_free_all(); mesh_gen++; }
static void mesh_normals(int m) {   /* pháp tuyến theo từng góc tam giác: trung bình các mặt kề lệch dưới ~45 độ (giữ cạnh sắc) */
    int nv = MNV[m], nt = MNT[m]; float *fn = malloc((size_t)nt * 4 * sizeof(float)); int *st = calloc((size_t)nv + 2, sizeof(int)), *fl = malloc((size_t)nt * 3 * sizeof(int));
    if (!fn || !st || !fl) { free(fn); free(st); free(fl); return; }
    for (int t = 0; t < nt; t++) {
        const float *a = VTX(m, t, 0), *b = VTX(m, t, 1), *c = VTX(m, t, 2); float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, l = sqrtf(nx * nx + ny * ny + nz * nz);
        fn[4 * t + 3] = l; if (l > 1e-12f) { fn[4 * t] = nx / l; fn[4 * t + 1] = ny / l; fn[4 * t + 2] = nz / l; } else { fn[4 * t] = 0; fn[4 * t + 1] = 1; fn[4 * t + 2] = 0; }
        for (int k = 0; k < 3; k++) st[MTp[m][3 * t + k] + 1]++;
    }
    for (int i = 0; i < nv; i++) st[i + 1] += st[i];
    int *pos = malloc((size_t)(nv + 1) * sizeof(int)); if (!pos) { free(fn); free(st); free(fl); return; } memcpy(pos, st, (size_t)(nv + 1) * sizeof(int));
    for (int t = 0; t < nt; t++) for (int k = 0; k < 3; k++) fl[pos[MTp[m][3 * t + k]]++] = t;
    free(MCn[m]); MCn[m] = malloc((size_t)nt * 9 * sizeof(float)); if (!MCn[m]) { free(fn); free(st); free(fl); free(pos); return; }
    for (int t = 0; t < nt; t++) for (int k = 0; k < 3; k++) {
        int v = MTp[m][3 * t + k], a = st[v], b = st[v + 1]; if (b - a > 256) b = a + 256; float sx = 0, sy = 0, sz = 0;
        for (int q = a; q < b; q++) { int f2 = fl[q]; float d = fn[4 * f2] * fn[4 * t] + fn[4 * f2 + 1] * fn[4 * t + 1] + fn[4 * f2 + 2] * fn[4 * t + 2]; if (d > 0.7f) { float w = fn[4 * f2 + 3]; sx += fn[4 * f2] * w; sy += fn[4 * f2 + 1] * w; sz += fn[4 * f2 + 2] * w; } }
        float l = sqrtf(sx * sx + sy * sy + sz * sz); float *o = &MCn[m][9 * t + 3 * k]; if (l > 1e-12f) { o[0] = sx / l; o[1] = sy / l; o[2] = sz / l; } else { o[0] = fn[4 * t]; o[1] = fn[4 * t + 1]; o[2] = fn[4 * t + 2]; }
    }
    free(fn); free(st); free(fl); free(pos);
}
static int mesh_add(const char *name, float *v, int nv, int *t, int nt) {   /* nhận quyền sở hữu v, t */
    if (nmesh >= MAXMESH || nv < 3 || nt < 1) { free(v); free(t); return -1; }
    int m = MESH0 + nmesh; MVp[m] = v; MTp[m] = t; MNV[m] = nv; MNT[m] = nt; MCn[m] = NULL; MUV[m] = NULL; MTs[m] = NULL; MNS[m] = 0; MBBok[m] = 0; memset(MSL[m], 0, sizeof MSL[m]); snprintf(MNAME[nmesh], 32, "%s", name); mesh_normals(m); mesh_gen++; return nmesh++;
}
/* ---- thao tác trên cảnh ---- */
static void obj_init(Obj *o, const char *name, int parent, int shape, float x, float y, float z, float sx, float sy, float sz, u32 col) {
    memset(o, 0, sizeof *o); snprintf(o->name, sizeof o->name, "%s", name); o->parent = parent; o->shape = shape; o->active = 1;
    o->p[0] = x; o->p[1] = y; o->p[2] = z; o->s[0] = sx; o->s[1] = sy; o->s[2] = sz; o->col = col; o->spec = shape == SH_PLANE ? 0 : .35f; o->inten = 1.5f; o->range = 8; o->bounce = .4f; o->mass = 1; o->alpha = 1;
}
#include "gk_model.h"
static int add_obj(int shape);
#include "gk_terrain.h"
static void default_scene(void) {
    ph_on = 0; skins_clear(); memset(&sc, 0, sizeof sc); sc_clear_undo(); mesh_lib_clear(); dur = 5; interp_smooth = 1; ptime = 0; playing = 0; lt = (Light){1.9f, 0.85f, 1.0f, 0.35f, 1, 1, 1, 0, 0, .6f}; fxc = (Fx){1, 1, 1, 1, 1, 1, 0, 0.f};
    if (!mode2d) {
        obj_init(&sc.o[0], "World", -1, SH_EMPTY, 0, 0, 0, 1, 1, 1, 0xffffffff);
        obj_init(&sc.o[1], "Ground", 0, SH_PLANE, 0, 0, 0, 14, 1, 14, 0xff5a6b52);
        obj_init(&sc.o[2], "Cube", 0, SH_CUBE, 0, .5f, 0, 1, 1, 1, PAL[9]);
        obj_init(&sc.o[3], "Sphere", 0, SH_SPHERE, 2.2f, .5f, .6f, 1, 1, 1, PAL[4]);
        obj_init(&sc.o[4], "Pillar", 0, SH_CYL, -2.2f, 1, -.4f, .7f, 2, .7f, PAL[6]);
        obj_init(&sc.o[5], "Lamp", 0, SH_LIGHT, -1.4f, 1.7f, 1.4f, 1, 1, 1, 0xffffa040); sc.o[5].inten = 2.5f; sc.o[5].range = 7;
        sc.n = 6; sc.sel = 2;
    } else {
        obj_init(&sc.o[0], "World", -1, SH_EMPTY, 0, 0, 0, 1, 1, 1, 0xffffffff);
        obj_init(&sc.o[1], "Square", 0, SH_QUAD, -1.6f, 0, 0, 1.4f, 1.4f, 1, PAL[9]);
        obj_init(&sc.o[2], "Circle", 0, SH_CIRCLE, 1.6f, 0, .01f, 1.4f, 1.4f, 1, PAL[4]);
        obj_init(&sc.o[3], "Triangle", 0, SH_TRI, 0, 1.6f, .02f, 1.4f, 1.4f, 1, PAL[6]);
        sc.n = 4; sc.sel = 1;
    }
}
static int allowed_n(void) { return mode2d ? 9 : 8; }
static int allowed_at(int i) { return mode2d ? ALLOW2[i] : ALLOW3[i]; }
static int add_obj(int shape) {
    if (sc.n >= MAXO) return -1; sc_push();
    int same = 0; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, SHN[shape], strlen(SHN[shape]))) same++;
    char nm[32]; if (same) snprintf(nm, sizeof nm, "%s %d", SHN[shape], same + 1); else snprintf(nm, sizeof nm, "%s", SHN[shape]);
    float y = shape == SH_LIGHT ? 2.f : 0, sy = 1; if (!mode2d && shape != SH_LIGHT) { y = (shape == SH_CUBE || shape == SH_SPHERE || shape == SH_CYL) ? .5f : 0; if (shape == SH_PLANE) sy = 1; }
    float sx = shape == SH_PLANE ? 6 : 1; if (mode2d && shape != SH_EMPTY) sx = sy = 1.2f;
    obj_init(&sc.o[sc.n], nm, -1, shape, 0, y, mode2d ? sc.n * .01f : 0, sx, mode2d ? sx : sy, shape == SH_PLANE ? 6 : (mode2d ? 1 : 1), PAL[(sc.n * 3 + 4) % 16]);
    if (shape == SH_BONE) { sc.o[sc.n].range = 1; sc.o[sc.n].p[1] = 0; sc.o[sc.n].col = 0xffe0c060; }
    if (shape == SH_CAMERA) { sc.o[sc.n].p[0] = 0; sc.o[sc.n].p[1] = 2.5f; sc.o[sc.n].p[2] = 7; sc.o[sc.n].r[0] = 15; sc.o[sc.n].r[1] = 180; sc.o[sc.n].col = 0xff9fb4d0; }
    sc.sel = sc.n++; return sc.sel;
}
static void del_obj(int k) {
    if (k < 0 || k >= sc.n) return; sc_push();
    for (int i = k; i < sc.n - 1; i++) sc.o[i] = sc.o[i + 1];
    { int w = 0; for (int r = 0; r < sc.nk; r++) { Key kk = sc.k[r]; if (kk.obj == k) continue; if (kk.obj > k) kk.obj--; sc.k[w++] = kk; } sc.nk = w; }
    sc.n--; for (int i = 0; i < sc.n; i++) { int pr = sc.o[i].parent; if (pr == k) sc.o[i].parent = -1; else if (pr > k) sc.o[i].parent = pr - 1; }
    sc.sel = sc.n ? (k < sc.n ? k : sc.n - 1) : -1;
}
static int dup_obj(int k) {
    if (k < 0 || k >= sc.n || sc.n >= MAXO) return -1; sc_push();
    Obj c = sc.o[k]; snprintf(c.name, sizeof c.name, "%.24s Copy", sc.o[k].name); c.p[0] += mode2d ? .4f : .6f; sc.o[sc.n] = c;
    for (int r = 0, n0 = sc.nk; r < n0 && sc.nk < MAXK; r++) if (sc.k[r].obj == k) { sc.k[sc.nk] = sc.k[r]; sc.k[sc.nk++].obj = sc.n; }
    sc.sel = sc.n++; return sc.sel;
}
static void parent_cycle(int dir) {
    if (sc.sel < 0) return; sc_push(); Obj *o = &sc.o[sc.sel]; int v = o->parent + dir; if (v < -1) v = sc.sel - 1; if (v >= sc.sel) v = -1; o->parent = v;
}
static void shape_cycle(int dir) {
    if (sc.sel < 0) return; sc_push(); int cur = 0, n = allowed_n(); for (int i = 0; i < n; i++) if (allowed_at(i) == sc.o[sc.sel].shape) cur = i;
    sc.o[sc.sel].shape = allowed_at((cur + dir + n) % n);
}
/* ---- tệp: chunk SCEN (văn bản, thêm trường mới không phá bản cũ) và TMPL ---- */
static void ext_set_bin(const char *type, const void *data, size_t n) {   /* ghi/thay chunk riêng (nhị phân) */
    int k = -1; for (int i = 0; i < D.next; i++) if (!memcmp(D.ext[i].type, type, 4)) k = i;
    if (k < 0) { D.ext = realloc(D.ext, sizeof(Chunk) * (D.next + 1)); k = D.next++; memcpy(D.ext[k].type, type, 4); } else free(D.ext[k].data);
    D.ext[k].len = (u32)n; D.ext[k].data = memcpy(malloc(n ? n : 1), data, n);
}
static void ext_set(const char *type, const char *s_) { ext_set_bin(type, s_, strlen(s_)); }
static void ext_del(const char *type) {
    for (int i = 0; i < D.next; i++) if (!memcmp(D.ext[i].type, type, 4)) { free(D.ext[i].data); for (int j = i; j < D.next - 1; j++) D.ext[j] = D.ext[j + 1]; D.next--; return; }
}
static int tmpl_get(const char *key, char *out, size_t n) {   /* đọc dòng key=value của chunk TMPL */
    for (int i = 0; i < D.next; i++) if (!memcmp(D.ext[i].type, "TMPL", 4)) {
        char *t = malloc(D.ext[i].len + 1); memcpy(t, D.ext[i].data, D.ext[i].len); t[D.ext[i].len] = 0; size_t kl = strlen(key); int found = 0;
        for (char *ln = strtok(t, "\n"); ln; ln = strtok(NULL, "\n")) if (!strncmp(ln, key, kl) && ln[kl] == '=') { snprintf(out, n, "%s", ln + kl + 1); found = 1; break; }
        free(t); return found;
    }
    return 0;
}
/* ---- hoạt ảnh keyframe ---- */
static void anim_fps_from_tmpl(void) { char t[32]; fpsv = tmpl_get("fps", t, sizeof t) ? atoi(t) : 30; if (fpsv < 1 || fpsv > 480) fpsv = 30; }
static float qtime(float t) { float d = 1.f / fpsv; t = roundf(t / d) * d; return t < 0 ? 0 : t > dur ? dur : t; }
static int anim_has(int obj) { for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj) return 1; return 0; }
static float bez_ease(const float *c, float f) {   /* cubic-bezier(c0,c1,c2,c3) như CSS: giải x(s)=f rồi lấy y(s) */
    float x1 = c[0] < 0 ? 0 : c[0] > 1 ? 1 : c[0], x2 = c[2] < 0 ? 0 : c[2] > 1 ? 1 : c[2], lo = 0, hi = 1, s = f;
    for (int i = 0; i < 24; i++) { s = (lo + hi) * .5f; float u = 1 - s, x = 3 * u * u * s * x1 + 3 * u * s * s * x2 + s * s * s; if (x < f) lo = s; else hi = s; }
    float u = 1 - s; return 3 * u * u * s * c[1] + 3 * u * s * s * c[3] + s * s * s;
}
static float ease_f(int ip, float f, const float *c) {
    if (f <= 0) return 0; if (f >= 1) return 1;
    switch (ip) {
        case 3: return f * f * (3 - 2 * f);
        case 4: return f * f * f;
        case 5: { float u = 1 - f; return 1 - u * u * u; }
        case 6: return f < .5f ? 4 * f * f * f : 1 - powf(-2 * f + 2, 3) / 2;
        case 7: { float n = 7.5625f, d = 2.75f; if (f < 1 / d) return n * f * f; if (f < 2 / d) { f -= 1.5f / d; return n * f * f + .75f; } if (f < 2.5f / d) { f -= 2.25f / d; return n * f * f + .9375f; } f -= 2.625f / d; return n * f * f + .984375f; }
        case 8: { float k = 1.70158f, u = f - 1; return 1 + (k + 1) * u * u * u + k * u * u; }
        case 9: return bez_ease(c, f);
        default: return f;
    }
}
static int anim_eval(int obj, float t, float *out) {   /* nội suy tuyến tính giữa hai keyframe kề; ngoài đầu/cuối giữ nguyên */
    const Key *ks[MAXK]; int n = 0;
    for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj && n < MAXK) { const Key *c = &sc.k[k]; int j = n++; while (j > 0 && ks[j - 1]->t > c->t) { ks[j] = ks[j - 1]; j--; } ks[j] = c; }
    if (!n) return 0;
    if (t <= ks[0]->t) { memcpy(out, ks[0]->v, sizeof(float) * 9); return 1; }
    if (t >= ks[n - 1]->t) { memcpy(out, ks[n - 1]->v, sizeof(float) * 9); return 1; }
    int i = 0; while (i + 2 < n && ks[i + 1]->t <= t) i++;
    const Key *a = ks[i], *b = ks[i + 1], *p = i > 0 ? ks[i - 1] : NULL, *q = i + 2 < n ? ks[i + 2] : NULL;
    float h = b->t - a->t; if (h < 1e-6f) { memcpy(out, a->v, sizeof(float) * 9); return 1; }
    float f = (t - a->t) / h;
    int eip = a->ip > 0 && a->ip < NIP ? a->ip : (interp_smooth ? 3 : 1);
    if (eip == 2) { memcpy(out, a->v, sizeof(float) * 9); return 1; }
    if (eip != 3) { float e = ease_f(eip, f, a->c); for (int c = 0; c < 9; c++) out[c] = a->v[c] + (b->v[c] - a->v[c]) * e; return 1; }
    /* Hermite khối với đạo hàm kiểu Fritsch-Carlson (không vọt lố, vận tốc liên tục); đầu và cuối đường đi có đạo hàm 0 nên vào/ra êm. */
    float f2 = f * f, f3 = f2 * f, h00 = 2 * f3 - 3 * f2 + 1, h10 = f3 - 2 * f2 + f, h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
    for (int c = 0; c < 9; c++) {
        float d = (b->v[c] - a->v[c]) / h, m0 = 0, m1 = 0;
        if (p) { float hp = a->t - p->t, dp = hp > 1e-6f ? (a->v[c] - p->v[c]) / hp : d; if (dp * d > 0) { float w1 = 2 * h + hp, w2 = h + 2 * hp; m0 = (w1 + w2) / (w1 / dp + w2 / d); } }
        if (q) { float hq = q->t - b->t, dq = hq > 1e-6f ? (q->v[c] - b->v[c]) / hq : d; if (dq * d > 0) { float w1 = 2 * hq + h, w2 = hq + 2 * h; m1 = (w1 + w2) / (w1 / d + w2 / dq); } }
        out[c] = h00 * a->v[c] + h10 * h * m0 + h01 * b->v[c] + h11 * h * m1;
    }
    return 1;
}
static void anim_apply(void) {
    for (int i = 0; i < sc.n; i++) { float v[9]; if (anim_eval(i, ptime, v)) { Obj *o = &sc.o[i]; memcpy(o->p, v, 12); memcpy(o->r, v + 3, 12); memcpy(o->s, v + 6, 12); } }
}
static void key_set(int obj) {   /* ghi (hoặc thay) keyframe của đối tượng tại đầu phát */
    if (obj < 0 || obj >= sc.n) return; sc_push();
    float h = 0.5f / fpsv; Key *kk = NULL; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj && fabsf(sc.k[k].t - ptime) < h) kk = &sc.k[k];
    if (!kk) { if (sc.nk >= MAXK) return; kk = &sc.k[sc.nk++]; memset(kk, 0, sizeof *kk); kk->obj = obj; }
    Obj *o = &sc.o[obj]; kk->t = ptime; memcpy(kk->v, o->p, 12); memcpy(kk->v + 3, o->r, 12); memcpy(kk->v + 6, o->s, 12);
}
static int key_del(int obj) {
    float h = 0.5f / fpsv; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj && fabsf(sc.k[k].t - ptime) < h) { sc_push(); memmove(&sc.k[k], &sc.k[k + 1], sizeof(Key) * (sc.nk - k - 1)); sc.nk--; return 1; }
    return 0;
}
static void meshes_to_ext(void) {   /* MESH: u32 số mesh; mỗi mesh: tên[32] u32 nv u32 nt float v[nv*3] u32 idx[nt*3] (little-endian) */
    if (!nmesh) { ext_del("MESH"); ext_del("MUV_"); ext_del("MSLT"); ext_del("MNRM"); ext_del("TEXI"); return; }
    size_t cap = 4; for (int i = 0; i < nmesh; i++) cap += 40 + (size_t)MNV[MESH0 + i] * 12 + (size_t)MNT[MESH0 + i] * 12;
    u8 *b = malloc(cap); if (!b) return; size_t o = 0; u32 u = (u32)nmesh; memcpy(b, &u, 4); o = 4;
    for (int i = 0; i < nmesh; i++) { int m = MESH0 + i; memcpy(b + o, MNAME[i], 32); o += 32; u = (u32)MNV[m]; memcpy(b + o, &u, 4); u = (u32)MNT[m]; memcpy(b + o + 4, &u, 4); o += 8;
        memcpy(b + o, MVp[m], (size_t)MNV[m] * 12); o += (size_t)MNV[m] * 12; memcpy(b + o, MTp[m], (size_t)MNT[m] * 12); o += (size_t)MNT[m] * 12; }
    ext_set_bin("MESH", b, o); free(b);
    /* MUV_: u32 n; mỗi mục: u32 chỉ số mesh, u32 nt, float uv[nt*6]   (UV theo từng góc tam giác) */
    { size_t cp = 4; int c = 0; for (int i = 0; i < nmesh; i++) if (MUV[MESH0 + i]) { cp += 8 + (size_t)MNT[MESH0 + i] * 24; c++; }
      if (!c) ext_del("MUV_"); else { u8 *q = malloc(cp); if (q) { size_t p = 4; u32 u2 = (u32)c; memcpy(q, &u2, 4);
        for (int i = 0; i < nmesh; i++) if (MUV[MESH0 + i]) { u32 a = (u32)i, nt = (u32)MNT[MESH0 + i]; memcpy(q + p, &a, 4); memcpy(q + p + 4, &nt, 4); p += 8; memcpy(q + p, MUV[MESH0 + i], (size_t)nt * 24); p += (size_t)nt * 24; }
        ext_set_bin("MUV_", q, p); free(q); } } }
    /* MSLT: u32 n; mỗi mục: u32 chỉ số mesh, u32 số ô vật liệu, {u32 màu ARGB, i32 texture}*, u32 có_ts, u8 ts[nt] nếu có_ts */
    { size_t cp = 4; int c = 0; for (int i = 0; i < nmesh; i++) if (MNS[MESH0 + i]) { cp += 12 + (size_t)MNS[MESH0 + i] * 8 + (MTs[MESH0 + i] ? (size_t)MNT[MESH0 + i] : 0); c++; }
      if (!c) ext_del("MSLT"); else { u8 *q = malloc(cp); if (q) { size_t p = 4; u32 u2 = (u32)c; memcpy(q, &u2, 4);
        for (int i = 0; i < nmesh; i++) if (MNS[MESH0 + i]) { int m = MESH0 + i; u32 a = (u32)i, ns = (u32)MNS[m], ht = MTs[m] != NULL; memcpy(q + p, &a, 4); memcpy(q + p + 4, &ns, 4); p += 8;
            for (u32 k = 0; k < ns; k++) { memcpy(q + p, &MSL[m][k].col, 4); memcpy(q + p + 4, &MSL[m][k].tex, 4); p += 8; }
            memcpy(q + p, &ht, 4); p += 4; if (ht) { memcpy(q + p, MTs[m], (size_t)MNT[m]); p += (size_t)MNT[m]; } }
        ext_set_bin("MSLT", q, p); free(q); } } }
    /* MNRM: u32 n; mỗi mục: u32 chỉ số mesh, u32 số ô, i32 normal+1 từng ô */
    { u8 *q = malloc(4 + (size_t)nmesh * (8 + MAXSLOT * 4)); if (q) { size_t p = 4; u32 c = 0;
        for (int i = 0; i < nmesh; i++) { int m = MESH0 + i, any = 0; u32 a = (u32)i, ns = (u32)MNS[m]; for (u32 k = 0; k < ns; k++) any |= MSL[m][k].nrm; if (!any) continue;
            memcpy(q + p, &a, 4); memcpy(q + p + 4, &ns, 4); p += 8; for (u32 k = 0; k < ns; k++) { memcpy(q + p, &MSL[m][k].nrm, 4); p += 4; } c++; }
        memcpy(q, &c, 4); if (c) ext_set_bin("MNRM", q, p); else ext_del("MNRM"); free(q); } }
    /* TEXI: u32 n; mỗi mục: tên[64], u32 byte, ảnh gốc (png/jpg/...) */
    if (!ntex) ext_del("TEXI"); else { size_t cp = 4; for (int i = 0; i < ntex; i++) cp += 68 + TX[i].rawn; u8 *q = malloc(cp); if (q) { size_t p = 4; u32 u2 = (u32)ntex; memcpy(q, &u2, 4);
        for (int i = 0; i < ntex; i++) { u32 l = (u32)TX[i].rawn; memcpy(q + p, TX[i].name, 64); memcpy(q + p + 64, &l, 4); p += 68; memcpy(q + p, TX[i].raw, l); p += l; }
        ext_set_bin("TEXI", q, p); free(q); } }
}
static const Chunk *ext_find(const char *type) { for (int i = 0; i < D.next; i++) if (!memcmp(D.ext[i].type, type, 4)) return &D.ext[i]; return NULL; }
static void meshes_extra_from_ext(void) {   /* TEXI, MUV_, MSLT (sau khi đã nạp MESH) */
    const Chunk *c = ext_find("TEXI");
    if (c && c->len >= 4) { const u8 *b = c->data; size_t n = c->len, o = 4; u32 cnt; memcpy(&cnt, b, 4);
        for (u32 k = 0; k < cnt && k < MAXTEX; k++) { u32 l; char nm[64]; if (o + 68 > n) break; memcpy(nm, b + o, 64); nm[63] = 0; memcpy(&l, b + o + 64, 4); o += 68; if (l > n - o) break; if (tex_add(nm, b + o, l) < 0 && ntex < MAXTEX) { Tex *t = &TX[ntex]; memset(t, 0, sizeof *t); snprintf(t->name, 64, "%s", nm); ntex++; } o += l; } }
    c = ext_find("MUV_");
    if (c && c->len >= 4) { const u8 *b = c->data; size_t n = c->len, o = 4; u32 cnt; memcpy(&cnt, b, 4);
        for (u32 k = 0; k < cnt; k++) { u32 mi, nt; if (o + 8 > n) break; memcpy(&mi, b + o, 4); memcpy(&nt, b + o + 4, 4); o += 8; if ((size_t)nt * 24 > n - o) break;
            if ((int)mi < nmesh && (int)nt == MNT[MESH0 + mi]) { float *u = malloc((size_t)nt * 24 + 1); if (u) { memcpy(u, b + o, (size_t)nt * 24); free(MUV[MESH0 + mi]); MUV[MESH0 + mi] = u; } } o += (size_t)nt * 24; } }
    c = ext_find("MSLT");
    if (c && c->len >= 4) { const u8 *b = c->data; size_t n = c->len, o = 4; u32 cnt; memcpy(&cnt, b, 4);
        for (u32 k = 0; k < cnt; k++) { u32 mi, ns, ht; if (o + 8 > n) break; memcpy(&mi, b + o, 4); memcpy(&ns, b + o + 4, 4); o += 8; if (ns > MAXSLOT || (size_t)ns * 8 + 4 > n - o) break;
            int ok = (int)mi < nmesh; int m = MESH0 + (int)mi;
            for (u32 q = 0; q < ns; q++) { u32 col; int tx; memcpy(&col, b + o, 4); memcpy(&tx, b + o + 4, 4); o += 8; if (ok) { MSL[m][q].col = col; MSL[m][q].tex = tx >= 0 && tx < ntex ? tx : -1; } }
            memcpy(&ht, b + o, 4); o += 4; if (ht && (size_t)MNT[ok ? m : MESH0] <= n - o) { if (ok && (size_t)MNT[m] <= n - o) { u8 *t = malloc((size_t)MNT[m] + 1); if (t) { memcpy(t, b + o, (size_t)MNT[m]); free(MTs[m]); MTs[m] = t; } o += (size_t)MNT[m]; } else break; }
            if (ok) MNS[m] = (int)ns; }
    }
    c = ext_find("MNRM");
    if (c && c->len >= 4) { const u8 *b = c->data; size_t n = c->len, o = 4; u32 cnt; memcpy(&cnt, b, 4);
        for (u32 k = 0; k < cnt; k++) { u32 mi, ns; if (o + 8 > n) break; memcpy(&mi, b + o, 4); memcpy(&ns, b + o + 4, 4); o += 8; if (ns > MAXSLOT || (size_t)ns * 4 > n - o) break;
            for (u32 q = 0; q < ns; q++) { int v; memcpy(&v, b + o, 4); o += 4; if (mi < (u32)nmesh) MSL[MESH0 + mi][q].nrm = v > 0 && v <= ntex ? v : 0; } } }
}
static void meshes_from_ext(void) {
    mesh_lib_clear();
    for (int i = 0; i < D.next; i++) if (!memcmp(D.ext[i].type, "MESH", 4)) {
        const u8 *b = D.ext[i].data; size_t n = D.ext[i].len, o = 4; u32 cnt; if (n < 4) return; memcpy(&cnt, b, 4);
        for (u32 k = 0; k < cnt && k < MAXMESH; k++) {
            u32 nv, nt; char nm[32]; if (o + 40 > n) return; memcpy(nm, b + o, 32); nm[31] = 0; memcpy(&nv, b + o + 32, 4); memcpy(&nt, b + o + 36, 4); o += 40;
            if ((size_t)nv * 12 + (size_t)nt * 12 > n - o) return;
            float *v = malloc((size_t)nv * 12 + 1); int *t = malloc((size_t)nt * 12 + 1); if (!v || !t) { free(v); free(t); return; }
            memcpy(v, b + o, (size_t)nv * 12); o += (size_t)nv * 12; memcpy(t, b + o, (size_t)nt * 12); o += (size_t)nt * 12;
            for (u32 q = 0; q < nt * 3; q++) if (t[q] < 0 || (u32)t[q] >= nv) t[q] = 0;
            mesh_add(nm, v, (int)nv, t, (int)nt);
        }
        meshes_extra_from_ext();
        return;
    }
}
static float cyaw = .7f, cpit = .45f, cdist = 9, ctx_ = 0, cty_ = .5f, ctz_ = 0, c2x, c2y, z2d = 1;
/* Camera mượt: thao tác chỉ đổi "đích" t_*; cam_tick() kéo giá trị đang dùng (cyaw, cdist...) về đích. Thả chuột khi đang xoay thì còn quán tính. */
static float t_yaw = .7f, t_pit = .45f, t_dist = 9, t_tx = 0, t_ty = .5f, t_tz = 0, t_c2x, t_c2y, t_z2d = 1, cam_rate = 22, orb_vy, orb_vp; static int cam_moving; static double cam_mv_ms;
static void cam_sync(void) { t_yaw = cyaw; t_pit = cpit; t_dist = cdist; t_tx = ctx_; t_ty = cty_; t_tz = ctz_; t_c2x = c2x; t_c2y = c2y; t_z2d = z2d; orb_vy = orb_vp = 0; cam_moving = 0; }
static void cam_commit(void) { if (!g_gui) { cyaw = t_yaw; cpit = t_pit; cdist = t_dist; ctx_ = t_tx; cty_ = t_ty; ctz_ = t_tz; c2x = t_c2x; c2y = t_c2y; z2d = t_z2d; } }
static void scene_to_ext(void) {
    size_t cap = 256 + (size_t)sc.n * 440 + (size_t)sc.nk * 230; char *t = malloc(cap); size_t n = 0; if (ph_on) phys_swap(1);   /* đang mô phỏng: lưu vị trí ban đầu */
    n += snprintf(t + n, cap - n, "cam|%g|%g|%g|%g|%g|%g|%g|%g|%g\n", cyaw, cpit, cdist, ctx_, cty_, ctz_, c2x, c2y, z2d);
    for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; n += snprintf(t + n, cap - n, "o|%s|%d|%d|%d|%g|%g|%g|%g|%g|%g|%g|%g|%g|%x|%g|%g|%g|%g|%d|%d|%d|%d|%g|%g|%g|%d|%g|%d|%g|%g|%d|%g|%g\n", o->name, o->parent, o->shape, o->active, o->p[0], o->p[1], o->p[2], o->r[0], o->r[1], o->r[2], o->s[0], o->s[1], o->s[2], o->col, o->spec, o->emit, o->inten, o->range, o->mesh, o->sub, o->mir, o->arr, o->aoff[0], o->aoff[1], o->aoff[2], o->bind, o->metal, o->phys, o->bounce, o->mass, o->water, o->alpha, o->grad); }
    if (ph_on) phys_swap(0);
    n += snprintf(t + n, cap - n, "light|%g|%g|%g|%g|%d|%d|%d|%d|%d|%g\n", lt.yaw, lt.pit, lt.inten, lt.amb, lt.shadows, lt.spec, lt.fog, lt.sky, lt.nosun, lt.cloud);
    n += snprintf(t + n, cap - n, "fx|%d|%d|%d|%d|%d|%d|%d|%g|%d\n", fxc.on, fxc.ao, fxc.bloom, fxc.ssr, fxc.shafts, fxc.aexp, fxc.look, fxc.ev, fxc.dof);
    n += snprintf(t + n, cap - n, "anim|%g|%d\n", dur, interp_smooth);
    for (int i = 0; i < sc.nk; i++) { Key *k = &sc.k[i]; n += snprintf(t + n, cap - n, "k|%d|%g|%g|%g|%g|%g|%g|%g|%g|%g|%g", k->obj, k->t, k->v[0], k->v[1], k->v[2], k->v[3], k->v[4], k->v[5], k->v[6], k->v[7], k->v[8]);
        if (k->ip) n += snprintf(t + n, cap - n, "|%d|%g|%g|%g|%g", k->ip, k->c[0], k->c[1], k->c[2], k->c[3]);
        n += snprintf(t + n, cap - n, "\n"); }
    meshes_to_ext(); skins_to_ext(); ext_set("SCEN", t); free(t);
}
static void scene_from_ext(void) {
    char tv[32]; if (tmpl_get("template", tv, sizeof tv)) mode2d = !strcmp(tv, "2D-ONPN");
    meshes_from_ext();
    int found = 0; memset(&sc, 0, sizeof sc); sc.sel = -1; interp_smooth = 1; lt = (Light){1.9f, 0.85f, 1.0f, 0.35f, 1, 1, 1, 0, 0, .6f}; fxc = (Fx){1, 1, 1, 1, 1, 1, 0, 0.f};
    for (int i = 0; i < D.next && !found; i++) if (!memcmp(D.ext[i].type, "SCEN", 4)) {
        found = 1; char *t = malloc(D.ext[i].len + 1); memcpy(t, D.ext[i].data, D.ext[i].len); t[D.ext[i].len] = 0;
        for (char *ln = strtok(t, "\n"); ln; ln = strtok(NULL, "\n")) {
            if (!strncmp(ln, "cam|", 4)) sscanf(ln + 4, "%f|%f|%f|%f|%f|%f|%f|%f|%f", &cyaw, &cpit, &cdist, &ctx_, &cty_, &ctz_, &c2x, &c2y, &z2d);
            else if (!strncmp(ln, "light|", 6)) { sscanf(ln + 6, "%f|%f|%f|%f|%d|%d|%d|%d|%d|%f", &lt.yaw, &lt.pit, &lt.inten, &lt.amb, &lt.shadows, &lt.spec, &lt.fog, &lt.sky, &lt.nosun, &lt.cloud); if (!(lt.cloud >= 0)) lt.cloud = 0; if (lt.cloud > 1) lt.cloud = 1; lt.sky &= 3; lt.nosun = lt.nosun != 0; }
            else if (!strncmp(ln, "fx|", 3)) { fxc.dof = 0; sscanf(ln + 3, "%d|%d|%d|%d|%d|%d|%d|%f|%d", &fxc.on, &fxc.ao, &fxc.bloom, &fxc.ssr, &fxc.shafts, &fxc.aexp, &fxc.look, &fxc.ev, &fxc.dof); fxc.dof = fxc.dof != 0; fxc.look &= 3; if (!(fxc.ev > -3.01f && fxc.ev < 3.01f)) fxc.ev = 0; }
            else if (!strncmp(ln, "anim|", 5)) { sscanf(ln + 5, "%f|%d", &dur, &interp_smooth); interp_smooth = interp_smooth != 0; if (dur < 1 || dur > 600) dur = 5; }
            else if (!strncmp(ln, "k|", 2) && sc.nk < MAXK) {
                Key *k = &sc.k[sc.nk];
                memset(k, 0, sizeof *k); int nr = sscanf(ln + 2, "%d|%f|%f|%f|%f|%f|%f|%f|%f|%f|%f|%d|%f|%f|%f|%f", &k->obj, &k->t, k->v, k->v + 1, k->v + 2, k->v + 3, k->v + 4, k->v + 5, k->v + 6, k->v + 7, k->v + 8, &k->ip, k->c, k->c + 1, k->c + 2, k->c + 3);
                if (nr >= 11 && k->obj >= 0 && k->obj < sc.n) { if (nr < 16 || k->ip < 0 || k->ip >= NIP) k->ip = 0; sc.nk++; }
            }
            else if (!strncmp(ln, "o|", 2) && sc.n < MAXO) {
                Obj *o = &sc.o[sc.n]; unsigned col = 0; memset(o, 0, sizeof *o); o->spec = -1; o->inten = 1.5f; o->range = 8; o->bounce = .4f; o->mass = 1; o->alpha = 1;
                if (sscanf(ln + 2, "%31[^|]|%d|%d|%d|%f|%f|%f|%f|%f|%f|%f|%f|%f|%x|%f|%f|%f|%f|%d|%d|%d|%d|%f|%f|%f|%d|%f|%d|%f|%f|%d|%f|%f", o->name, &o->parent, &o->shape, &o->active, o->p, o->p + 1, o->p + 2, o->r, o->r + 1, o->r + 2, o->s, o->s + 1, o->s + 2, &col, &o->spec, &o->emit, &o->inten, &o->range, &o->mesh, &o->sub, &o->mir, &o->arr, o->aoff, o->aoff + 1, o->aoff + 2, &o->bind, &o->metal, &o->phys, &o->bounce, &o->mass, &o->water, &o->alpha, &o->grad) >= 14) { if (!(o->alpha >= 0 && o->alpha <= 1)) o->alpha = 1; if (!(o->grad >= 0 && o->grad <= 1)) o->grad = 0; if (o->water < 0 || o->water > 5) o->water = 0; if (!(o->metal >= 0 && o->metal <= 1)) o->metal = 0; if (o->phys < 0 || o->phys > 2) o->phys = 0; if (!(o->bounce >= 0 && o->bounce <= 1)) o->bounce = .4f; if (!(o->mass >= .05f && o->mass <= 500)) o->mass = 1;
                    if (o->sub < 0 || o->sub > 3) o->sub = 0; if (o->mir < 0 || o->mir > 7) o->mir = 0; if (o->arr < 0 || o->arr > 64) o->arr = 0; if (o->bind < 0 || o->bind > MAXSK) o->bind = 0;
                    o->col = col | 0xff000000u; if (o->spec < 0) o->spec = o->shape == SH_PLANE ? 0 : .35f; if (o->shape == SH_MESH && (o->mesh < 0 || o->mesh >= nmesh)) o->shape = SH_EMPTY; if (o->shape < 0 || o->shape >= SH_N) o->shape = 0; if (o->parent >= sc.n) o->parent = -1; sc.n++;
                }
            }
        }
        free(t);
    }
    if (!found || !sc.n) default_scene(); else { sc.sel = 0; ptime = 0; playing = 0; ph_on = 0; skins_from_ext(); }
    anim_fps_from_tmpl(); sc_clear_undo(); cam_sync();
}
/* ================= nhập FBX: nhị phân (mảng nén zlib) và ASCII =================
 * Đọc: hình học (Mesh), cây Model (vị trí/xoay/co giãn, PreRotation), màu DiffuseColor, đơn vị và trục lên của GlobalSettings.
 * Bỏ qua: UV, texture, xương/skin, hoạt ảnh, camera, đèn. */
typedef struct { const u8 *src; size_t len, pos; u32 bb; int bc; u8 *dst; size_t dlen, dpos; int err; } Inf;
typedef struct { unsigned short count[16], symbol[288]; } Huff;
static int inf_bits(Inf *z, int n) { while (z->bc < n) { if (z->pos >= z->len) { z->err = 1; return 0; } z->bb |= (u32)z->src[z->pos++] << z->bc; z->bc += 8; } int v = (int)(z->bb & ((1u << n) - 1)); z->bb >>= n; z->bc -= n; return v; }
static void huff_build(Huff *h, const u8 *lens, int n) {
    unsigned short offs[16]; memset(h->count, 0, sizeof h->count); for (int i = 0; i < n; i++) h->count[lens[i]]++; h->count[0] = 0;
    offs[1] = 0; for (int i = 1; i < 15; i++) offs[i + 1] = (unsigned short)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (lens[i]) h->symbol[offs[lens[i]]++] = (unsigned short)i;
}
static int huff_dec(Inf *z, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) { code |= inf_bits(z, 1); int count = h->count[len]; if (code - count < first) return h->symbol[index + (code - first)]; index += count; first += count; first <<= 1; code <<= 1; if (z->err) return -1; }
    return -1;
}
static int inf_codes(Inf *z, const Huff *lc, const Huff *dc) {
    static const unsigned short LBS[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258},
        LES[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0},
        DBS[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577},
        DES[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        int sym = huff_dec(z, lc); if (sym < 0) return -1;
        if (sym < 256) { if (z->dpos >= z->dlen) return -1; z->dst[z->dpos++] = (u8)sym; }
        else if (sym == 256) return 0;
        else {
            sym -= 257; if (sym >= 29) return -1; int len = LBS[sym] + inf_bits(z, LES[sym]); int ds = huff_dec(z, dc); if (ds < 0 || ds >= 30) return -1;
            size_t dist = (size_t)DBS[ds] + (size_t)inf_bits(z, DES[ds]); if (z->err || dist > z->dpos || z->dpos + (size_t)len > z->dlen) return -1;
            for (int i = 0; i < len; i++) { z->dst[z->dpos] = z->dst[z->dpos - dist]; z->dpos++; }
        }
    }
}
static int inflate_raw(Inf *z) {
    static const u8 ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}; int last;
    do {
        last = inf_bits(z, 1); int type = inf_bits(z, 2); if (z->err) return -1;
        if (type == 0) {
            z->bb = 0; z->bc = 0; if (z->pos + 4 > z->len) return -1; unsigned len = z->src[z->pos] | (unsigned)z->src[z->pos + 1] << 8; z->pos += 4;
            if (z->pos + len > z->len || z->dpos + len > z->dlen) return -1; memcpy(z->dst + z->dpos, z->src + z->pos, len); z->pos += len; z->dpos += len;
        } else if (type == 1 || type == 2) {
            Huff lc, dc; u8 ll[320];
            if (type == 1) { for (int i = 0; i < 144; i++) ll[i] = 8; for (int i = 144; i < 256; i++) ll[i] = 9; for (int i = 256; i < 280; i++) ll[i] = 7; for (int i = 280; i < 288; i++) ll[i] = 8; huff_build(&lc, ll, 288); for (int i = 0; i < 30; i++) ll[i] = 5; huff_build(&dc, ll, 30); }
            else {
                int nlen = inf_bits(z, 5) + 257, ndist = inf_bits(z, 5) + 1, ncode = inf_bits(z, 4) + 4; u8 cl[19]; Huff cc; if (nlen > 286 || ndist > 30) return -1;
                memset(cl, 0, sizeof cl); for (int i = 0; i < ncode; i++) cl[ORDER[i]] = (u8)inf_bits(z, 3); huff_build(&cc, cl, 19);
                int idx = 0; while (idx < nlen + ndist) {
                    int sym = huff_dec(z, &cc); if (sym < 0) return -1;
                    if (sym < 16) ll[idx++] = (u8)sym;
                    else { int rep, val = 0; if (sym == 16) { if (!idx) return -1; val = ll[idx - 1]; rep = 3 + inf_bits(z, 2); } else if (sym == 17) rep = 3 + inf_bits(z, 3); else rep = 11 + inf_bits(z, 7);
                        if (idx + rep > nlen + ndist) return -1; while (rep--) ll[idx++] = (u8)val; }
                }
                huff_build(&lc, ll, nlen); huff_build(&dc, ll + nlen, ndist);
            }
            if (inf_codes(z, &lc, &dc) < 0) return -1;
        } else return -1;
    } while (!last);
    return 0;
}
static int inflate_zlib(const u8 *src, size_t n, u8 *dst, size_t dlen) {
    if (n < 2) return 0; Inf z; memset(&z, 0, sizeof z); z.src = src + 2; z.len = n - 2; z.dst = dst; z.dlen = dlen; return inflate_raw(&z) == 0 && z.dpos == dlen;
}
/* ---- đọc ZIP trong bộ nhớ (stored + deflate, zip64 cơ bản) ---- */
typedef struct { char name[300]; u32 method; unsigned long long csize, usize, loff; } ZE;
static u32 rd32(const u8 *p);
static unsigned long long rd64(const u8 *p);
static u32 rd16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static int zip_open(const u8 *b, size_t n, ZE **out) {
    *out = NULL; if (n < 22) return -1;
    size_t e = n - 22, lim = n > 65557 ? n - 65557 : 0; int found = 0;
    for (;; e--) { if (rd32(b + e) == 0x06054b50u) { found = 1; break; } if (e == lim) break; }
    if (!found) return -1;
    unsigned long long cnt = rd16(b + e + 10), cdo = rd32(b + e + 16);
    if ((cnt == 0xffff || cdo == 0xffffffffu) && e >= 20 && rd32(b + e - 20) == 0x07064b50u) {
        unsigned long long z64 = rd64(b + e - 20 + 8); if (z64 + 56 <= n && rd32(b + z64) == 0x06064b50u) { cnt = rd64(b + z64 + 32); cdo = rd64(b + z64 + 48); } }
    if (cdo >= n || cnt > 200000) return -1;
    ZE *z = calloc((size_t)cnt + 1, sizeof *z); if (!z) return -1; size_t p = (size_t)cdo; int k = 0;
    for (unsigned long long i = 0; i < cnt; i++) {
        if (p + 46 > n || rd32(b + p) != 0x02014b50u) break;
        u32 method = rd16(b + p + 10), nl = rd16(b + p + 28), el = rd16(b + p + 30), cl = rd16(b + p + 32); unsigned long long cs = rd32(b + p + 20), us = rd32(b + p + 24), lo = rd32(b + p + 42);
        if (p + 46 + nl + el + cl > n) break;
        if (cs == 0xffffffffu || us == 0xffffffffu || lo == 0xffffffffu) { size_t q = p + 46 + nl, qe = q + el; while (q + 4 <= qe) { u32 id = rd16(b + q), sz = rd16(b + q + 2);
            if (id == 1) { size_t r = q + 4; if (us == 0xffffffffu && r + 8 <= qe) { us = rd64(b + r); r += 8; } if (cs == 0xffffffffu && r + 8 <= qe) { cs = rd64(b + r); r += 8; } if (lo == 0xffffffffu && r + 8 <= qe) lo = rd64(b + r); } q += 4 + sz; } }
        ZE *ze = &z[k]; size_t c2 = nl < sizeof ze->name - 1 ? nl : sizeof ze->name - 1; memcpy(ze->name, b + p + 46, c2); ze->name[c2] = 0; for (char *c = ze->name; *c; c++) if (*c == '\\') *c = '/';
        ze->method = method; ze->csize = cs; ze->usize = us; ze->loff = lo; p += 46 + nl + el + cl;
        size_t L = strlen(ze->name); if (L && ze->name[L - 1] == '/') continue;   /* thư mục */
        k++;
    }
    *out = z; return k;
}
static u8 *zip_get(const u8 *b, size_t n, const ZE *e, size_t *outn) {
    *outn = 0; if (e->loff + 30 > n || rd32(b + e->loff) != 0x04034b50u) return NULL;
    size_t ds = (size_t)e->loff + 30 + rd16(b + e->loff + 26) + rd16(b + e->loff + 28); if (ds > n || e->csize > n - ds || e->usize > (1ull << 31)) return NULL;
    u8 *o = malloc((size_t)e->usize + 1); if (!o) return NULL;
    if (e->method == 0) { if (e->csize != e->usize) { free(o); return NULL; } memcpy(o, b + ds, (size_t)e->usize); }
    else if (e->method == 8) { Inf z; memset(&z, 0, sizeof z); z.src = b + ds; z.len = (size_t)e->csize; z.dst = o; z.dlen = (size_t)e->usize; if (inflate_raw(&z) != 0 || z.dpos != e->usize) { free(o); return NULL; } }
    else { free(o); return NULL; }
    *outn = (size_t)e->usize; return o;
}
/* ---- nguồn tìm texture: trong ZIP, hoặc trên đĩa (quét thư mục quanh tệp FBX rồi tăng dần lên thư mục cha) ---- */
static int lc_cmp(const char *a, const char *b) { while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; } return tolower((unsigned char)*a) - tolower((unsigned char)*b); }
static int ends_ci(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !lc_cmp(s + a - b, e); }
static int is_img_name(const char *s) { static const char *E[] = {".png", ".jpg", ".jpeg", ".bmp", ".tga"}; for (int i = 0; i < 5; i++) if (strlen(s) > strlen(E[i]) && ends_ci(s, E[i])) return 1; return 0; }
typedef struct { char *key, *path; int zi; } TIx;
static struct { int kind; const u8 *zb; size_t zn; ZE *ze; char fbxdir[700]; char roots[5][700]; int nroots, level, nfiles; TIx *ix; int nix, cap; } tsrc;   /* kind: 0 không có, 1 zip, 2 đĩa */
static void tix_clear(void) { for (int i = 0; i < tsrc.nix; i++) { free(tsrc.ix[i].key); free(tsrc.ix[i].path); } free(tsrc.ix); tsrc.ix = NULL; tsrc.nix = tsrc.cap = 0; }
static void tix_add(const char *path, int zi) {
    const char *base = strrchr(path, '/'); base = base ? base + 1 : path; if (tsrc.nix == tsrc.cap) { tsrc.cap = tsrc.cap ? tsrc.cap * 2 : 256; tsrc.ix = realloc(tsrc.ix, sizeof(TIx) * tsrc.cap); }
    TIx *x = &tsrc.ix[tsrc.nix++]; x->key = strdup(base); for (char *c = x->key; *c; c++) *c = (char)tolower((unsigned char)*c); x->path = strdup(path); x->zi = zi;
}
static void tsrc_scan(const char *dir, int depth) {
    if (depth > 8 || tsrc.nfiles > 60000) return; DIR *d = opendir(dir); if (!d) return; struct dirent *e;
    while ((e = readdir(d))) {
        const char *nm = e->d_name; if (nm[0] == '.') continue; char p[1100]; snprintf(p, sizeof p, "%s/%s", dir, nm); int isdir = e->d_type == DT_DIR, isreg = e->d_type == DT_REG, lnk = e->d_type == DT_LNK;
        if (e->d_type == DT_UNKNOWN || lnk) { struct stat st; if (stat(p, &st) == 0) { isdir = S_ISDIR(st.st_mode); isreg = S_ISREG(st.st_mode); } }
        if (isdir) { if (!lnk) tsrc_scan(p, depth + 1); } else if (isreg && is_img_name(nm)) { tsrc.nfiles++; tix_add(p, -1); }
    }
    closedir(d);
}
static int tsrc_expand(void) { if (tsrc.kind != 2 || tsrc.level >= tsrc.nroots) return 0; tix_clear(); tsrc.nfiles = 0; tsrc_scan(tsrc.roots[tsrc.level], 0); tsrc.level++; return 1; }
static void tsrc_none(void) { tix_clear(); free(tsrc.ze); memset(&tsrc, 0, sizeof tsrc); }
static void tsrc_set_dir(const char *fbxpath) {   /* texture nằm cạnh FBX hay ở thư mục anh em (textures/, ...): quét dần lên tối đa 3 cấp cha */
    tsrc_none(); tsrc.kind = 2; char d[700]; snprintf(d, sizeof d, "%s", fbxpath); char *sl = strrchr(d, '/'); if (sl) *sl = 0; else snprintf(d, sizeof d, "."); snprintf(tsrc.fbxdir, sizeof tsrc.fbxdir, "%s", d);
    for (int i = 0; i < 4; i++) { snprintf(tsrc.roots[tsrc.nroots++], 700, "%s", d); sl = strrchr(d, '/'); if (!sl || sl == d) break; *sl = 0; }
    tsrc_expand();
}
static void tsrc_set_zip(const u8 *b, size_t n, ZE *ze, int nze, const char *fbxentry) {
    tsrc_none(); tsrc.kind = 1; tsrc.zb = b; tsrc.zn = n; tsrc.ze = ze; snprintf(tsrc.fbxdir, sizeof tsrc.fbxdir, "%s", fbxentry); char *sl = strrchr(tsrc.fbxdir, '/'); if (sl) sl[1] = 0; else tsrc.fbxdir[0] = 0;
    for (int i = 0; i < nze; i++) { const char *bn = strrchr(ze[i].name, '/'); bn = bn ? bn + 1 : ze[i].name; if (is_img_name(ze[i].name) && !strstr(ze[i].name, "__MACOSX") && bn[0] != '.') tix_add(ze[i].name, i); }
}
static int common_dir(const char *a, const char *b) { int last = 0; for (int i = 0; a[i] && b[i] && tolower((unsigned char)a[i]) == tolower((unsigned char)b[i]); i++) if (a[i] == '/') last = i + 1; return last; }
static int tsrc_lookup(const char *ref) {   /* chọn tệp cùng tên (không phân biệt hoa thường); ưu tiên khớp đuôi đường dẫn và gần thư mục FBX nhất */
    char r[600]; snprintf(r, sizeof r, "%s", ref); for (char *c = r; *c; c++) if (*c == '\\') *c = '/';
    const char *base = strrchr(r, '/'); base = base ? base + 1 : r; if (!*base) return -1;
    char key[300], stem[300]; snprintf(key, sizeof key, "%s", base); for (char *c = key; *c; c++) *c = (char)tolower((unsigned char)*c); snprintf(stem, sizeof stem, "%s", key); char *dt = strrchr(stem, '.'); if (dt) *dt = 0;
    const char *tail = r; while (!strncmp(tail, "../", 3) || !strncmp(tail, "./", 2)) tail += tail[1] == '.' ? 3 : 2; int hastail = strchr(tail, '/') != NULL; if (tail[0] == '/' || (tail[0] && tail[1] == ':')) hastail = 0;
    int best = -1; long bs = -1;
    for (int i = 0; i < tsrc.nix; i++) {
        const TIx *x = &tsrc.ix[i]; int exact = !strcmp(x->key, key), seq = 0;
        if (!exact) { char xs[300]; snprintf(xs, sizeof xs, "%s", x->key); char *d2 = strrchr(xs, '.'); if (d2) *d2 = 0; seq = !strcmp(xs, stem); }
        if (!exact && !seq) continue;
        long sc = (exact ? 1000000 : 0) + (hastail && ends_ci(x->path, tail) ? 500000 : 0) + common_dir(x->path, tsrc.fbxdir); if (sc > bs) { bs = sc; best = i; }
    }
    return best;
}
static u8 *tsrc_load(const char *ref, char *outname, size_t cap, size_t *n) {
    *n = 0; if (!tsrc.kind) return NULL; int i;
    for (;;) { i = tsrc_lookup(ref); if (i >= 0) break; if (!tsrc_expand()) return NULL; }
    const char *p = tsrc.ix[i].path, *bs = strrchr(p, '/'); snprintf(outname, cap, "%s", bs ? bs + 1 : p);
    if (tsrc.kind == 1) return zip_get(tsrc.zb, tsrc.zn, &tsrc.ze[tsrc.ix[i].zi], n);
    FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); if (sz <= 0 || sz > (256L << 20)) { fclose(f); return NULL; }
    u8 *b = malloc((size_t)sz); if (!b) { fclose(f); return NULL; } if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; } fclose(f); *n = (size_t)sz; return b;
}
/* ---- cây nút FBX ---- */
typedef struct { char t, k; long long i; double d; size_t off, len; unsigned cnt, enc, clen; } FP;   /* t: N số, s chuỗi, A mảng */
typedef struct { char name[40]; int p0, np, kid, next, last; } FN;
typedef struct { const u8 *b; size_t n; int ascii; unsigned ver; FN *nd; int nn, ncap; FP *pr; int npr, pcap; } FBX;
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static unsigned long long rd64(const u8 *p) { unsigned long long v; memcpy(&v, p, 8); return v; }
static int fn_add(FBX *f, const char *name, size_t nl, int parent) {
    if (f->nn == f->ncap) { f->ncap = f->ncap ? f->ncap * 2 : 256; f->nd = realloc(f->nd, sizeof(FN) * f->ncap); }
    int i = f->nn++; FN *n = &f->nd[i]; memset(n, 0, sizeof *n); if (nl > 39) nl = 39; memcpy(n->name, name, nl); n->kid = n->next = n->last = -1; n->p0 = f->npr;
    if (parent >= 0) { FN *pp = &f->nd[parent]; if (pp->last >= 0) f->nd[pp->last].next = i; else pp->kid = i; pp->last = i; }
    return i;
}
static void fp_add(FBX *f, FP p) { if (f->npr == f->pcap) { f->pcap = f->pcap ? f->pcap * 2 : 1024; f->pr = realloc(f->pr, sizeof(FP) * f->pcap); } f->pr[f->npr++] = p; }
static int fb_list(FBX *f, size_t *pos, size_t end, int depth, int parent) {   /* FBX nhị phân */
    while (*pos < end) {
        size_t p = *pos, hdr; unsigned long long eo, np, pl; unsigned nl;
        if (f->ver >= 7500) { if (p + 25 > f->n) return -1; eo = rd64(f->b + p); np = rd64(f->b + p + 8); pl = rd64(f->b + p + 16); nl = f->b[p + 24]; hdr = 25; }
        else { if (p + 13 > f->n) return -1; eo = rd32(f->b + p); np = rd32(f->b + p + 4); pl = rd32(f->b + p + 8); nl = f->b[p + 12]; hdr = 13; }
        if (eo == 0) { *pos = p + hdr; return 0; }
        if (eo > f->n || eo <= p + hdr + nl || depth > 40 || np > 100000000ull) return -1;
        int ni = fn_add(f, (const char *)f->b + p + hdr, nl, parent); size_t q = p + hdr + nl, pe = q + pl; if (pe > eo) return -1;
        for (unsigned long long k = 0; k < np; k++) {
            if (q >= pe) return -1; char t = (char)f->b[q++]; FP fp; memset(&fp, 0, sizeof fp);
            switch (t) {
            case 'Y': { short v; if (q + 2 > pe) return -1; memcpy(&v, f->b + q, 2); q += 2; fp.t = 'N'; fp.i = v; fp.d = v; } break;
            case 'C': if (q + 1 > pe) return -1; fp.t = 'N'; fp.i = f->b[q]; fp.d = (double)fp.i; q += 1; break;
            case 'I': { int v; if (q + 4 > pe) return -1; memcpy(&v, f->b + q, 4); q += 4; fp.t = 'N'; fp.i = v; fp.d = v; } break;
            case 'F': { float v; if (q + 4 > pe) return -1; memcpy(&v, f->b + q, 4); q += 4; fp.t = 'N'; fp.d = v; fp.i = (long long)v; } break;
            case 'D': { double v; if (q + 8 > pe) return -1; memcpy(&v, f->b + q, 8); q += 8; fp.t = 'N'; fp.d = v; fp.i = (long long)v; } break;
            case 'L': { long long v; if (q + 8 > pe) return -1; memcpy(&v, f->b + q, 8); q += 8; fp.t = 'N'; fp.i = v; fp.d = (double)v; } break;
            case 'S': case 'R': { if (q + 4 > pe) return -1; u32 l = rd32(f->b + q); q += 4; if (q + l > pe) return -1; fp.t = 's'; fp.off = q; fp.len = l; q += l; } break;
            case 'f': case 'd': case 'i': case 'l': case 'b': {
                if (q + 12 > pe) return -1; u32 cnt = rd32(f->b + q), enc = rd32(f->b + q + 4), cl = rd32(f->b + q + 8); q += 12;
                size_t es = (t == 'f' || t == 'i') ? 4 : (t == 'd' || t == 'l') ? 8 : 1, bytes = enc ? cl : (size_t)cnt * es; if (q + bytes > pe) return -1;
                fp.t = 'A'; fp.k = t; fp.off = q; fp.cnt = cnt; fp.enc = enc; fp.clen = cl; q += bytes;
            } break;
            default: return -1;
            }
            fp_add(f, fp);
        }
        f->nd[ni].np = (int)np; size_t p2 = pe;
        if (p2 < eo) { if (fb_list(f, &p2, eo, depth + 1, ni) < 0) return -1; }
        *pos = eo;
    }
    return 0;
}
static void fa_skip(const char **s) { for (;;) { while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n') (*s)++; if (**s == ';') { while (**s && **s != '\n') (*s)++; } else break; } }
static int fa_list(FBX *f, const char **s, int depth, int parent) {   /* FBX ASCII */
    for (;;) {
        fa_skip(s); char c = **s; if (!c) return 0; if (c == '}') { (*s)++; return 0; }
        const char *a = *s; while (**s && **s != ':' && **s != '\n') (*s)++; if (**s != ':') return -1;
        int ni = fn_add(f, a, (size_t)(*s - a), parent); (*s)++; f->nd[ni].p0 = f->npr; int np = 0;
        if (!strcmp(f->nd[ni].name, "a")) {   /* khối số của một mảng, kéo dài tới '}' */
            const char *st = *s; while (**s && **s != '}') (*s)++; FP fp; memset(&fp, 0, sizeof fp); fp.t = 'A'; fp.k = 'a'; fp.off = (size_t)(st - (const char *)f->b); fp.len = (size_t)(*s - st); fp_add(f, fp); f->nd[ni].np = 1; continue;
        }
        for (;;) {
            while (**s == ' ' || **s == '\t') (*s)++; char c2 = **s; if (c2 == '\n' || c2 == '\r' || !c2 || c2 == '{') break;
            if (c2 == ',') { (*s)++; while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n') (*s)++; continue; }
            FP fp; memset(&fp, 0, sizeof fp);
            if (c2 == '"') { const char *q = ++(*s); while (**s && **s != '"') (*s)++; fp.t = 's'; fp.off = (size_t)(q - (const char *)f->b); fp.len = (size_t)(*s - q); if (**s == '"') (*s)++; }
            else if (c2 == '*') { (*s)++; char *e; fp.d = strtod(*s, &e); *s = e; fp.i = (long long)fp.d; fp.t = 'N'; }
            else if (c2 == '-' || c2 == '+' || c2 == '.' || (c2 >= '0' && c2 <= '9')) { char *e; fp.d = strtod(*s, &e); fp.i = strtoll(*s, NULL, 10); if (e == *s) return -1; *s = e; fp.t = 'N'; }
            else { const char *q = *s; while (**s && **s != ',' && **s != '\n' && **s != '{' && **s != ' ') (*s)++; fp.t = 's'; fp.off = (size_t)(q - (const char *)f->b); fp.len = (size_t)(*s - q); }
            fp_add(f, fp); np++;
        }
        f->nd[ni].np = np;
        if (**s == '{') { (*s)++; if (depth > 40 || fa_list(f, s, depth + 1, ni) < 0) return -1; }
    }
}
static int nkid(const FBX *f, int n, const char *name) { for (int k = f->nd[n].kid; k >= 0; k = f->nd[k].next) if (!strcmp(f->nd[k].name, name)) return k; return -1; }
static double nnum(const FBX *f, int n, int i, double def) { if (i < 0 || i >= f->nd[n].np) return def; const FP *p = &f->pr[f->nd[n].p0 + i]; return p->t == 'N' ? p->d : def; }
static long long nint(const FBX *f, int n, int i) { if (i < 0 || i >= f->nd[n].np) return 0; const FP *p = &f->pr[f->nd[n].p0 + i]; return p->t == 'N' ? p->i : 0; }
static void nstr(const FBX *f, int n, int i, char *out, size_t cap) {   /* nhị phân: "Tên\0\1Lớp"; ASCII: "Lớp::Tên" */
    out[0] = 0; if (i < 0 || i >= f->nd[n].np) return; const FP *p = &f->pr[f->nd[n].p0 + i]; if (p->t != 's') return;
    const char *s = (const char *)f->b + p->off; size_t l = 0; while (l < p->len && s[l]) l++;
    if (f->ascii) for (size_t k = 0; k + 1 < l; k++) if (s[k] == ':' && s[k + 1] == ':') { s += k + 2; l -= k + 2; break; }
    if (l >= cap) l = cap - 1; memcpy(out, s, l); out[l] = 0;
}
static double *farr(const FBX *f, int n, size_t *cnt) {   /* mảng số của nút n, trả về double (giải nén nếu cần) */
    *cnt = 0;
    if (f->ascii) {
        int a = nkid(f, n, "a"); if (a < 0 || f->nd[a].np < 1) return NULL; const FP *q = &f->pr[f->nd[a].p0]; size_t cap = 1024, c = 0; double *out = malloc(cap * sizeof *out); if (!out) return NULL;
        const char *s = (const char *)f->b + q->off, *e = s + q->len;
        while (s < e) { while (s < e && (*s == ',' || *s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')) s++; if (s >= e) break; char *en; double v = strtod(s, &en); if (en == s) break;
            if (c == cap) { cap *= 2; double *t = realloc(out, cap * sizeof *out); if (!t) { free(out); return NULL; } out = t; } out[c++] = v; s = en; }
        *cnt = c; return out;
    }
    if (f->nd[n].np < 1) return NULL; const FP *p = &f->pr[f->nd[n].p0]; if (p->t != 'A') return NULL;
    size_t es = (p->k == 'f' || p->k == 'i') ? 4 : (p->k == 'd' || p->k == 'l') ? 8 : 1, rawb = (size_t)p->cnt * es; const u8 *raw = f->b + p->off; u8 *tmp = NULL;
    if (p->enc == 1) { tmp = malloc(rawb + 8); if (!tmp || !inflate_zlib(f->b + p->off, p->clen, tmp, rawb)) { free(tmp); return NULL; } raw = tmp; }
    double *out = malloc((size_t)p->cnt * sizeof *out + 8); if (!out) { free(tmp); return NULL; }
    for (u32 i = 0; i < p->cnt; i++) {
        if (p->k == 'f') { float v; memcpy(&v, raw + 4 * (size_t)i, 4); out[i] = v; } else if (p->k == 'd') { double v; memcpy(&v, raw + 8 * (size_t)i, 8); out[i] = v; }
        else if (p->k == 'i') { int v; memcpy(&v, raw + 4 * (size_t)i, 4); out[i] = v; } else if (p->k == 'l') { long long v; memcpy(&v, raw + 8 * (size_t)i, 8); out[i] = (double)v; } else out[i] = raw[i];
    }
    free(tmp); *cnt = p->cnt; return out;
}
static int p70(const FBX *f, int node, const char *name, double *v, int cnt, double def) {   /* đọc P trong Properties70 */
    for (int i = 0; i < cnt; i++) v[i] = def; int pp = nkid(f, node, "Properties70"); if (pp < 0) return 0;
    for (int k = f->nd[pp].kid; k >= 0; k = f->nd[k].next) { char nm[48]; nstr(f, k, 0, nm, sizeof nm); if (strcmp(nm, name)) continue; for (int i = 0; i < cnt; i++) v[i] = nnum(f, k, 4 + i, def); return 1; }
    return 0;
}
static void fbx_euler(const double *pre, const double *rot, float *out) {   /* Euler FBX (R = Rz*Ry*Rx, có PreRotation) -> Euler của editor (R = Ry*Rx*Rz), đơn vị độ */
    float R[9], Rp[9], Rl[9]; double zero[3] = {0, 0, 0};
    for (int pass = 0; pass < 2; pass++) { const double *d = pass ? rot : pre; if (!d) d = zero; float a = (float)d[0] * 0.0174533f, b = (float)d[1] * 0.0174533f, c = (float)d[2] * 0.0174533f, T[9];
        float Rx[9] = {1, 0, 0, 0, cosf(a), -sinf(a), 0, sinf(a), cosf(a)}, Ry[9] = {cosf(b), 0, sinf(b), 0, 1, 0, -sinf(b), 0, cosf(b)}, Rz[9] = {cosf(c), -sinf(c), 0, sinf(c), cosf(c), 0, 0, 0, 1};
        m3mul(Rz, Ry, T); m3mul(T, Rx, pass ? Rl : Rp); }
    m3mul(Rp, Rl, R);
    float sa = -R[5]; if (sa > 1) sa = 1; if (sa < -1) sa = -1; float a = asinf(sa), b, c;
    if (fabsf(cosf(a)) > 1e-4f) { b = atan2f(R[2], R[8]); c = atan2f(R[3], R[4]); } else { c = 0; b = atan2f(-R[6], R[0]); }
    out[0] = a * 57.29578f; out[1] = b * 57.29578f; out[2] = c * 57.29578f;
}
static int fbx_geo(const FBX *f, int k, const char *name) {   /* Geometry -> mesh (đa giác chia quạt thành tam giác), kèm UV và ô vật liệu theo mặt */
    int vn = nkid(f, k, "Vertices"), pn = nkid(f, k, "PolygonVertexIndex"); if (vn < 0 || pn < 0) return -1;
    size_t nvd, ni; double *vd = farr(f, vn, &nvd), *id = farr(f, pn, &ni); if (!vd || !id) { free(vd); free(id); return -1; }
    int nv = (int)(nvd / 3); size_t nt = 0, run = 0; for (size_t i = 0; i < ni; i++) { run++; if (id[i] < 0) { if (run >= 3) nt += run - 2; run = 0; } }
    if (nv < 3 || nt == 0 || nt > 1500000) { free(vd); free(id); return -2; }
    float *v = malloc((size_t)nv * 12); int *t = malloc(nt * 12); if (!v || !t) { free(vd); free(id); free(v); free(t); return -1; }
    for (int i = 0; i < nv * 3; i++) v[i] = (float)vd[i];
    int uvmode = 0, uvidx = 0; double *ud = NULL, *ui = NULL; size_t nud = 0, nui = 0;
    int ln = nkid(f, k, "LayerElementUV");
    if (ln >= 0) { char mp[32] = "", rf[32] = ""; int a = nkid(f, ln, "MappingInformationType"), b = nkid(f, ln, "ReferenceInformationType"), u = nkid(f, ln, "UV"), x = nkid(f, ln, "UVIndex");
        if (a >= 0) nstr(f, a, 0, mp, sizeof mp); if (b >= 0) nstr(f, b, 0, rf, sizeof rf); if (u >= 0) ud = farr(f, u, &nud);
        if (ud && nud >= 2) { uvmode = !strcmp(mp, "ByPolygonVertex") ? 1 : (!strcmp(mp, "ByVertice") || !strcmp(mp, "ByVertex")) ? 2 : 0;
            if (uvmode && (!strcmp(rf, "IndexToDirect") || !strcmp(rf, "Index")) && x >= 0) { ui = farr(f, x, &nui); uvidx = ui != NULL; } } }
    int allsame = 1; double *md = NULL; size_t nmd = 0;
    int lm = nkid(f, k, "LayerElementMaterial");
    if (lm >= 0) { char mp[32] = ""; int a = nkid(f, lm, "MappingInformationType"), mt = nkid(f, lm, "Materials"); if (a >= 0) nstr(f, a, 0, mp, sizeof mp); if (mt >= 0) md = farr(f, mt, &nmd); allsame = !md || nmd == 0 || strcmp(mp, "ByPolygon") != 0; }
    float *uvT = uvmode ? malloc(nt * 24 + 4) : NULL; u8 *ts = allsame ? NULL : calloc(nt + 1, 1); int nslot = 1; if (uvmode && !uvT) uvmode = 0;
    size_t w = 0, pi = 0; int poly[256], pvp[256], pc = 0;
    for (size_t i = 0; i < ni; i++) {
        int ix = (int)id[i], end = ix < 0; if (end) ix = ~ix; if (ix < 0 || ix >= nv) ix = 0; if (pc < 256) { pvp[pc] = (int)i; poly[pc++] = ix; }
        if (end) {
            int slot = 0; if (ts && pi < nmd) { slot = (int)md[pi]; if (slot < 0) slot = 0; if (slot >= MAXSLOT) slot = MAXSLOT - 1; if (slot + 1 > nslot) nslot = slot + 1; }
            for (int j = 1; j + 1 < pc && w + 3 <= nt * 3; j++) {
                size_t ti = w / 3; int cs[3] = {0, j, j + 1};
                for (int c = 0; c < 3; c++) {
                    t[w++] = poly[cs[c]];
                    if (uvmode) { size_t key = uvmode == 1 ? (size_t)pvp[cs[c]] : (size_t)poly[cs[c]]; size_t ui_ = uvidx ? (key < nui ? (size_t)ui[key] : 0) : key; if (ui_ * 2 + 1 >= nud) ui_ = 0; uvT[ti * 6 + c * 2] = (float)ud[ui_ * 2]; uvT[ti * 6 + c * 2 + 1] = (float)ud[ui_ * 2 + 1]; }
                }
                if (ts) ts[ti] = (u8)slot;
            }
            pc = 0; pi++;
        }
    }
    free(vd); free(id); free(ud); free(ui); free(md);
    int m = mesh_add(name, v, nv, t, (int)(w / 3)); if (m < 0) { free(uvT); free(ts); return m; }
    MUV[MESH0 + m] = uvT; MTs[MESH0 + m] = ts; MNS[MESH0 + m] = nslot; return m;
}
static int tex_prop_score(const char *p) {   /* 0 = không phải màu khuếch tán; 3 = chắc chắn là ảnh màu chính */
    char l[64]; size_t n = strlen(p); if (n > 63) n = 63; for (size_t i = 0; i < n; i++) l[i] = (char)tolower((unsigned char)p[i]); l[n] = 0;
    static const char *BAD[] = {"normal", "bump", "spec", "emiss", "opac", "transp", "reflect", "displ", "shini", "ambient", "metal", "rough", "occl", "gloss", "height"};
    for (size_t i = 0; i < sizeof BAD / sizeof *BAD; i++) if (strstr(l, BAD[i])) return 0;
    if (strstr(l, "diffuse") || strstr(l, "base") || strstr(l, "albedo")) return 3; if (strstr(l, "color") || strstr(l, "colour")) return 2; return 1;
}
typedef struct { long long id; char path[260]; int vid, tex, tried; } FT;   /* nút Texture */
typedef struct { long long id; size_t off, len; char path[260]; } FV;      /* nút Video (có thể chứa ảnh nhúng) */
static void tail_copy(char *dst, size_t cap, const char *src) { size_t l = strlen(src); if (l >= cap) { src += l - (cap - 1); } snprintf(dst, cap, "%s", src); }
static void fbx_path(const FBX *f, int k, char *out, size_t cap) {   /* ưu tiên RelativeFilename (có cấu trúc thư mục), sau đó FileName */
    static const char *N[] = {"RelativeFilename", "FileName", "Filename"}; char tmp[1100]; out[0] = 0;
    for (int i = 0; i < 3; i++) { int a = nkid(f, k, N[i]); if (a >= 0) { nstr(f, a, 0, tmp, sizeof tmp); if (tmp[0]) { tail_copy(out, cap, tmp); return; } } }
}
static int fbx_load_tex(const FBX *f, const FT *t, const FV *fv, int nfv) {
    const char *bn = strrchr(t->path, '/'), *bb = strrchr(t->path, '\\'); if (bb && (!bn || bb > bn)) bn = bb; bn = bn ? bn + 1 : t->path;
    if (t->vid >= 0 && t->vid < nfv && !f->ascii && fv[t->vid].len > 16) { char nm[64]; if (bn[0]) snprintf(nm, sizeof nm, "%s", bn); else snprintf(nm, sizeof nm, "embedded%d", t->vid); return tex_add(nm, f->b + fv[t->vid].off, fv[t->vid].len); }
    if (!t->path[0]) return -1;
    size_t n; char nm[80]; u8 *raw = tsrc_load(t->path, nm, sizeof nm, &n); if (!raw) return -1; int r = tex_add(nm, raw, n); free(raw); return r;
}
/* normal map: "NormalMap", hoặc "Bump" trỏ tới ảnh có tên kiểu *normal* / *nrm* (Bump thường là ảnh độ cao) */
static int is_normal_link(const char *prop, const char *path) {
    char a[64], b[260]; size_t i; for (i = 0; prop[i] && i < 63; i++) a[i] = (char)tolower((unsigned char)prop[i]); a[i] = 0;
    for (i = 0; path[i] && i < 259; i++) b[i] = (char)tolower((unsigned char)path[i]); b[i] = 0;
    const char *base = strrchr(b, '/'), *bs = strrchr(b, '\\'); if (bs && (!base || bs > base)) base = bs; base = base ? base + 1 : b;
    return strstr(a, "normal") || (strstr(a, "bump") && (strstr(base, "normal") || strstr(base, "nrm")));
}
/* FBX không nối normal map: đoán theo tên ảnh màu, vd. x_baseColor.png -> x_normal.png */
static int guess_normal(const char *diffuse) {
    static const char *SUF[] = {"basecolor", "base_color", "diffuse", "albedo", "color", "diff"}, *NEW_[] = {"normal", "Normal", "nrm"}, *EXT[] = {".png", ".jpg", ".jpeg", ".tga"};
    const char *base = strrchr(diffuse, '/'), *bs = strrchr(diffuse, '\\'); if (bs && (!base || bs > base)) base = bs; base = base ? base + 1 : diffuse;
    char low[260]; size_t i; for (i = 0; base[i] && i < 259; i++) low[i] = (char)tolower((unsigned char)base[i]); low[i] = 0;
    for (int k = 0; k < 6; k++) { const char *h = strstr(low, SUF[k]); if (!h) continue; int pre = (int)(h - low);
        for (int a = 0; a < 3; a++) for (int e = 0; e < 4; e++) { char ref[300], nm[80]; snprintf(ref, sizeof ref, "%.*s%s%s", pre, base, NEW_[a], EXT[e]);
            size_t n; u8 *raw = tsrc_load(ref, nm, sizeof nm, &n); if (raw) { int r = tex_add(nm, raw, n); free(raw); return r; } }
        return -1; }
    return -1;
}
typedef struct { long long id, parent; int geo, objidx, created, skip, nmats, mats[MAXSLOT]; double t[3], r[3], s[3], pre[3]; u32 col; char name[32]; } FM;
static int import_fbx_mem(const u8 *buf, size_t n, const char *label) {
    FBX f; memset(&f, 0, sizeof f); char *txt = NULL; int rc = -1; FM *fm = NULL; struct { long long id; int mesh; } *fg = NULL; struct { long long id; u32 col; int ft, fprio, tex, nft1, ntex1; } *fa = NULL; FT *ft = NULL; FV *fvd = NULL; int nft = 0, nfv = 0;
    if (n >= 27 && !memcmp(buf, "Kaydara FBX Binary", 18)) {
        f.b = buf; f.n = n; f.ver = rd32(buf + 23); fn_add(&f, "", 0, -1); size_t pos = 27; if (fb_list(&f, &pos, n, 0, 0) < 0 && f.nn < 3) { set_msg("FBX: BAD BINARY FILE"); goto done; }
    } else if (n > 8 && (!memcmp(buf, "; FBX", 5) || strstr((const char *)buf, "FBXHeaderExtension"))) {
        txt = malloc(n + 1); if (!txt) goto done; memcpy(txt, buf, n); txt[n] = 0; f.b = (const u8 *)txt; f.n = n; f.ascii = 1; fn_add(&f, "", 0, -1);
        const char *sp = txt; if (fa_list(&f, &sp, 0, 0) < 0 && f.nn < 3) { set_msg("FBX: BAD ASCII FILE"); goto done; }
    } else { set_msg("NOT AN FBX FILE"); goto done; }
    int objs = nkid(&f, 0, "Objects"), conns = nkid(&f, 0, "Connections"), gs = nkid(&f, 0, "GlobalSettings");
    if (objs < 0) { set_msg("FBX: NO OBJECTS"); goto done; }
    double up = 1, us = 1; if (gs >= 0) { double v[1]; if (p70(&f, gs, "UpAxis", v, 1, 1)) up = v[0]; if (p70(&f, gs, "UnitScaleFactor", v, 1, 1)) us = v[0]; }
    if (us <= 0) us = 1;
    int cap = 0; for (int k = f.nd[objs].kid; k >= 0; k = f.nd[k].next) cap++;
    fm = calloc((size_t)cap + 1, sizeof *fm); fg = calloc((size_t)cap + 1, sizeof *fg); fa = calloc((size_t)cap + 1, sizeof *fa); ft = calloc((size_t)cap + 1, sizeof *ft); fvd = calloc((size_t)cap + 1, sizeof *fvd); if (!fm || !fg || !fa || !ft || !fvd) goto done;
    int nfm = 0, nfg = 0, nfa = 0, toobig = 0;
    for (int k = f.nd[objs].kid; k >= 0; k = f.nd[k].next) {
        const char *nm = f.nd[k].name; char name[64], sub[24];
        if (!strcmp(nm, "Geometry")) { nstr(&f, k, 1, name, sizeof name); nstr(&f, k, 2, sub, sizeof sub); if (strcmp(sub, "Mesh")) continue;
            int m = fbx_geo(&f, k, name[0] ? name : "Mesh"); if (m == -2) toobig++; if (m >= 0) { fg[nfg].id = nint(&f, k, 0); fg[nfg].mesh = m; nfg++; } }
        else if (!strcmp(nm, "Material")) { double c[3]; p70(&f, k, "DiffuseColor", c, 3, 0.7); u32 col = 0xff000000u; for (int j = 0; j < 3; j++) { int v = (int)(c[j] * 255 + .5); if (v < 0) v = 0; if (v > 255) v = 255; col |= (u32)v << (16 - 8 * j); }
            fa[nfa].id = nint(&f, k, 0); fa[nfa].col = col; fa[nfa].ft = -1; fa[nfa].tex = -1; nfa++; }
        else if (!strcmp(nm, "Texture") && nft < cap) { FT *t = &ft[nft++]; t->id = nint(&f, k, 0); t->vid = -1; t->tex = -1; fbx_path(&f, k, t->path, sizeof t->path); }
        else if (!strcmp(nm, "Video") && nfv < cap) { FV *v = &fvd[nfv++]; v->id = nint(&f, k, 0); fbx_path(&f, k, v->path, sizeof v->path);
            int c = nkid(&f, k, "Content"); if (c >= 0 && f.nd[c].np >= 1 && !f.ascii) { const FP *p = &f.pr[f.nd[c].p0]; if (p->t == 's') { v->off = p->off; v->len = p->len; } } }
        else if (!strcmp(nm, "Model") && nfm < MAXO) { FM *m = &fm[nfm++]; m->id = nint(&f, k, 0); nstr(&f, k, 1, name, sizeof name); snprintf(m->name, sizeof m->name, "%s", name[0] ? name : "Model"); nstr(&f, k, 2, sub, sizeof sub);
            m->skip = sub[0] && strcmp(sub, "Mesh") && strcmp(sub, "Null"); m->geo = -1; m->col = 0xffb4bac6u;
            p70(&f, k, "Lcl Translation", m->t, 3, 0); p70(&f, k, "Lcl Rotation", m->r, 3, 0); p70(&f, k, "Lcl Scaling", m->s, 3, 1); p70(&f, k, "PreRotation", m->pre, 3, 0); }
    }
    if (conns >= 0) for (int c = f.nd[conns].kid; c >= 0; c = f.nd[c].next) {
        char ty[8]; nstr(&f, c, 0, ty, sizeof ty); long long child = nint(&f, c, 1), parent = nint(&f, c, 2); int pm = -1, cm = -1;
        if (!strcmp(ty, "OP") || !strcmp(ty, "OO")) {   /* Texture -> Material (theo tên thuộc tính), Video -> Texture */
            int ti = -1, ai = -1; for (int i = 0; i < nft; i++) if (ft[i].id == child) { ti = i; break; }
            if (ti >= 0) { for (int i = 0; i < nfa; i++) if (fa[i].id == parent) { ai = i; break; }
                if (ai >= 0) { char pn[64] = ""; if (!strcmp(ty, "OP")) nstr(&f, c, 3, pn, sizeof pn); if (is_normal_link(pn, ft[ti].path)) { fa[ai].nft1 = ti + 1; continue; } int sc_ = !strcmp(ty, "OP") ? tex_prop_score(pn) : 1; if (sc_ > fa[ai].fprio) { fa[ai].fprio = sc_; fa[ai].ft = ti; } }
                continue; }
            if (!strcmp(ty, "OO")) { for (int i = 0; i < nft; i++) if (ft[i].id == parent) { ti = i; break; } if (ti >= 0) { for (int i = 0; i < nfv; i++) if (fvd[i].id == child) { ft[ti].vid = i; break; } continue; } }
        }
        if (strcmp(ty, "OO")) continue;
        for (int i = 0; i < nfm; i++) { if (fm[i].id == parent) pm = i; if (fm[i].id == child) cm = i; }
        if (cm >= 0 && parent != 0) { fm[cm].parent = parent; continue; }
        if (pm < 0) continue;
        for (int i = 0; i < nfg; i++) if (fg[i].id == child) fm[pm].geo = fg[i].mesh;
        for (int i = 0; i < nfa; i++) if (fa[i].id == child) { fm[pm].col = fa[i].col; if (fm[pm].nmats < MAXSLOT) fm[pm].mats[fm[pm].nmats++] = i; }
    }
    int texwant = 0, texok = 0;   /* nạp texture của các vật liệu được dùng, rồi gắn bảng ô vật liệu cho mesh */
    for (int i = 0; i < nfa; i++) { if (fa[i].ft < 0) continue; FT *t = &ft[fa[i].ft]; if (!t->tried) { t->tried = 1; texwant++; t->tex = fbx_load_tex(&f, t, fvd, nfv); if (t->tex >= 0) texok++; } fa[i].tex = t->tex; }
    for (int i = 0; i < nfa; i++) {
        if (fa[i].nft1) { FT *t = &ft[fa[i].nft1 - 1]; if (!t->tried) { t->tried = 1; t->tex = fbx_load_tex(&f, t, fvd, nfv); } fa[i].ntex1 = t->tex + 1; }
        else if (fa[i].ft >= 0 && fa[i].tex >= 0) fa[i].ntex1 = guess_normal(ft[fa[i].ft].path) + 1;
    }
    { unsigned char *asg = calloc(NMESHES, 1);
      for (int i = 0; asg && i < nfm; i++) { FM *m = &fm[i]; if (m->geo < 0 || asg[MESH0 + m->geo]) continue; int mh = MESH0 + m->geo; asg[mh] = 1; int ns = MNS[mh] > 0 ? MNS[mh] : 1; if (ns > MAXSLOT) ns = MAXSLOT; MNS[mh] = ns;
          for (int sl = 0; sl < ns; sl++) { int mi = m->nmats ? m->mats[sl < m->nmats ? sl : m->nmats - 1] : -1; MSL[mh][sl].tex = mi >= 0 ? fa[mi].tex : -1; MSL[mh][sl].nrm = mi >= 0 ? fa[mi].ntex1 : 0; MSL[mh][sl].col = (mi >= 0 && fa[mi].tex < 0) ? fa[mi].col : (mi >= 0 ? 0xffffffffu : 0xffb4bac6u); } }
      free(asg); }
    if (sc.n >= MAXO) { set_msg("SCENE FULL (MAX %d OBJECTS)", MAXO); goto done; }
    sc_push(); int first = sc.n, rootobj = sc.n; float usf = (float)(us / 100.0);
    obj_init(&sc.o[sc.n], label, -1, SH_EMPTY, 0, 0, 0, usf, usf, usf, 0xffffffffu); if (up > 1.5) sc.o[sc.n].r[0] = -90; sc.n++;
    for (int i = 0; i < nfm; i++) if (fm[i].skip) { fm[i].created = 1; fm[i].objidx = rootobj; }
    int progress = 1, full = 0;
    while (progress) {
        progress = 0;
        for (int i = 0; i < nfm; i++) {
            FM *m = &fm[i]; if (m->created) continue; int pobj = rootobj;
            if (m->parent) { int pm = -1; for (int j = 0; j < nfm; j++) if (fm[j].id == m->parent) pm = j; if (pm >= 0) { if (!fm[pm].created) continue; pobj = fm[pm].objidx; } }
            if (sc.n >= MAXO) { full = 1; m->created = 1; continue; }
            Obj *o = &sc.o[sc.n]; obj_init(o, m->name, pobj, m->geo >= 0 ? SH_MESH : SH_EMPTY, (float)m->t[0], (float)m->t[1], (float)m->t[2], (float)m->s[0], (float)m->s[1], (float)m->s[2], m->geo >= 0 ? 0xffffffffu : m->col);
            o->mesh = m->geo >= 0 ? m->geo : 0; fbx_euler(m->pre, m->r, o->r); m->objidx = sc.n++; m->created = 1; progress = 1;
        }
    }
    int made = sc.n - first, tris = 0, nm_ = 0; for (int i = first; i < sc.n; i++) if (sc.o[i].shape == SH_MESH) { tris += MNT[mesh_of(&sc.o[i])]; nm_++; if (nm_ == 1) sc.sel = i; }
    if (!nm_) sc.sel = rootobj;
    world_all(); { float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; int any = 0;
        for (int i = first; i < sc.n; i++) { if (sc.o[i].shape != SH_MESH) continue; int mh = mesh_of(&sc.o[i]); for (int v = 0; v < MNV[mh]; v++) { float q[3]; m4_pt(&wm[i], &MVp[mh][3 * v], q); for (int j = 0; j < 3; j++) { if (q[j] < mn[j]) mn[j] = q[j]; if (q[j] > mx[j]) mx[j] = q[j]; } any = 1; } }
        if (any) { float cx = (mn[0] + mx[0]) / 2, cy = (mn[1] + mx[1]) / 2, cz = (mn[2] + mx[2]) / 2, rad = sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) + (mx[2] - mn[2]) * (mx[2] - mn[2])) / 2;
            if (!mode2d) { t_tx = cx; t_ty = cy; t_tz = cz; t_dist = fmaxf(3.f, rad * 2.6f); } else { t_c2x = cx; t_c2y = cy; } cam_rate = 6.f; cam_commit(); } }
    { char tx[40] = ""; if (texwant) snprintf(tx, sizeof tx, ", TEX %d/%d", texok, texwant);
      set_msg("IMPORTED %d OBJECTS, %d MESHES, %d TRIS%s%s%s", made, nm_, tris, tx, full ? " (TRUNCATED)" : "", toobig ? " (SOME MESHES TOO BIG)" : ""); } rc = made;
done:
    free(f.nd); free(f.pr); free(txt); free(fm); free(fg); free(fa); free(ft); free(fvd); return rc;
}
static int slurp(const char *path, u8 **out, size_t *n, long maxb) {
    FILE *fp = fopen(path, "rb"); if (!fp) { set_msg("CANNOT OPEN %.40s", path); return -1; }
    fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET); if (sz <= 0 || sz > maxb) { fclose(fp); set_msg("FILE TOO BIG OR EMPTY"); return -1; }
    u8 *b = malloc((size_t)sz); if (!b) { fclose(fp); return -1; } size_t got = fread(b, 1, (size_t)sz, fp); fclose(fp); if (got != (size_t)sz) { free(b); set_msg("READ ERROR"); return -1; }
    *out = b; *n = (size_t)sz; return 0;
}
static void base_label(const char *path, char *lab, size_t cap) { const char *base = strrchr(path, '/'); base = base ? base + 1 : path; snprintf(lab, cap, "%s", base); char *dot = strrchr(lab, '.'); if (dot) *dot = 0; }
static int import_fbx(const char *path) {
    u8 *b; size_t n; if (slurp(path, &b, &n, 400L << 20) < 0) return -1;
    char lab[32]; base_label(path, lab, sizeof lab); tsrc_set_dir(path);   /* texture: tìm quanh tệp FBX (cùng thư mục, textures/, thư mục cha...) */
    int r = import_fbx_mem(b, n, lab); tsrc_none(); free(b); return r;
}
static int import_zip(const char *path) {   /* ZIP: tự tìm tệp .fbx bên trong (chọn tệp lớn nhất) và gắn texture lấy từ chính ZIP */
    u8 *b; size_t n; if (slurp(path, &b, &n, 1500L << 20) < 0) return -1;
    ZE *ze; int nz = zip_open(b, n, &ze); if (nz <= 0) { set_msg("ZIP: BAD FILE"); free(b); return -1; }
    int best = -1, nfbx = 0; for (int i = 0; i < nz; i++) if (ends_ci(ze[i].name, ".fbx") && !strstr(ze[i].name, "__MACOSX")) { nfbx++; if (best < 0 || ze[i].usize > ze[best].usize) best = i; }
    if (best < 0) { set_msg("ZIP: NO FBX FOUND (%d FILES)", nz); free(ze); free(b); return -1; }
    size_t fn; u8 *fbx = zip_get(b, n, &ze[best], &fn); if (!fbx) { set_msg("ZIP: CANNOT EXTRACT FBX"); free(ze); free(b); return -1; }
    char lab[32]; base_label(ze[best].name, lab, sizeof lab); tsrc_set_zip(b, n, ze, nz, ze[best].name);
    int r = import_fbx_mem(fbx, fn, lab); tsrc_none(); free(fbx); free(b);   /* tsrc_none giải phóng ze */
    if (r >= 0 && nfbx > 1) { char t_[96]; snprintf(t_, sizeof t_, "%.60s (ZIP: %d FBX, BIGGEST USED)", msg, nfbx); set_msg("%s", t_); }
    return r;
}
static int import_any(const char *path) { return ends_ci(path, ".zip") ? import_zip(path) : import_fbx(path); }
static int load_project(const char *path) { int r = doc_load(path, key4); if (!r) scene_from_ext(); return r; }
/* ---- camera + chiếu ---- */
typedef struct { float ex, ey, ez, rx, ry, rz, ux, uy, uz, fx, fy, fz, fpx, ppu; int cx, cy; } Cam;
static Cam cam; static int vp[4]; static int g_camview = -1;   /* x0,y0,x1,y1 của khung nhìn */
#define NEAR_Z 0.1f
static void cam_setup(int x0, int y0, int x1, int y1) {
    vp[0] = x0; vp[1] = y0; vp[2] = x1; vp[3] = y1; cam.cx = (x0 + x1) / 2; cam.cy = (y0 + y1) / 2;
    cam.fpx = (y1 - y0) / 2.f / 0.4663f; cam.ppu = 40.f * S * z2d;
    float cp = cosf(cpit), sp = sinf(cpit), cyw = cosf(cyaw), syw = sinf(cyaw);
    cam.ex = ctx_ + cdist * cp * syw; cam.ey = cty_ + cdist * sp; cam.ez = ctz_ + cdist * cp * cyw;
    float fx = ctx_ - cam.ex, fy = cty_ - cam.ey, fz = ctz_ - cam.ez, fl = sqrtf(fx * fx + fy * fy + fz * fz); fx /= fl; fy /= fl; fz /= fl;
    float rx = -fz, ry = 0, rz = fx, rl = sqrtf(rx * rx + rz * rz); if (rl < 1e-6f) { rx = 1; rz = 0; rl = 1; } rx /= rl; rz /= rl;   /* right = f x up */
    cam.fx = fx; cam.fy = fy; cam.fz = fz; cam.rx = rx; cam.ry = ry; cam.rz = rz;
    cam.ux = ry * fz - rz * fy; cam.uy = rz * fx - rx * fz; cam.uz = rx * fy - ry * fx;   /* up = r x f */
    if (g_camview >= 0 && g_camview < sc.n && sc.o[g_camview].shape == SH_CAMERA && !mode2d) {   /* nhìn qua đối tượng Camera: +Z cục bộ = hướng nhìn, +Y = lên */
        const float *m = wm[g_camview].m; float f[3] = {m[2], m[6], m[10]}, u[3] = {m[1], m[5], m[9]}, l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]) + 1e-9f; for (int k = 0; k < 3; k++) f[k] /= l;
        float r[3] = {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]}; l = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]) + 1e-9f; for (int k = 0; k < 3; k++) r[k] /= l;
        float uu[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
        cam.ex = m[3]; cam.ey = m[7]; cam.ez = m[11]; cam.fx = f[0]; cam.fy = f[1]; cam.fz = f[2]; cam.rx = r[0]; cam.ry = r[1]; cam.rz = r[2]; cam.ux = uu[0]; cam.uy = uu[1]; cam.uz = uu[2];
    }
}
static void to_view(const float *p, float *v) {
    float dx = p[0] - cam.ex, dy = p[1] - cam.ey, dz = p[2] - cam.ez;
    v[0] = dx * cam.rx + dy * cam.ry + dz * cam.rz; v[1] = dx * cam.ux + dy * cam.uy + dz * cam.uz; v[2] = dx * cam.fx + dy * cam.fy + dz * cam.fz;
}
static void proj_view(const float *v, float *sx, float *sy) { *sx = cam.cx + v[0] / v[2] * cam.fpx; *sy = cam.cy - v[1] / v[2] * cam.fpx; }
static int project(const float *p, float *sx, float *sy, float *inv) {   /* trả 0 nếu ở sau camera */
    if (mode2d) { *sx = cam.cx + (p[0] - c2x) * cam.ppu; *sy = cam.cy - (p[1] - c2y) * cam.ppu; *inv = 1.f / (100.f - p[2]); return 1; }
    float v[3]; to_view(p, v); if (v[2] < NEAR_Z) return 0; proj_view(v, sx, sy); *inv = 1 / v[2]; return 1;
}
static void vpix(int x, int y, u32 c) { if (x >= vp[0] && x < vp[2] && y >= vp[1] && y < vp[3]) fb[(size_t)y * W + x] = c; }
static void dline(float fx0, float fy0, float fx1, float fy1, u32 c, int t) {
    if (fabsf(fx0) > 1e5f || fabsf(fy0) > 1e5f || fabsf(fx1) > 1e5f || fabsf(fy1) > 1e5f) return;
    int x0 = (int)fx0, y0 = (int)fy0, x1 = (int)fx1, y1 = (int)fy1, dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        for (int j = 0; j < t; j++) for (int i = 0; i < t; i++) vpix(x0 + i, y0 + j, c);
        if (x0 == x1 && y0 == y1) break; int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void line3(const float *a, const float *b, u32 c, int t) {   /* đoạn thẳng trong không gian, cắt mặt phẳng gần */
    float sx0, sy0, sx1, sy1, i0, i1;
    if (mode2d) { project(a, &sx0, &sy0, &i0); project(b, &sx1, &sy1, &i1); dline(sx0, sy0, sx1, sy1, c, t); return; }
    float va[3], vb[3]; to_view(a, va); to_view(b, vb);
    if (va[2] < NEAR_Z && vb[2] < NEAR_Z) return;
    if (va[2] < NEAR_Z) { float k = (NEAR_Z - va[2]) / (vb[2] - va[2]); for (int i = 0; i < 3; i++) va[i] += (vb[i] - va[i]) * k; va[2] = NEAR_Z; }
    if (vb[2] < NEAR_Z) { float k = (NEAR_Z - vb[2]) / (va[2] - vb[2]); for (int i = 0; i < 3; i++) vb[i] += (va[i] - vb[i]) * k; vb[2] = NEAR_Z; }
    proj_view(va, &sx0, &sy0); proj_view(vb, &sx1, &sy1); dline(sx0, sy0, sx1, sy1, c, t);
}
static u32 shade_col(u32 c, float k) { int r = (int)((c >> 16 & 255) * k), g = (int)((c >> 8 & 255) * k), b = (int)((c & 255) * k); if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; return 0xff000000u | r << 16 | g << 8 | b; }
static void tri_fill(float x0, float y0, float i0, float x1, float y1, float i1, float x2, float y2, float i2, u32 col, int id) {
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (fabsf(area) < 1e-6f) return;
    int ax = (int)floorf(fminf(x0, fminf(x1, x2))), bx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))), ay = (int)floorf(fminf(y0, fminf(y1, y2))), by_ = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (ax < vp[0]) ax = vp[0]; if (ay < vp[1]) ay = vp[1]; if (bx > vp[2] - 1) bx = vp[2] - 1; if (by_ > vp[3] - 1) by_ = vp[3] - 1;
    float ia = 1 / area;
    for (int y = ay; y <= by_; y++) for (int x = ax; x <= bx; x++) {
        float px = x + .5f, py = y + .5f, w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * ia, w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
        float iv = w0 * i0 + w1 * i1 + w2 * i2; size_t k = (size_t)y * W + x; if (iv > zb[k]) { zb[k] = iv; fb[k] = col; ib[k] = id; }
    }
}
static void tri_fill_g(float x0, float y0, float i0, float x1, float y1, float i1, float x2, float y2, float i2, float k0, float k1, float k2, u32 col, float alpha, int id) {   /* 2D: gradient dọc (hệ số sáng theo đỉnh) + độ trong suốt */
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (fabsf(area) < 1e-6f) return;
    int ax = (int)floorf(fminf(x0, fminf(x1, x2))), bx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))), ay = (int)floorf(fminf(y0, fminf(y1, y2))), by_ = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (ax < vp[0]) ax = vp[0]; if (ay < vp[1]) ay = vp[1]; if (bx > vp[2] - 1) bx = vp[2] - 1; if (by_ > vp[3] - 1) by_ = vp[3] - 1;
    float ia = 1 / area; int ca = (int)(alpha * 256 + .5f); if (ca > 256) ca = 256;
    for (int y = ay; y <= by_; y++) for (int x = ax; x <= bx; x++) {
        float px = x + .5f, py = y + .5f, w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * ia, w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
        float iv = w0 * i0 + w1 * i1 + w2 * i2; size_t k = (size_t)y * W + x; if (iv <= zb[k]) continue;
        u32 c = shade_col(col, w0 * k0 + w1 * k1 + w2 * k2);
        if (ca < 256) { u32 d = fb[k]; int r = ((c >> 16 & 255) * ca + (d >> 16 & 255) * (256 - ca)) >> 8, g = ((c >> 8 & 255) * ca + (d >> 8 & 255) * (256 - ca)) >> 8, b = ((c & 255) * ca + (d & 255) * (256 - ca)) >> 8; c = 0xff000000u | r << 16 | g << 8 | b; }
        zb[k] = iv; fb[k] = c; ib[k] = id;
    }
}
static int stat_tris, ov_on = 1;
#define VS 11
static int clip_near9(float in[][VS], int n, float out[][VS]) {   /* cắt theo mặt phẳng gần; mỗi đỉnh: view[3], world[3], pháp tuyến[3], uv[2] */
    int m = 0;
    for (int i = 0; i < n; i++) {
        const float *a = in[i], *b = in[(i + 1) % n]; int ia = a[2] >= NEAR_Z, ib_ = b[2] >= NEAR_Z;
        if (ia) { memcpy(out[m], a, VS * sizeof(float)); m++; }
        if (ia != ib_) { float k = (NEAR_Z - a[2]) / (b[2] - a[2]); for (int j = 0; j < VS; j++) out[m][j] = a[j] + (b[j] - a[j]) * k; out[m][2] = NEAR_Z; m++; }
    }
    return m;
}
static void draw_grid(void) {
    float a[3], b[3];
    if (!mode2d) {
        for (int i = -10; i <= 10; i++) {
            a[0] = (float)i; a[1] = 0; a[2] = -10; b[0] = (float)i; b[1] = 0; b[2] = 10; line3(a, b, i ? 0xff333a47 : 0xff3b5a9a, 1);
            a[0] = -10; a[2] = (float)i; b[0] = 10; b[2] = (float)i; line3(a, b, i ? 0xff333a47 : 0xff9a3b3b, 1);
        }
        a[0] = 0; a[1] = 0; a[2] = 0; b[0] = 0; b[1] = 4; b[2] = 0; line3(a, b, 0xff3b9a5a, 1);
    } else {
        float hw = (vp[2] - vp[0]) / 2 / cam.ppu + 1, hh = (vp[3] - vp[1]) / 2 / cam.ppu + 1; int st = cam.ppu < 14 ? 5 : 1;
        for (int i = (int)floorf(c2x - hw); i <= (int)ceilf(c2x + hw); i++) if (i % st == 0) { a[0] = b[0] = (float)i; a[1] = c2y - hh; b[1] = c2y + hh; a[2] = b[2] = 0; line3(a, b, i ? 0xff2f3541 : 0xff3b9a5a, 1); }
        for (int i = (int)floorf(c2y - hh); i <= (int)ceilf(c2y + hh); i++) if (i % st == 0) { a[1] = b[1] = (float)i; a[0] = c2x - hw; b[0] = c2x + hw; a[2] = b[2] = 0; line3(a, b, i ? 0xff2f3541 : 0xff9a3b3b, 1); }
    }
}
/* gizmo: ba trục của đối tượng đang chọn */
typedef struct { int valid; float ox, oy, ex[3], ey[3], ppu[3], len, o3[3], ivc; } Giz; static Giz gz; static int giz_act = -1, giz_hover = -1; static float giz_th, giz_raw[3];
static float snapv(float v, float st) { return g_ctrl ? roundf(v / st) * st : v; }   /* giữ Ctrl: hít vào bước */
static int gizmo_mode;   /* 0 move, 1 rotate, 2 scale */
static void gizmo_calc(void) {
    gz.valid = 0; if (sc.sel < 0 || sc.sel >= sc.n) return;
    float o[3] = {wm[sc.sel].m[3], wm[sc.sel].m[7], wm[sc.sel].m[11]}, sx, sy, iv; if (!project(o, &sx, &sy, &iv)) return;
    float L = mode2d ? 50.f * S / cam.ppu : 50.f * S / (iv * cam.fpx); gz.ox = sx; gz.oy = sy; gz.len = L; memcpy(gz.o3, o, sizeof o); gz.ivc = iv;
    for (int a = 0; a < 3; a++) {
        float e[3] = {o[0], o[1], o[2]}, ex, ey, ei; e[a] += L; gz.ppu[a] = 0;
        if (project(e, &ex, &ey, &ei)) { gz.ex[a] = ex; gz.ey[a] = ey; gz.ppu[a] = hypotf(ex - sx, ey - sy) / L; } else { gz.ex[a] = sx; gz.ey[a] = sy; }
    }
    gz.valid = 1;
}
static const u32 GAX[3] = {0xffe5483f, 0xff4cd45c, 0xff4a8cf0};
/* Mã trục: 0..2 = trục X/Y/Z (hoặc vòng xoay), 3 = tâm (di chuyển theo mặt phẳng màn hình / co giãn đều), 4..6 = mặt phẳng vuông góc trục 0..2 (chỉ khi Move) */
static void ring_pt(int a, float th, float *sx, float *sy, float *iv) {
    int u = (a + 1) % 3, v = (a + 2) % 3; float R = gz.len * .85f, p[3] = {gz.o3[0], gz.o3[1], gz.o3[2]}; p[u] += R * cosf(th); p[v] += R * sinf(th);
    if (!project(p, sx, sy, iv)) { *sx = gz.ox; *sy = gz.oy; *iv = 0; }
}
static float ring_nearest(int a, float x, float y, float *dist) {   /* góc trên vòng gần con trỏ nhất */
    float bt = 0, bd = 1e9f;
    for (int k = 0; k < 96; k++) { float th = 6.2831853f * k / 96, px, py, iv; ring_pt(a, th, &px, &py, &iv); float d = hypotf(x - px, y - py) + (iv < gz.ivc ? 2.f * S : 0); if (d < bd) { bd = d; bt = th; } }
    if (dist) *dist = bd; return bt;
}
static int gizmo_hit(float x, float y) {   /* trả mã trục gần nhất, -1 nếu không trúng */
    if (!gz.valid) return -1;
    if (gizmo_mode == 1 && !mode2d) {
        int best = -1; float bd = 7.f * S;
        for (int a = 0; a < 3; a++) { float d; ring_nearest(a, x, y, &d); if (d < bd) { bd = d; best = a; } }
        return best;
    }
    if (hypotf(x - gz.ox, y - gz.oy) < 6.f * S) return 3;
    if (gizmo_mode == 0 && !mode2d) for (int k = 0; k < 3; k++) {
        int u = (k + 1) % 3, v = (k + 2) % 3; float ux = gz.ex[u] - gz.ox, uy = gz.ey[u] - gz.oy, vx = gz.ex[v] - gz.ox, vy = gz.ey[v] - gz.oy, det = ux * vy - uy * vx, nu = hypotf(ux, uy), nv = hypotf(vx, vy);
        if (nu < 8 || nv < 8 || fabsf(det) < .25f * nu * nv) continue;
        float px = x - gz.ox, py = y - gz.oy, s_ = (px * vy - py * vx) / det, t_ = (ux * py - uy * px) / det;
        if (s_ > .2f && s_ < .5f && t_ > .2f && t_ < .5f) return 4 + k;
    }
    int best = -1; float bd = 8.f * S;
    for (int a = 0; a < (mode2d ? 2 : 3); a++) {
        float dx = gz.ex[a] - gz.ox, dy = gz.ey[a] - gz.oy, l2 = dx * dx + dy * dy; if (l2 < 4) continue;
        float t = ((x - gz.ox) * dx + (y - gz.oy) * dy) / l2; if (t < 0) t = 0; if (t > 1.08f) continue;
        float d = hypotf(x - (gz.ox + dx * t), y - (gz.oy + dy * t)); if (d < bd) { bd = d; best = a; }
    }
    return best;
}
static void gtri(float x0, float y0, float x1, float y1, float x2, float y2, u32 c, float al) {
    int bx0 = (int)floorf(fminf(x0, fminf(x1, x2))), bx1 = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))), by0 = (int)floorf(fminf(y0, fminf(y1, y2))), by1 = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (bx0 < vp[0]) bx0 = vp[0]; if (by0 < vp[1]) by0 = vp[1]; if (bx1 >= vp[2]) bx1 = vp[2] - 1; if (by1 >= vp[3]) by1 = vp[3] - 1;
    float den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2); if (fabsf(den) < 1e-3f) return;
    for (int y = by0; y <= by1; y++) for (int x = bx0; x <= bx1; x++) {
        float px = x + .5f, py = y + .5f, l0 = ((y1 - y2) * (px - x2) + (x2 - x1) * (py - y2)) / den, l1 = ((y2 - y0) * (px - x2) + (x0 - x2) * (py - y2)) / den, l2 = 1 - l0 - l1;
        if (l0 >= -.02f && l1 >= -.02f && l2 >= -.02f) fbpx(x, y, c, al);
    }
}
static void gquad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy, u32 c, float al) { gtri(ax, ay, bx, by, cx, cy, c, al); gtri(ax, ay, cx, cy, dx, dy, c, al); }
static u32 g_hi(u32 c, int on) { return on ? mixc(c, 0xffffffff, .5f) : c; }
static void mp_world(int par, const float *l, float *w) {   /* toạ độ cục bộ -> thế giới qua ma trận cha */
    if (par < 0 || par >= sc.n) { memcpy(w, l, 12); return; } const float *m = wm[par].m;
    for (int r = 0; r < 3; r++) w[r] = m[r * 4] * l[0] + m[r * 4 + 1] * l[1] + m[r * 4 + 2] * l[2] + m[r * 4 + 3];
}
static void motion_path_draw(void) {   /* đường đi của đối tượng đang chọn qua các keyframe (nét đứt, chấm tại mỗi key) */
    if (sc.sel < 0 || sc.sel >= sc.n || dur <= 0) return; int par = sc.o[sc.sel].parent; int nk = 0; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == sc.sel) nk++; if (nk < 2) return;
    float v[9], px = 0, py = 0, iv, qx, qy; int have = 0, th = 1;
    for (int i = 0; i <= 120; i++) {
        float p3[3]; anim_eval(sc.sel, dur * i / 120.f, v); mp_world(par, v, p3);
        if (!project(p3, &qx, &qy, &iv)) { have = 0; continue; }
        if (have && (i & 1)) dline(px, py, qx, qy, 0xffffc857, th); px = qx; py = qy; have = 1;
    }
    for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == sc.sel) { float p3[3]; mp_world(par, sc.k[k].v, p3); if (project(p3, &qx, &qy, &iv)) { int r = (int)(2.5f * S); for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) vpix((int)qx + i, (int)qy + j, 0xffffe4a8); } }
}
static void gizmo_draw(void) {
    if (!gz.valid) return; int th = S > 1 ? 2 : 1, h = 2 * S;
    if (mode2d) {   /* 2D: giữ kiểu đơn giản */
        for (int a = 0; a < 2; a++) { u32 c = g_hi(GAX[a], giz_hover == a || giz_act == a); dline(gz.ox, gz.oy, gz.ex[a], gz.ey[a], c, th);
            if (gizmo_mode == 0) for (int j = -h; j <= h; j++) for (int i = -h; i <= h; i++) vpix((int)gz.ex[a] + i, (int)gz.ey[a] + j, c);
            else if (gizmo_mode == 1) { for (int k = 0; k < 24; k++) { float an = 6.2831853f * k / 24; vpix((int)(gz.ex[a] + h * cosf(an) * 1.4f), (int)(gz.ey[a] + h * sinf(an) * 1.4f), c); } }
            else for (int j = -h; j <= h; j++) for (int i = -h; i <= h; i++) if (abs(i) == h || abs(j) == h) vpix((int)gz.ex[a] + i, (int)gz.ey[a] + j, c); }
        return;
    }
    if (gizmo_mode == 1) {   /* ba vòng xoay: nửa gần sáng, nửa xa mờ */
        for (int a = 0; a < 3; a++) {
            int on = giz_hover == a || giz_act == a; float px = 0, py = 0, iv0 = 0; ring_pt(a, 0, &px, &py, &iv0);
            for (int k = 1; k <= 72; k++) { float qx, qy, iv; ring_pt(a, 6.2831853f * k / 72, &qx, &qy, &iv); int front = iv >= gz.ivc;
                u32 c = front ? g_hi(GAX[a], on) : mixc(GAX[a], 0xff0d1016, .6f); dline(px, py, qx, qy, c, on ? th + S : th); px = qx; py = qy; }
        }
        for (int j = -S; j <= S; j++) for (int i = -S; i <= S; i++) vpix((int)gz.ox + i, (int)gz.oy + j, 0xffdfe6f0);
        return;
    }
    if (gizmo_mode == 0) for (int k = 0; k < 3; k++) {   /* mặt phẳng di chuyển */
        int u = (k + 1) % 3, v = (k + 2) % 3, on = giz_hover == 4 + k || giz_act == 4 + k; float ux = gz.ex[u] - gz.ox, uy = gz.ey[u] - gz.oy, vx = gz.ex[v] - gz.ox, vy = gz.ey[v] - gz.oy;
        if (fabsf(ux * vy - uy * vx) < .25f * hypotf(ux, uy) * hypotf(vx, vy)) continue;
        float a0 = .22f, a1 = .5f, X0 = gz.ox + ux * a0 + vx * a0, Y0 = gz.oy + uy * a0 + vy * a0, X1 = gz.ox + ux * a1 + vx * a0, Y1 = gz.oy + uy * a1 + vy * a0, X2 = gz.ox + ux * a1 + vx * a1, Y2 = gz.oy + uy * a1 + vy * a1, X3 = gz.ox + ux * a0 + vx * a1, Y3 = gz.oy + uy * a0 + vy * a1;
        gquad(X0, Y0, X1, Y1, X2, Y2, X3, Y3, GAX[k], on ? .55f : .28f);
        u32 c = g_hi(GAX[k], on); dline(X0, Y0, X1, Y1, c, 1); dline(X1, Y1, X2, Y2, c, 1); dline(X2, Y2, X3, Y3, c, 1); dline(X3, Y3, X0, Y0, c, 1);
    }
    for (int a = 0; a < 3; a++) {
        int on = giz_hover == a || giz_act == a; u32 c = g_hi(GAX[a], on); float dx = gz.ex[a] - gz.ox, dy = gz.ey[a] - gz.oy, l = hypotf(dx, dy); if (l < 3) continue; dx /= l; dy /= l;
        float hx = gz.ex[a], hy = gz.ey[a];
        if (gizmo_mode == 0) {   /* mũi tên */
            float hl = 11.f * S, hw = 4.5f * S; if (hl > l * .5f) { hl = l * .5f; hw = hl * .4f; }
            dline(gz.ox, gz.oy, hx - dx * hl, hy - dy * hl, c, on ? th + S : th);
            gtri(hx, hy, hx - dx * hl - dy * hw, hy - dy * hl + dx * hw, hx - dx * hl + dy * hw, hy - dy * hl - dx * hw, c, 1.f);
        } else {   /* co giãn: đầu hình khối */
            float bs = (on ? 4.2f : 3.5f) * S; dline(gz.ox, gz.oy, hx, hy, c, on ? th + S : th);
            for (int j = -(int)bs; j <= (int)bs; j++) for (int i = -(int)bs; i <= (int)bs; i++) vpix((int)hx + i, (int)hy + j, c);
        }
    }
    { int on = giz_hover == 3 || giz_act == 3; int r = (int)((on ? 4.5f : 3.5f) * S); for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) vpix((int)gz.ox + i, (int)gz.oy + j, on ? 0xffffffff : 0xffcfd6e2); }
}
static float Ld[3], fog_s = 16, fog_w = 34, sk_fogc[3] = {71, 84, 107};   /* sk_fogc: màu sương = màu chân trời của trời */
static void light_dir(float *L) { float cp = cosf(lt.pit); L[0] = cp * sinf(lt.yaw); L[1] = sinf(lt.pit); L[2] = cp * cosf(lt.yaw); }
static float lin2(int c) { float v = c / 255.f; return v * v; }
#define SMS 1024
static float *smap; static float sm_c[3], sm_rt[3], sm_up[3], sm_k; static int sm_on, sm_st;
/* ---- chạy song song theo dải hàng (mỗi hàng điểm ảnh chỉ thuộc một luồng, kết quả không phụ thuộc số luồng) ---- */
typedef struct { int nb, y0, bh, capb; int *st, *li; size_t capl; } Bins;
static int gk_nthreads(void) { static int n; if (!n) { long c = sysconf(_SC_NPROCESSORS_ONLN); n = c < 1 ? 1 : c > 16 ? 16 : (int)c; const char *e = getenv("GK_THREADS"); if (e && atoi(e) > 0) n = atoi(e) > 64 ? 64 : atoi(e); } return n; }
static void bins_build(Bins *B, int y0, int y1, int n, const int *mn, const int *mx) {   /* mn/mx: hàng đầu/cuối (đã kẹp trong [y0,y1)) của từng tam giác; mx < mn = bỏ */
    B->bh = 16; B->y0 = y0; B->nb = y1 > y0 ? (y1 - y0 + B->bh - 1) / B->bh : 0;
    if (B->nb + 2 > B->capb) { B->capb = B->nb + 2; B->st = realloc(B->st, sizeof(int) * (size_t)B->capb); }
    memset(B->st, 0, sizeof(int) * (size_t)(B->nb + 2)); size_t tot = 0;
    for (int i = 0; i < n; i++) { if (mx[i] < mn[i]) continue; int b0 = (mn[i] - y0) / B->bh, b1 = (mx[i] - y0) / B->bh; if (b0 < 0) b0 = 0; if (b1 >= B->nb) b1 = B->nb - 1; for (int b = b0; b <= b1; b++) { B->st[b + 1]++; tot++; } }
    for (int b = 0; b < B->nb; b++) B->st[b + 1] += B->st[b];
    if (tot > B->capl) { B->capl = tot + tot / 4 + 1024; B->li = realloc(B->li, sizeof(int) * B->capl); }
    int *pos = malloc(sizeof(int) * (size_t)(B->nb + 1)); if (!pos) { memset(B->st, 0, sizeof(int) * (size_t)(B->nb + 2)); return; } memcpy(pos, B->st, sizeof(int) * (size_t)(B->nb + 1));
    for (int i = 0; i < n; i++) { if (mx[i] < mn[i]) continue; int b0 = (mn[i] - y0) / B->bh, b1 = (mx[i] - y0) / B->bh; if (b0 < 0) b0 = 0; if (b1 >= B->nb) b1 = B->nb - 1; for (int b = b0; b <= b1; b++) B->li[pos[b]++] = i; }
    free(pos);
}
typedef void (*BandFn)(int tri, int ya, int yb);
static struct { const Bins *B; BandFn fn; int next; } PJ;
static void *par_worker(void *arg) {
    (void)arg;
    for (;;) { int b = __atomic_fetch_add(&PJ.next, 1, __ATOMIC_RELAXED); if (b >= PJ.B->nb) break; int ya = PJ.B->y0 + b * PJ.B->bh, yb = ya + PJ.B->bh;
        for (int q = PJ.B->st[b]; q < PJ.B->st[b + 1]; q++) PJ.fn(PJ.B->li[q], ya, yb); }
    return NULL;
}
static void par_run(const Bins *B, BandFn fn) {
    PJ.B = B; PJ.fn = fn; PJ.next = 0; int nt = gk_nthreads(); if (nt > B->nb) nt = B->nb;
    if (nt <= 1 || B->nb < 2 || B->st[B->nb] < 3000) { par_worker(NULL); return; }
    pthread_t th[64]; int made = 0; for (int i = 1; i < nt && made < 63; i++) if (pthread_create(&th[made], NULL, par_worker, NULL) == 0) made++;
    par_worker(NULL); for (int i = 0; i < made; i++) pthread_join(th[i], NULL);
}
/* ---- 0.17.1: chạy song song theo dải hàng cho các vòng lặp từng điểm ảnh (bầu trời, ghép GPU) ---- */
typedef void (*RowFn)(int ya, int yb, void *c);
typedef struct { RowFn fn; int ya, yb; void *c; } RowJob;
static void *rowjob_main(void *p) { RowJob *j = p; if (j->ya < j->yb) j->fn(j->ya, j->yb, j->c); return NULL; }
static void par_rows(int y0, int y1, RowFn fn, void *c) {
    int n = y1 - y0, nt = gk_nthreads(); if (nt > 8) nt = 8; if (n < 64 || nt <= 1) { if (n > 0) fn(y0, y1, c); return; }
    RowJob j[8]; pthread_t th[8]; int made[8] = {0}, per = (n + nt - 1) / nt;
    for (int i = 0; i < nt; i++) { j[i].fn = fn; j[i].c = c; j[i].ya = y0 + i * per; j[i].yb = j[i].ya + per < y1 ? j[i].ya + per : y1; if (j[i].ya > y1) j[i].ya = j[i].yb = y1; }
    for (int i = 1; i < nt; i++) if (j[i].ya < j[i].yb) { if (pthread_create(&th[i], NULL, rowjob_main, &j[i]) == 0) made[i] = 1; else rowjob_main(&j[i]); }
    rowjob_main(&j[0]); for (int i = 1; i < nt; i++) if (made[i]) pthread_join(th[i], NULL);
}
typedef struct { float u[3], v[3], d[3]; } STri;
static STri *stri; static int *smn, *smx, capst; static float *swv; static size_t capswv; static Bins Bsm; static unsigned long long sm_sig; static int sm_valid;
static unsigned long long fnv_mix(unsigned long long h, const void *p, size_t n) { const u8 *q = p; for (size_t i = 0; i < n; i++) { h ^= q[i]; h *= 1099511628211ull; } return h; }
static void shadow_tri(int ti, int ya, int yb) {   /* vẽ độ sâu một tam giác vào bản đồ bóng, chỉ các hàng [ya,yb) */
    const STri *T = &stri[ti]; const float *pu = T->u, *pv = T->v, *pd = T->d;
    float area = (pu[1] - pu[0]) * (pv[2] - pv[0]) - (pu[2] - pu[0]) * (pv[1] - pv[0]); if (fabsf(area) < 1e-6f) return; float ia = 1 / area;
    int ax = (int)floorf(fminf(pu[0], fminf(pu[1], pu[2]))), bx = (int)ceilf(fmaxf(pu[0], fmaxf(pu[1], pu[2]))), ay = (int)floorf(fminf(pv[0], fminf(pv[1], pv[2]))), by_ = (int)ceilf(fmaxf(pv[0], fmaxf(pv[1], pv[2])));
    if (ax < 0) ax = 0; if (ay < ya) ay = ya; if (bx > SMS - 1) bx = SMS - 1; if (by_ > yb - 1) by_ = yb - 1; if (by_ > SMS - 1) by_ = SMS - 1;
    for (int y = ay; y <= by_; y++) for (int x = ax; x <= bx; x++) {
        float px = x + .5f, py = y + .5f, w0 = ((pu[1] - px) * (pv[2] - py) - (pu[2] - px) * (pv[1] - py)) * ia, w1 = ((pu[2] - px) * (pv[0] - py) - (pu[0] - px) * (pv[2] - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < -1e-3f || w1 < -1e-3f || w2 < -1e-3f) continue; float d = w0 * pd[0] + w1 * pd[1] + w2 * pd[2]; size_t k = (size_t)y * SMS + x; if (d > smap[k]) smap[k] = d;
    }
}
static void shadow_build(void) {   /* bản đồ độ sâu nhìn từ mặt trời (chiếu trực giao) quanh các vật đổ bóng; được giữ lại khi cảnh/ánh sáng không đổi (xoay camera không dựng lại) */
    sm_on = 0; if (!lt.shadows || mode2d) return;
    unsigned long long h = 1469598103934665603ull; h = fnv_mix(h, &lt.yaw, sizeof lt.yaw); h = fnv_mix(h, &lt.pit, sizeof lt.pit); h = fnv_mix(h, &mesh_gen, sizeof mesh_gen); h = fnv_mix(h, &sc.n, sizeof sc.n);
    static int swo[MAXO]; size_t totv = 0; int cnt = 0;
    for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; swo[i] = -1; if (!vis[i] || o->shape == SH_EMPTY || o->shape == SH_PLANE) continue; int mh = mesh_of(o); h = fnv_mix(h, wm[i].m, sizeof wm[i].m); h = fnv_mix(h, &mh, sizeof mh); h = fnv_mix(h, &MNT[mh], sizeof(int)); swo[i] = (int)totv; totv += MNV[mh]; cnt++; }
    if (!cnt) { sm_valid = 0; return; }
    if (sm_valid && smap && h == sm_sig) { sm_on = 1; return; }
    if (totv * 3 > capswv) { capswv = totv * 3 + 1024; swv = realloc(swv, capswv * sizeof *swv); } if (!swv) return;
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < sc.n; i++) { if (swo[i] < 0) continue; int mh = mesh_of(&sc.o[i]); for (int v = 0; v < MNV[mh]; v++) { float *q = swv + 3 * ((size_t)swo[i] + v); m4_pt(&wm[i], &MVp[mh][3 * v], q); for (int j = 0; j < 3; j++) { if (q[j] < mn[j]) mn[j] = q[j]; if (q[j] > mx[j]) mx[j] = q[j]; } } }
    for (int j = 0; j < 3; j++) sm_c[j] = (mn[j] + mx[j]) / 2;
    float ex = mx[0] - mn[0], ey = mx[1] - mn[1], ez = mx[2] - mn[2], R = sqrtf(ex * ex + ey * ey + ez * ez) / 2 + .05f;
    float rx = Ld[2], rz = -Ld[0], rl = sqrtf(rx * rx + rz * rz); if (rl < 1e-4f) { rx = 1; rz = 0; rl = 1; } rx /= rl; rz /= rl;
    sm_rt[0] = rx; sm_rt[1] = 0; sm_rt[2] = rz; sm_up[0] = Ld[1] * rz; sm_up[1] = Ld[2] * rx - Ld[0] * rz; sm_up[2] = -Ld[1] * rx;
    sm_k = SMS / (2 * R); sm_st = (int)(0.03f * sm_k + .5f); if (sm_st < 1) sm_st = 1; if (sm_st > 6) sm_st = 6;
    if (!smap) smap = malloc((size_t)SMS * SMS * sizeof *smap); if (!smap) return;
    for (size_t k = 0; k < (size_t)SMS * SMS; k++) smap[k] = -1e9f;
    for (size_t v = 0; v < totv; v++) { float *q = swv + 3 * v; float dx = q[0] - sm_c[0], dy = q[1] - sm_c[1], dz = q[2] - sm_c[2];   /* đổi tại chỗ: (u, v, độ sâu) */
        q[0] = (dx * sm_rt[0] + dy * sm_rt[1] + dz * sm_rt[2]) * sm_k + SMS * .5f; q[1] = (dx * sm_up[0] + dy * sm_up[1] + dz * sm_up[2]) * sm_k + SMS * .5f; q[2] = dx * Ld[0] + dy * Ld[1] + dz * Ld[2]; }
    size_t ntot = 0; for (int i = 0; i < sc.n; i++) if (swo[i] >= 0) ntot += MNT[mesh_of(&sc.o[i])];
    if (ntot > (size_t)capst) { capst = (int)ntot + 1024; stri = realloc(stri, sizeof *stri * (size_t)capst); smn = realloc(smn, sizeof(int) * (size_t)capst); smx = realloc(smx, sizeof(int) * (size_t)capst); } if (!stri || !smn || !smx) return;
    int nst = 0;
    for (int i = 0; i < sc.n; i++) { if (swo[i] < 0) continue; int mh = mesh_of(&sc.o[i]); const float *P = swv + 3 * (size_t)swo[i];
        for (int t = 0; t < MNT[mh]; t++) { STri *T = &stri[nst]; float vmin = 1e30f, vmax = -1e30f;
            for (int k = 0; k < 3; k++) { const float *q = P + 3 * (size_t)MTp[mh][3 * t + k]; T->u[k] = q[0]; T->v[k] = q[1]; T->d[k] = q[2]; if (q[1] < vmin) vmin = q[1]; if (q[1] > vmax) vmax = q[1]; }
            int a = (int)floorf(vmin), b = (int)ceilf(vmax); if (a < 0) a = 0; if (b > SMS - 1) b = SMS - 1; smn[nst] = a; smx[nst] = b; nst++; } }
    bins_build(&Bsm, 0, SMS, nst, smn, smx); par_run(&Bsm, shadow_tri);
    sm_sig = h; sm_valid = 1; sm_on = 1;
}
static float shadow_at(const float *P, float nl) {   /* 0 = trong bóng, 1 = được chiếu; lọc PCF 5x5 cho mép mềm */
    if (!sm_on) return 1;
    float dx = P[0] - sm_c[0], dy = P[1] - sm_c[1], dz = P[2] - sm_c[2];
    float u = (dx * sm_rt[0] + dy * sm_rt[1] + dz * sm_rt[2]) * sm_k + SMS * .5f, v = (dx * sm_up[0] + dy * sm_up[1] + dz * sm_up[2]) * sm_k + SMS * .5f, dl = dx * Ld[0] + dy * Ld[1] + dz * Ld[2];
    int iu = (int)u, iv = (int)v, st = sm_st, m = 2 * st + 1; if (iu < m || iv < m || iu >= SMS - m || iv >= SMS - m) return 1;
    float bias = 0.015f + 0.05f * (1 - nl) + st / sm_k * 1.5f; int lit = 0;
    for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) if (smap[(size_t)(iv + j * st) * SMS + iu + i * st] <= dl + bias) lit++;
    float f = lit / 25.f; return f * f * (3 - 2 * f);
}
static struct { float p[3], c[3], in, rg; } PL[8]; static int npl;   /* đèn điểm đang hoạt động trong khung hình */
/* Tam giác chờ tô: gom hết rồi vẽ theo hai lượt (độ sâu trước, tô bóng sau) để mỗi điểm ảnh chỉ tô bóng một lần, song song theo dải hàng. */
typedef struct { float sx[3], sy[3], iv[3], wp[3][3], nn[3][3], uv[3][2], lr, lg, lb, specs, emit, tgt[3], btg[3]; int id, tex, lod, flags, ntx, nlod; } RT;   /* flags: 1 = sàn caro, 2 = cắt theo alpha */
static RT *rts; static int *rmn, *rmx; static int nrt, caprt; static Bins Bmain;
static void rt_push(const float *sx, const float *sy, const float *iv, float wp[3][3], float nn[3][3], float uv[3][2], float lr, float lg, float lb, int id, int plane, float specs, float emit, int tex, int ntx) {
    float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]); if (fabsf(area) < 1e-6f) return;
    int ay = (int)floorf(fminf(sy[0], fminf(sy[1], sy[2]))), by_ = (int)ceilf(fmaxf(sy[0], fmaxf(sy[1], sy[2]))), ax = (int)floorf(fminf(sx[0], fminf(sx[1], sx[2]))), bx = (int)ceilf(fmaxf(sx[0], fmaxf(sx[1], sx[2])));
    if (ay < vp[1]) ay = vp[1]; if (by_ > vp[3] - 1) by_ = vp[3] - 1; if (ax < vp[0]) ax = vp[0]; if (bx > vp[2] - 1) bx = vp[2] - 1; if (ay > by_ || ax > bx) return;
    if (nrt == caprt) { caprt = caprt ? caprt * 2 : 4096; rts = realloc(rts, sizeof *rts * (size_t)caprt); rmn = realloc(rmn, sizeof(int) * (size_t)caprt); rmx = realloc(rmx, sizeof(int) * (size_t)caprt); if (!rts || !rmn || !rmx) { caprt = 0; nrt = 0; return; } }
    RT *r = &rts[nrt]; memcpy(r->sx, sx, 12); memcpy(r->sy, sy, 12); memcpy(r->iv, iv, 12); memcpy(r->wp, wp, 36); memcpy(r->nn, nn, 36); if (uv) memcpy(r->uv, uv, 24); else memset(r->uv, 0, 24);
    r->lr = lr; r->lg = lg; r->lb = lb; r->specs = specs; r->emit = emit; r->id = id; r->tex = tex; r->lod = 0; r->flags = plane ? 1 : 0; r->ntx = ntx; r->nlod = 0;
    if (ntx >= 0) {   /* tiếp tuyến của tam giác theo UV */
        float du1 = uv[1][0] - uv[0][0], dv1 = uv[1][1] - uv[0][1], du2 = uv[2][0] - uv[0][0], dv2 = uv[2][1] - uv[0][1], det = du1 * dv2 - du2 * dv1;
        if (fabsf(det) < 1e-12f) r->ntx = -1; else {
            for (int j = 0; j < 3; j++) { float e1 = wp[1][j] - wp[0][j], e2 = wp[2][j] - wp[0][j]; r->tgt[j] = (e1 * dv2 - e2 * dv1) / det; r->btg[j] = (e2 * du1 - e1 * du2) / det; }
            const Tex *T = &TX[ntx]; float au = fabsf(det) * T->w * T->h, as = fabsf(area); if (au > as * 1.4f) { int l = (int)(0.5f * log2f(au / as) + 0.5f); r->nlod = l >= T->nm ? T->nm - 1 : l; } }
    }
    if (tex >= 0) { const Tex *T = &TX[tex]; float au = fabsf((uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[2][0] - uv[0][0]) * (uv[1][1] - uv[0][1])) * T->w * T->h, as = fabsf(area);
        if (au > as * 1.4f) { int l = (int)(0.5f * log2f(au / as) + 0.5f); r->lod = l >= T->nm ? T->nm - 1 : l; } if (T->cut) r->flags |= 2; }
    rmn[nrt] = ay; rmx[nrt] = by_; nrt++;
}
static void tri_depth(int ti, int ya, int yb) {
    const RT *r = &rts[ti]; if (r->flags & 2) return;
    float x0 = r->sx[0], y0 = r->sy[0], x1 = r->sx[1], y1 = r->sy[1], x2 = r->sx[2], y2 = r->sy[2], area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (fabsf(area) < 1e-6f) return;
    int ax = (int)floorf(fminf(x0, fminf(x1, x2))), bx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))), ay = (int)floorf(fminf(y0, fminf(y1, y2))), by_ = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (ax < vp[0]) ax = vp[0]; if (ay < ya) ay = ya; if (ay < vp[1]) ay = vp[1]; if (bx > vp[2] - 1) bx = vp[2] - 1; if (by_ > yb - 1) by_ = yb - 1; if (by_ > vp[3] - 1) by_ = vp[3] - 1;
    float ia = 1 / area;
    for (int y = ay; y <= by_; y++) for (int x = ax; x <= bx; x++) {
        float px = x + .5f, py = y + .5f, w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * ia, w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
        float ivv = w0 * r->iv[0] + w1 * r->iv[1] + w2 * r->iv[2]; size_t k = (size_t)y * W + x; if (ivv > zb[k]) zb[k] = ivv;
    }
}
/* tô bóng từng điểm ảnh: pháp tuyến + vị trí nội suy đúng phối cảnh, texture, ánh sáng bán cầu, mặt trời, phản chiếu, sương mù */
static void apply_normal_map(float *N, const float *tg, const float *bt, const float *tc) {   /* kiểu OpenGL: xanh lá = +V */
    float T[3], B[3], dt = N[0] * tg[0] + N[1] * tg[1] + N[2] * tg[2], db = N[0] * bt[0] + N[1] * bt[1] + N[2] * bt[2];
    for (int j = 0; j < 3; j++) { T[j] = tg[j] - N[j] * dt; B[j] = bt[j] - N[j] * db; }
    float lt_ = sqrtf(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]), lb = sqrtf(B[0] * B[0] + B[1] * B[1] + B[2] * B[2]); if (lt_ < 1e-12f || lb < 1e-12f) return;
    float x = tc[0] * 2 - 1, y = tc[1] * 2 - 1, z = tc[2] * 2 - 1;
    for (int j = 0; j < 3; j++) N[j] = T[j] / lt_ * x + B[j] / lb * y + N[j] * z;
    float l = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]); if (l > 1e-6f) { N[0] /= l; N[1] /= l; N[2] /= l; }
}
static void tri_shade(int ti, int ya, int yb) {
    const RT *r = &rts[ti]; const float *iv = r->iv; const float(*wp)[3] = r->wp; const float(*nn)[3] = r->nn; int plane = r->flags & 1, cut = r->flags & 2, id = r->id; float specs = r->specs, emit = r->emit;
    float x0 = r->sx[0], y0 = r->sy[0], x1 = r->sx[1], y1 = r->sy[1], x2 = r->sx[2], y2 = r->sy[2];
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (fabsf(area) < 1e-6f) return;
    int ax = (int)floorf(fminf(x0, fminf(x1, x2))), bx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))), ay = (int)floorf(fminf(y0, fminf(y1, y2))), by_ = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (ax < vp[0]) ax = vp[0]; if (ay < ya) ay = ya; if (ay < vp[1]) ay = vp[1]; if (bx > vp[2] - 1) bx = vp[2] - 1; if (by_ > yb - 1) by_ = yb - 1; if (by_ > vp[3] - 1) by_ = vp[3] - 1;
    float ia = 1 / area; static const float LC[3] = {1.0f, 0.95f, 0.85f}; const Tex *TT = r->tex >= 0 ? &TX[r->tex] : NULL;
    for (int y = ay; y <= by_; y++) for (int x = ax; x <= bx; x++) {
        float px = x + .5f, py = y + .5f, w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * ia, w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
        float ivv = w0 * iv[0] + w1 * iv[1] + w2 * iv[2]; size_t k = (size_t)y * W + x;
        if (cut ? ivv <= zb[k] : ivv < zb[k] * (1.f - 2e-6f)) continue;
        float q0 = w0 * iv[0] / ivv, q1 = w1 * iv[1] / ivv, q2 = 1 - q0 - q1, P[3], N[3], base[3] = {r->lr, r->lg, r->lb};
        if (TT) { float tc[4]; tex_sample(TT, q0 * r->uv[0][0] + q1 * r->uv[1][0] + q2 * r->uv[2][0], q0 * r->uv[0][1] + q1 * r->uv[1][1] + q2 * r->uv[2][1], r->lod, tc);
            if (cut && tc[3] < .5f) continue; base[0] *= tc[0] * tc[0]; base[1] *= tc[1] * tc[1]; base[2] *= tc[2] * tc[2]; }
        for (int j = 0; j < 3; j++) { P[j] = q0 * wp[0][j] + q1 * wp[1][j] + q2 * wp[2][j]; N[j] = q0 * nn[0][j] + q1 * nn[1][j] + q2 * nn[2][j]; }
        float nl = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]); if (nl > 1e-6f) { N[0] /= nl; N[1] /= nl; N[2] /= nl; }
        if (r->ntx >= 0) { float tc[4]; tex_sample(&TX[r->ntx], q0 * r->uv[0][0] + q1 * r->uv[1][0] + q2 * r->uv[2][0], q0 * r->uv[0][1] + q1 * r->uv[1][1] + q2 * r->uv[2][1], r->nlod, tc); apply_normal_map(N, r->tgt, r->btg, tc); }
        float d = N[0] * Ld[0] + N[1] * Ld[1] + N[2] * Ld[2]; if (d < 0) d = 0; float hemi = N[1] * .5f + .5f, shd = d > 0 ? shadow_at(P, d) : 1.f;
        float amb[3] = {lt.amb * (.45f + .15f * hemi), lt.amb * (.40f + .32f * hemi), lt.amb * (.35f + .60f * hemi)};
        if (plane && (((int)floorf(P[0]) + (int)floorf(P[2])) & 1)) { base[0] *= .78f; base[1] *= .78f; base[2] *= .78f; }
        float sp = 0;
        if (specs > 0 && lt.spec && d > 0) {
            float V[3] = {cam.ex - P[0], cam.ey - P[1], cam.ez - P[2]}, vl = sqrtf(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]) + 1e-6f; V[0] /= vl; V[1] /= vl; V[2] /= vl;
            float Hh[3] = {Ld[0] + V[0], Ld[1] + V[1], Ld[2] + V[2]}, hl = sqrtf(Hh[0] * Hh[0] + Hh[1] * Hh[1] + Hh[2] * Hh[2]) + 1e-6f, nh = (N[0] * Hh[0] + N[1] * Hh[1] + N[2] * Hh[2]) / hl;
            if (nh > 0) { float n2 = nh * nh, n4 = n2 * n2, n8 = n4 * n4, n16 = n8 * n8, n32 = n16 * n16; sp = n32 * n4 * specs * lt.inten * shd; }
        }
        float pl[3] = {0, 0, 0}, plsp[3] = {0, 0, 0};
        for (int q = 0; q < npl; q++) {   /* đèn điểm: suy giảm theo khoảng cách, khuếch tán + phản chiếu */
            float Lv[3] = {PL[q].p[0] - P[0], PL[q].p[1] - P[1], PL[q].p[2] - P[2]}, dd = sqrtf(Lv[0] * Lv[0] + Lv[1] * Lv[1] + Lv[2] * Lv[2]);
            if (dd >= PL[q].rg || dd < 1e-5f) continue; float att = 1 - dd / PL[q].rg; att *= att * PL[q].in; Lv[0] /= dd; Lv[1] /= dd; Lv[2] /= dd;
            float nd = N[0] * Lv[0] + N[1] * Lv[1] + N[2] * Lv[2]; if (nd <= 0) continue;
            for (int j = 0; j < 3; j++) pl[j] += PL[q].c[j] * nd * att;
            if (specs > 0 && lt.spec) {
                float V2[3] = {cam.ex - P[0], cam.ey - P[1], cam.ez - P[2]}, vl2 = sqrtf(V2[0] * V2[0] + V2[1] * V2[1] + V2[2] * V2[2]) + 1e-6f;
                float H2[3] = {Lv[0] + V2[0] / vl2, Lv[1] + V2[1] / vl2, Lv[2] + V2[2] / vl2}, hl2 = sqrtf(H2[0] * H2[0] + H2[1] * H2[1] + H2[2] * H2[2]) + 1e-6f, nh2 = (N[0] * H2[0] + N[1] * H2[1] + N[2] * H2[2]) / hl2;
                if (nh2 > 0) { float m2 = nh2 * nh2, m4 = m2 * m2, m8 = m4 * m4, m16 = m8 * m8; for (int j = 0; j < 3; j++) plsp[j] += PL[q].c[j] * m16 * specs * att * .6f; }
            }
        }
        float rgb[3];
        for (int j = 0; j < 3; j++) { float v = base[j] * (amb[j] + lt.inten * d * shd * LC[j] + pl[j] + emit) + sp * LC[j] + plsp[j]; if (v > 1) v = 1; rgb[j] = sqrtf(v) * 255.f; }
        if (lt.fog) { float f = (1 / ivv - fog_s) / fog_w; if (f > 0) { if (f > 1) f = 1; f *= .9f; rgb[0] += (sk_fogc[0] - rgb[0]) * f; rgb[1] += (sk_fogc[1] - rgb[1]) * f; rgb[2] += (sk_fogc[2] - rgb[2]) * f; } }
        if (ivv > zb[k]) zb[k] = ivv; fb[k] = 0xff000000u | (u32)rgb[0] << 16 | (u32)rgb[1] << 8 | (u32)rgb[2]; ib[k] = id;
    }
}
static void rt_flush(void) {
    if (nrt <= 0) return;
    bins_build(&Bmain, vp[1], vp[3], nrt, rmn, rmx); par_run(&Bmain, tri_depth); par_run(&Bmain, tri_shade);
}
static const float *mesh_bb(int m) {   /* hộp bao cục bộ của mesh (tính một lần) */
    if (!MBBok[m]) { float *b = MBB[m]; b[0] = b[1] = b[2] = 1e30f; b[3] = b[4] = b[5] = -1e30f; for (int v = 0; v < MNV[m]; v++) for (int j = 0; j < 3; j++) { float c = MVp[m][3 * v + j]; if (c < b[j]) b[j] = c; if (c > b[3 + j]) b[3 + j] = c; } MBBok[m] = 1; }
    return MBB[m];
}
static int obj_offscreen(int i, int mh) {   /* 1 nếu cả đối tượng nằm ngoài khung nhìn / sau camera: bỏ qua mà không phải xử lý tam giác */
    if (MNV[mh] < 1) return 1; const float *b = mesh_bb(mh); int allfront = 1, anyfront = 0; float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
    for (int c = 0; c < 8; c++) { float p[3] = {c & 1 ? b[3] : b[0], c & 2 ? b[4] : b[1], c & 4 ? b[5] : b[2]}, w[3], v[3]; m4_pt(&wm[i], p, w); to_view(w, v);
        if (v[2] < NEAR_Z) allfront = 0; else { float sx, sy; anyfront = 1; proj_view(v, &sx, &sy); if (sx < minx) minx = sx; if (sx > maxx) maxx = sx; if (sy < miny) miny = sy; if (sy > maxy) maxy = sy; } }
    if (!anyfront) return 1; if (!allfront) return 0; return maxx < vp[0] || minx > vp[2] || maxy < vp[1] || miny > vp[3];
}
/* làm mịn mép: pixel nằm trên ranh giới hai đối tượng được trộn với 4 láng giềng */
static void aa_pass(int x0, int y0, int x1, int y1) {
    for (int y = y0 + 1; y < y1 - 1; y++) for (int x = x0 + 1; x < x1 - 1; x++) {
        size_t k = (size_t)y * W + x; int id = ib[k]; if (id == ib[k - 1] && id == ib[k + 1] && id == ib[k - W] && id == ib[k + W]) continue;
        u32 c0 = fb[k], c1 = fb[k - 1], c2 = fb[k + 1], c3 = fb[k - W], c4 = fb[k + W]; u32 o = 0xff000000u;
        for (int sh = 0; sh <= 16; sh += 8) o |= (((c0 >> sh & 255) * 4 + (c1 >> sh & 255) + (c2 >> sh & 255) + (c3 >> sh & 255) + (c4 >> sh & 255)) / 8) << sh;
        fb[k] = o;
    }
}
static int g_vpc, vp_reuse, vp_force, sk_pending;   /* sk_pending: cubemap mây còn đang dựng dần -> tiếp tục vẽ lại */   /* g_vpc: dùng bộ nhớ đệm khung nhìn (chỉ khi chạy cửa sổ); vp_reuse: sự kiện vừa rồi không đụng tới khung 3D */
#include "gk_gpu.h"
static void draw_scene(int x0, int y0, int x1, int y1);
/* Giảm độ phân giải khi thao tác: máy vẽ không kịp thì khung 3D vẽ nửa cỡ lúc đang kéo/xoay, đứng yên lại vẽ đủ nét. */
static int g_interact, g_half, g_lowres, g_slow, g_div = 1, g_divsel = 2; static float g_ms3d, g_fps; static double g_pf_vp, g_pf_sky;   /* g_fps: số khung/giây thật khi đang vẽ liên tục */   /* g_div: hệ số giảm độ phân giải khi đang kéo/xoay (1 = nét đủ) */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int cpu_raster_now(void);
static void draw_scene_cached(int x0, int y0, int x1, int y1) {
    static u32 *cf; static float *cz; static int *ci; static int cw, ch, cx0, cy0, cx1, cy1, cok; size_t row = (size_t)(x1 - x0);
    if (g_vpc && vp_reuse && !vp_force && !g_pt_pending && !sk_pending && !(g_lowres && !g_interact) && cok && cw == W && ch == H && cx0 == x0 && cy0 == y0 && cx1 == x1 && cy1 == y1) {
        for (int y = y0; y < y1; y++) { size_t o = (size_t)y * W + x0; memcpy(fb + o, cf + o, row * 4); memcpy(zb + o, cz + o, row * 4); memcpy(ib + o, ci + o, row * 4); } return; }
    int cpu_ras = cpu_raster_now(); g_half = g_vpc && g_interact && g_slow && !mode2d && cpu_ras; g_lowres = g_half;   /* GPU luôn vẽ đủ nét: không giảm độ phân giải */ g_div = g_half ? g_divsel : 1;
    double t0 = now_ms(); draw_scene(x0, y0, x1, y1); g_ms3d = (float)(now_ms() - t0); g_half = 0; vp_force = 0;
    if (!g_lowres) { g_slow = g_ms3d > 22.f; g_divsel = g_ms3d > 110.f ? 4 : g_ms3d > 55.f ? 3 : 2; }   /* khung nét: đo độ nặng rồi chọn 1/2, 1/3 hay 1/4 */
    else if (g_ms3d > 24.f && g_divsel < 4) g_divsel++; else if (g_ms3d < 8.f && g_divsel > 2) g_divsel--;   /* khung thấp: tinh chỉnh để bám ~16 ms */
    if (!g_vpc) return;
    if (g_interact && !g_lowres) { cok = 0; return; }   /* đang xoay/kéo: khung sau chắc chắn vẽ lại, khỏi chép 3 bộ đệm */
    if (cw != W || ch != H || !cf) { free(cf); free(cz); free(ci); cf = malloc((size_t)W * H * 4); cz = malloc((size_t)W * H * 4); ci = malloc((size_t)W * H * 4); cw = W; ch = H; }
    if (!cf || !cz || !ci) { cok = 0; return; }
    for (int y = y0; y < y1; y++) { size_t o = (size_t)y * W + x0; memcpy(cf + o, fb + o, row * 4); memcpy(cz + o, zb + o, row * 4); memcpy(ci + o, ib + o, row * 4); }
    cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; cok = 1;
}
#include "gk_edit.h"
static int cpu_raster_now(void) { return g_render == R_CPU || g_shade != SHD_MAT; }
/* ---- 0.17.0: loại bỏ mặt sau cho mesh kín (hàn đỉnh trùng vị trí, kiểm tra cạnh có hướng, dấu thể tích theo từng mảnh) ---- */
static u8 *MCl[NMESHES]; static unsigned long long MClSig[NMESHES]; static int cull_min = 1500, g_nocull; static const int CULL_MAX = 1000000;
static unsigned long long mesh_sig(int m) {
    unsigned long long h = 1469598103934665603ull ^ (unsigned long long)(size_t)MVp[m] ^ ((unsigned long long)MNV[m] << 24) ^ ((unsigned long long)MNT[m] << 4) ^ ((unsigned long long)MVER[m] << 44);
    int st = MNV[m] / 24 + 1; for (int v = 0; v < MNV[m]; v += st) for (int j = 0; j < 3; j++) { unsigned b; memcpy(&b, &MVp[m][3 * v + j], 4); h = (h ^ b) * 1099511628211ull; } return h | 1;
}
static int uf_find(int *p, int a) { while (p[a] != a) { p[a] = p[p[a]]; a = p[a]; } return a; }
static u8 *cull_build(int m) {
    int nv = MNV[m], nt = MNT[m]; const float *V = MVp[m]; const int *T = MTp[m]; if (nv < 4 || nt < 4 || !V || !T) return NULL;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; for (int v = 0; v < nv; v++) for (int j = 0; j < 3; j++) { float c = V[3 * v + j]; if (c < lo[j]) lo[j] = c; if (c > hi[j]) hi[j] = c; }
    float dg = sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])); if (!(dg > 1e-9f)) return NULL; float eps = dg * 1e-6f;
    size_t ps = 1; while (ps < (size_t)nv * 2) ps <<= 1; int *ptab = malloc(ps * sizeof *ptab), *wid = malloc((size_t)nv * sizeof *wid), *ids = malloc((size_t)nv * sizeof *ids); u8 *cl = calloc((size_t)nt, 1);
    if (!ptab || !wid || !ids || !cl) { free(ptab); free(wid); free(ids); free(cl); return NULL; } memset(ptab, 0xff, ps * sizeof *ptab); int nw = 0;
    for (int v = 0; v < nv; v++) {
        long long q[3]; for (int j = 0; j < 3; j++) q[j] = llroundf((V[3 * v + j] - lo[j]) / eps);
        size_t h = (size_t)((unsigned long long)q[0] * 73856093ull ^ (unsigned long long)q[1] * 19349663ull ^ (unsigned long long)q[2] * 83492791ull) & (ps - 1);
        for (;; h = (h + 1) & (ps - 1)) { int r = ptab[h]; if (r < 0) { ptab[h] = v; ids[v] = nw++; wid[v] = ids[v]; break; }
            long long qr[3]; for (int j = 0; j < 3; j++) qr[j] = llroundf((V[3 * r + j] - lo[j]) / eps); if (qr[0] == q[0] && qr[1] == q[1] && qr[2] == q[2]) { wid[v] = ids[r]; break; } }
    }
    free(ptab); free(ids);
    size_t es = 1; while (es < (size_t)nt * 6) es <<= 1; unsigned long long *ek = malloc(es * sizeof *ek); u8 *ec = calloc(es, 1); int *par = malloc((size_t)nw * sizeof *par); double *vol = calloc((size_t)nw, sizeof *vol); u8 *bad = calloc((size_t)nw, 1);
    if (!ek || !ec || !par || !vol || !bad) { free(ek); free(ec); free(par); free(vol); free(bad); free(wid); free(cl); return NULL; }
    memset(ek, 0xff, es * sizeof *ek); for (int i = 0; i < nw; i++) par[i] = i;
#define EH(a, b) ((size_t)(((unsigned long long)(a) * 0x9E3779B97F4A7C15ull ^ (unsigned long long)(b) * 0xC2B2AE3D27D4EB4Full) >> 20) & (es - 1))
    for (int t = 0; t < nt; t++) { int A[3]; for (int k = 0; k < 3; k++) { int ix = T[3 * t + k]; A[k] = ix >= 0 && ix < nv ? wid[ix] : 0; }
        if (A[0] == A[1] || A[1] == A[2] || A[0] == A[2]) continue;   /* tam giác suy biến (cực cầu...): bỏ qua hoàn toàn */
        for (int k = 0; k < 3; k++) { int a = A[k], b = A[(k + 1) % 3]; unsigned long long key = (unsigned long long)a << 32 | (unsigned)b; size_t h = EH(a, b);
            for (;; h = (h + 1) & (es - 1)) { if (ek[h] == ~0ull) { ek[h] = key; ec[h] = 1; break; } if (ek[h] == key) { if (ec[h] < 255) ec[h]++; break; } } }
        int r0 = uf_find(par, A[0]), r1 = uf_find(par, A[1]), r2 = uf_find(par, A[2]); if (r1 != r0) par[r1] = r0; r2 = uf_find(par, A[2]); r0 = uf_find(par, A[0]); if (r2 != r0) par[r2] = r0; }
    for (int t = 0; t < nt; t++) { int A[3]; for (int k = 0; k < 3; k++) { int ix = T[3 * t + k]; A[k] = ix >= 0 && ix < nv ? wid[ix] : 0; } if (A[0] == A[1] || A[1] == A[2] || A[0] == A[2]) continue; int root = uf_find(par, A[0]); int ok = 1;
        for (int k = 0; k < 3 && ok; k++) { int a = A[k], b = A[(k + 1) % 3]; unsigned long long key = (unsigned long long)a << 32 | (unsigned)b, rk = (unsigned long long)b << 32 | (unsigned)a; int c1 = 0, c2 = 0; size_t h = EH(a, b);
            for (;; h = (h + 1) & (es - 1)) { if (ek[h] == ~0ull) break; if (ek[h] == key) { c1 = ec[h]; break; } } h = EH(b, a);
            for (;; h = (h + 1) & (es - 1)) { if (ek[h] == ~0ull) break; if (ek[h] == rk) { c2 = ec[h]; break; } } if (c1 != 1 || c2 != 1) ok = 0; }
        if (!ok) { bad[root] = 1; continue; }
        const float *p0 = &V[3 * T[3 * t]], *p1 = &V[3 * T[3 * t + 1]], *p2 = &V[3 * T[3 * t + 2]]; vol[root] += ((double)p0[0] * ((double)p1[1] * p2[2] - (double)p1[2] * p2[1]) - (double)p0[1] * ((double)p1[0] * p2[2] - (double)p1[2] * p2[0]) + (double)p0[2] * ((double)p1[0] * p2[1] - (double)p1[1] * p2[0])) / 6; }
#undef EH
    double vmin = 1e-9 * (double)dg * dg * dg; int ncl = 0;
    for (int t = 0; t < nt; t++) { int A[3]; for (int k = 0; k < 3; k++) { int ix = T[3 * t + k]; A[k] = ix >= 0 && ix < nv ? wid[ix] : 0; } if (A[0] == A[1] || A[1] == A[2] || A[0] == A[2]) continue; int root = uf_find(par, A[0]); if (bad[root] || fabs(vol[root]) < vmin) continue; cl[t] = vol[root] > 0 ? 1 : 2; ncl++; }
    free(ek); free(ec); free(par); free(vol); free(bad); free(wid); if (!ncl) { free(cl); return NULL; } return cl;
}
static const u8 *mesh_cull(int m, int allow) {   /* cl[t] = 0: vẽ luôn; 1/2: có thể bỏ nếu quay lưng (dấu = chiều thể tích) */
    if (g_edit_obj >= 0 && m == em_m) { MClSig[m] = 0; return NULL; }   /* đang sửa mesh này: đỉnh đổi liên tục, không dùng bộ đệm */
    if (g_nocull || !allow || m < 0 || MNT[m] < cull_min || MNT[m] > CULL_MAX) return NULL;
    for (int q = 0; q < MNS[m]; q++) { int tx = MSL[m][q].tex; if (tx >= 0 && tx < ntex && TX[tx].cut) return NULL; }
    unsigned long long sg = mesh_sig(m); if (MClSig[m] != sg) { free(MCl[m]); MCl[m] = cull_build(m); MClSig[m] = sg; } return MCl[m];
}
static void draw_geometry(int x0, int y0, int x1, int y1) {
    int gpu = !mode2d && g_render != R_CPU && g_shade == SHD_MAT && gpu_render(x0, y0, x1, y1);
    if (mode2d || g_render == R_CPU || g_shade != SHD_MAT) g_pt_pending = 0;
    if (!gpu) shadow_build(); nrt = 0;
    static float *vcw, *vcv; static size_t vccap;
    for (int i = 0; !gpu && i < sc.n; i++) {
        Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY) continue; int sh = o->shape; if (g_shade == SHD_WIRE && !mode2d) { wire_obj(i); continue; } u32 base = g_shade == SHD_SOLID && !mode2d ? 0xffb4b9c4u : (o->col | 0xff000000u);
        float lr = lin2(base >> 16 & 255), lg = lin2(base >> 8 & 255), lb = lin2(base & 255);
        int mh = mesh_of(o), ns = g_shade == SHD_SOLID && !mode2d ? 0 : MNS[mh]; float scl[MAXSLOT][3];
        for (int q = 0; q < ns; q++) { u32 c = MSL[mh][q].col; scl[q][0] = lr * lin2(c >> 16 & 255); scl[q][1] = lg * lin2(c >> 8 & 255); scl[q][2] = lb * lin2(c & 255); }
        const float *WVc = NULL, *VVc = NULL; const u8 *cl = NULL; float cdet = 1;
        if (!mode2d) {
            if (obj_offscreen(i, mh)) continue;
            cl = mesh_cull(mh, g_shade != SHD_WIRE && !(o->bind > 0 && mh >= DER0)); if (cl) { const float *b = mesh_bb(mh), *wm_ = wm[i].m; cdet = wm_[0] * (wm_[5] * wm_[10] - wm_[6] * wm_[9]) - wm_[1] * (wm_[4] * wm_[10] - wm_[6] * wm_[8]) + wm_[2] * (wm_[4] * wm_[9] - wm_[5] * wm_[8]); cdet = cdet < 0 ? -1.f : 1.f;
                float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; for (int c = 0; c < 8; c++) { float pp[3] = {c & 1 ? b[3] : b[0], c & 2 ? b[4] : b[1], c & 4 ? b[5] : b[2]}, ww[3]; m4_pt(&wm[i], pp, ww); for (int j = 0; j < 3; j++) { if (ww[j] < mn[j]) mn[j] = ww[j]; if (ww[j] > mx[j]) mx[j] = ww[j]; } }
                float ce[3] = {cam.ex, cam.ey, cam.ez}; int inside = 1; for (int j = 0; j < 3; j++) if (ce[j] < mn[j] || ce[j] > mx[j]) inside = 0; if (inside) cl = NULL; }
            size_t need = (size_t)MNV[mh] * 3; if (need > vccap) { vccap = need + need / 4 + 96; vcw = realloc(vcw, vccap * sizeof *vcw); vcv = realloc(vcv, vccap * sizeof *vcv); } if (!vcw || !vcv) { vccap = 0; continue; }
            for (int v = 0; v < MNV[mh]; v++) { m4_pt(&wm[i], &MVp[mh][3 * v], vcw + 3 * v); to_view(vcw + 3 * v, vcv + 3 * v); } WVc = vcw; VVc = vcv;
        }
        for (int t = 0; t < MNT[mh]; t++) {
            float wv[3][3], vv[3][3];
            if (mode2d) {
                for (int k = 0; k < 3; k++) m4_pt(&wm[i], VTX(mh, t, k), wv[k]);
                float sx[3], sy[3], iv[3]; int ok = 1; for (int k = 0; k < 3; k++) ok &= project(wv[k], &sx[k], &sy[k], &iv[k]); stat_tris++;
                if (ok) { float kk[3]; for (int q = 0; q < 3; q++) { float ly = VTX(mh, t, q)[1], tt = .5f - ly; tt = tt < 0 ? 0 : tt > 1 ? 1 : tt; kk[q] = 1.f + o->grad * .45f * (1.f - 2.f * tt); }
                    if (o->alpha >= .999f && o->grad <= 0) tri_fill(sx[0], sy[0], iv[0], sx[1], sy[1], iv[1], sx[2], sy[2], iv[2], base, i);
                    else tri_fill_g(sx[0], sy[0], iv[0], sx[1], sy[1], iv[1], sx[2], sy[2], iv[2], kk[0], kk[1], kk[2], base, o->alpha, i); }
                continue;
            }
            for (int k = 0; k < 3; k++) { int ix = MTp[mh][3 * t + k]; memcpy(wv[k], WVc + 3 * ix, 12); memcpy(vv[k], VVc + 3 * ix, 12); }
            if (vv[0][2] >= NEAR_Z && vv[1][2] >= NEAR_Z && vv[2][2] >= NEAR_Z) {   /* tam giác hoàn toàn ngoài khung nhìn: bỏ sớm */
                float qx[3], qy[3]; for (int k = 0; k < 3; k++) proj_view(vv[k], &qx[k], &qy[k]);
                { float bx0 = fminf(qx[0], fminf(qx[1], qx[2])), bx1 = fmaxf(qx[0], fmaxf(qx[1], qx[2])), by0 = fminf(qy[0], fminf(qy[1], qy[2])), by1 = fmaxf(qy[0], fmaxf(qy[1], qy[2]));   /* tam giác nhỏ hơn một điểm ảnh, không phủ tâm điểm ảnh nào: bỏ (không đổi kết quả) */
                  if (!g_nocull && (ceilf(bx0 - .51f) > floorf(bx1 - .49f) || ceilf(by0 - .51f) > floorf(by1 - .49f))) continue; }
                if (fmaxf(qx[0], fmaxf(qx[1], qx[2])) < vp[0] || fminf(qx[0], fminf(qx[1], qx[2])) > vp[2] || fmaxf(qy[0], fmaxf(qy[1], qy[2])) < vp[1] || fminf(qy[0], fminf(qy[1], qy[2])) > vp[3]) continue;
            }
            if (cl && cl[t]) { float ax = wv[1][0] - wv[0][0], ay = wv[1][1] - wv[0][1], az = wv[1][2] - wv[0][2], bx = wv[2][0] - wv[0][0], by2 = wv[2][1] - wv[0][1], bz = wv[2][2] - wv[0][2];
                float gx = ay * bz - az * by2, gy = az * bx - ax * bz, gz = ax * by2 - ay * bx, fc = gx * (cam.ex - wv[0][0]) + gy * (cam.ey - wv[0][1]) + gz * (cam.ez - wv[0][2]); if ((cl[t] == 1 ? cdet : -cdet) * fc < 0) continue; }
            float nn[3][3]; int cust = mh >= MESH0 && MCn[mh], smooth = cust || sh == SH_SPHERE || (sh == SH_CYL && (t & 3) < 2);
            if (smooth) {
                for (int k = 0; k < 3; k++) {
                    const float *m = wm[i].m; float ln[3]; if (cust) memcpy(ln, &MCn[mh][9 * t + 3 * k], 12); else { const float *lv = VTX(mh, t, k); ln[0] = lv[0] * 2; ln[1] = sh == SH_CYL ? 0 : lv[1] * 2; ln[2] = lv[2] * 2; }
                    float nx = m[0] * ln[0] + m[1] * ln[1] + m[2] * ln[2], ny = m[4] * ln[0] + m[5] * ln[1] + m[6] * ln[2], nz = m[8] * ln[0] + m[9] * ln[1] + m[10] * ln[2], nl = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-9f;
                    nn[k][0] = nx / nl; nn[k][1] = ny / nl; nn[k][2] = nz / nl;
                }
            } else {
                float ax = wv[1][0] - wv[0][0], ay = wv[1][1] - wv[0][1], az = wv[1][2] - wv[0][2], bx = wv[2][0] - wv[0][0], by2 = wv[2][1] - wv[0][1], bz = wv[2][2] - wv[0][2];
                float nx = ay * bz - az * by2, ny = az * bx - ax * bz, nz = ax * by2 - ay * bx, nl = sqrtf(nx * nx + ny * ny + nz * nz); if (nl < 1e-9f) continue; nx /= nl; ny /= nl; nz /= nl;
                if (nx * (cam.ex - wv[0][0]) + ny * (cam.ey - wv[0][1]) + nz * (cam.ez - wv[0][2]) < 0) { nx = -nx; ny = -ny; nz = -nz; }
                for (int k = 0; k < 3; k++) { nn[k][0] = nx; nn[k][1] = ny; nn[k][2] = nz; }
            }
            stat_tris++;
            float tl = lr, tg = lg, tb = lb; int tex = -1, ntx = -1;
            if (ns) { int sl = MTs[mh] ? MTs[mh][t] : 0; if (sl >= ns) sl = ns - 1; tl = scl[sl][0]; tg = scl[sl][1]; tb = scl[sl][2]; int tx = MSL[mh][sl].tex; if (tx >= 0 && tx < ntex && TX[tx].nm > 0 && MUV[mh]) tex = tx; int nx = MSL[mh][sl].nrm - 1; if (nx >= 0 && nx < ntex && TX[nx].nm > 0 && MUV[mh]) ntx = nx; }
            float pv[3][VS], pc[4][VS]; for (int k = 0; k < 3; k++) { memcpy(pv[k], vv[k], 12); memcpy(pv[k] + 3, wv[k], 12); memcpy(pv[k] + 6, nn[k], 12); if (tex >= 0 || ntx >= 0) memcpy(pv[k] + 9, &MUV[mh][6 * t + 2 * k], 8); else { pv[k][9] = 0; pv[k][10] = 0; } }
            int m = clip_near9(pv, 3, pc); if (m < 3) continue; float sx[4], sy[4], iv[4];
            for (int k = 0; k < m; k++) { proj_view(pc[k], &sx[k], &sy[k]); iv[k] = 1 / pc[k][2]; }
            for (int k = 1; k + 1 < m; k++) {
                int ix[3] = {0, k, k + 1}; float tsx[3], tsy[3], tiv[3], twp[3][3], tnn[3][3], tuv[3][2];
                for (int q = 0; q < 3; q++) { tsx[q] = sx[ix[q]]; tsy[q] = sy[ix[q]]; tiv[q] = iv[ix[q]]; memcpy(twp[q], pc[ix[q]] + 3, 12); memcpy(tnn[q], pc[ix[q]] + 6, 12); memcpy(tuv[q], pc[ix[q]] + 9, 8); }
                rt_push(tsx, tsy, tiv, twp, tnn, tuv, tl, tg, tb, i, sh == SH_PLANE, o->spec, o->emit, tex, ntx);
            }
        }
    }
    rt_flush();
    if (!gpu || !G.samples) aa_pass(x0, y0, x1, y1);
}
static void draw_geometry_half(int x0, int y0, int x1, int y1) {   /* vẽ vào bộ đệm nửa cỡ rồi phóng 2x đè lên nền + lưới */
    static u32 *hf; static float *hz; static int *hi; static size_t cap;
    const int dv = g_div < 2 ? 2 : g_div; int w = x1 - x0, h = y1 - y0, hw = (w + dv - 1) / dv, hh = (h + dv - 1) / dv; size_t n = (size_t)hw * hh;
    if (n > cap) { free(hf); free(hz); free(hi); hf = malloc(n * 4); hz = malloc(n * 4); hi = malloc(n * 4); cap = hf && hz && hi ? n : 0; }
    if (n > cap || !n) { draw_geometry(x0, y0, x1, y1); return; }
    u32 *kf = fb; float *kz = zb; int *ki = ib; int kw = W, kh = H;
    memset(hf, 0, n * 4); memset(hz, 0, n * 4); memset(hi, 0xff, n * 4);
    fb = hf; zb = hz; ib = hi; W = hw; H = hh; cam_setup(0, 0, hw, hh); draw_geometry(0, 0, hw, hh);
    fb = kf; zb = kz; ib = ki; W = kw; H = kh; cam_setup(x0, y0, x1, y1);
    for (int y = 0; y < h; y++) { size_t d = (size_t)(y0 + y) * W + x0, q = (size_t)(y / dv) * hw; for (int x = 0; x < w; x++) if (hi[q + x / dv] >= 0) { fb[d + x] = hf[q + x / dv]; ib[d + x] = hi[q + x / dv]; } }
}
static const char *SKYN[4] = {"Day", "Sunset", "Night", "Overcast"};
#include "gk_sky.h"
static void draw_scene(int x0, int y0, int x1, int y1) {
    static const u32 AX[3] = {0xffe5483f, 0xff4cd45c, 0xff4a8cf0};
    if (!mesh_ready) mesh_init();
    world_all(); cam_setup(x0, y0, x1, y1); stat_tris = 0; light_dir(Ld); npl = 0; fog_s = 8 + cdist * 1.2f; fog_w = 20 + cdist * 2.f;
    for (int i = 0; i < sc.n && npl < 8; i++) if (vis[i] && sc.o[i].shape == SH_LIGHT && !mode2d) {
        u32 lc = sc.o[i].col; PL[npl].p[0] = wm[i].m[3]; PL[npl].p[1] = wm[i].m[7]; PL[npl].p[2] = wm[i].m[11];
        PL[npl].c[0] = lin2(lc >> 16 & 255); PL[npl].c[1] = lin2(lc >> 8 & 255); PL[npl].c[2] = lin2(lc & 255); PL[npl].in = sc.o[i].inten; PL[npl].rg = sc.o[i].range; npl++;
    }
    for (int y = y0; y < y1; y++) {
        float t = (y - y0) / (float)(y1 - y0 > 1 ? y1 - y0 : 1); u32 c;
        if (mode2d) c = 0xff000000u | (int)(46 - 17 * t) << 16 | (int)(52 - 19 * t) << 8 | (int)(65 - 24 * t);
        else c = 0xff000000u | (int)(18 + 54 * t) << 16 | (int)(26 + 60 * t) << 8 | (int)(44 + 68 * t);   /* bầu trời: tối ở đỉnh, sáng dần về chân trời */
        fbrect(x0, y, x1 - x0, 1, c); memset(zb + (size_t)y * W + x0, 0, (size_t)(x1 - x0) * sizeof *zb); for (int x = x0; x < x1; x++) ib[(size_t)y * W + x] = -1;
    }
    { double pk = now_ms(); if (!mode2d) sky_fill(x0, y0, x1, y1); g_pf_sky += now_ms() - pk; }
    if (ov_on) draw_grid();
    if (g_half) draw_geometry_half(x0, y0, x1, y1); else draw_geometry(x0, y0, x1, y1);
    if (!ov_on) return;
    if (!mode2d && show_sun) {   /* biểu tượng mặt trời khi mở tab Lighting */
        float t0[3] = {ctx_, cty_, ctz_}, sp[3] = {t0[0] + Ld[0] * 3.5f, t0[1] + Ld[1] * 3.5f, t0[2] + Ld[2] * 3.5f}, sx, sy, iv; line3(t0, sp, 0xffffd54f, 1);
        if (project(sp, &sx, &sy, &iv)) { int r = 5 * S; for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r) vpix((int)sx + dx, (int)sy + dy, 0xffffd54f);
            for (int k = 0; k < 8; k++) { float an = k * 0.785398f; dline(sx + cosf(an) * (r + 2), sy + sinf(an) * (r + 2), sx + cosf(an) * (r + 2 + 3 * S), sy + sinf(an) * (r + 2 + 3 * S), 0xffffd54f, 1); } }
    }
    if (!mode2d) {   /* la bàn trục ở góc khung nhìn */
        int cx = x1 - 34 * S, cy = y0 + 34 * S, len = 16 * S; static const char *AL[3] = {"X", "Y", "Z"}; static const float E[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        for (int a = 0; a < 3; a++) {
            float ex = (E[a][0] * cam.rx + E[a][1] * cam.ry + E[a][2] * cam.rz) * len, ey = -(E[a][0] * cam.ux + E[a][1] * cam.uy + E[a][2] * cam.uz) * len;
            dline((float)cx, (float)cy, cx + ex, cy + ey, AX[a], S > 1 ? 2 : 1); fbtext((int)(cx + ex * 1.25f) - 3 * S, (int)(cy + ey * 1.25f) - 3 * S, AL[a], S, AX[a]);
        }
    }
    for (int i = 0; i < sc.n; i++) if (vis[i] && i != g_camview && (sc.o[i].shape == SH_CAMERA || sc.o[i].shape == SH_BONE)) wire_marker(i);
    for (int i = 0; i < sc.n; i++) if (vis[i] && (sc.o[i].shape == SH_EMPTY || sc.o[i].shape == SH_LIGHT)) {   /* dấu cho Empty và đèn; vẽ vào id-buffer để bấm chọn được */
        float o[3] = {wm[i].m[3], wm[i].m[7], wm[i].m[11]}, a[3], b[3], sx, sy, iv; int lg_ = sc.o[i].shape == SH_LIGHT; u32 oc = sc.o[i].col | 0xff000000u, c = i == sc.sel ? 0xff00e5ff : (lg_ ? oc : 0xff7d8596);
        if (!lg_) for (int k = 0; k < 3; k++) { memcpy(a, o, sizeof o); memcpy(b, o, sizeof o); a[k] -= .25f; b[k] += .25f; line3(a, b, c, 1); }
        if (project(o, &sx, &sy, &iv)) {
            int rr = (lg_ ? 5 : 3) * S;
            for (int dy = -rr; dy <= rr; dy++) for (int dx = -rr; dx <= rr; dx++) if (dx * dx + dy * dy <= rr * rr) {
                int px = (int)sx + dx, py = (int)sy + dy; if (px < x0 || px >= x1 || py < y0 || py >= y1) continue;
                if (lg_) fb[(size_t)py * W + px] = (dx * dx + dy * dy <= rr * rr / 3) ? 0xffffffff : oc; ib[(size_t)py * W + px] = i;
            }
            if (lg_) for (int k = 0; k < 8; k++) { float an = k * 0.785398f; dline(sx + cosf(an) * (rr + 2), sy + sinf(an) * (rr + 2), sx + cosf(an) * (rr + 2 + 3 * S), sy + sinf(an) * (rr + 2 + 3 * S), c, 1); }
        }
        if (lg_ && i == sc.sel) for (int ax = 0; ax < 3; ax++) for (int k = 0; k < 40; k++) {   /* vòng bán kính ảnh hưởng của đèn */
            float t0 = k * 6.2831853f / 40, t1 = (k + 1) * 6.2831853f / 40, rg = sc.o[i].range;
            memcpy(a, o, sizeof o); memcpy(b, o, sizeof o); a[(ax + 1) % 3] += cosf(t0) * rg; a[(ax + 2) % 3] += sinf(t0) * rg; b[(ax + 1) % 3] += cosf(t1) * rg; b[(ax + 2) % 3] += sinf(t1) * rg; line3(a, b, 0xff3c8f99, 1);
        }
    }
    if (sc.sel >= 0 && sc.sel < sc.n) {   /* viền chọn */
        int th = S > 1 ? 2 : 1;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) if (ib[(size_t)y * W + x] == sc.sel) {
            int edge = x == x0 || y == y0 || x == x1 - 1 || y == y1 - 1 || ib[(size_t)y * W + x - 1] != sc.sel || ib[(size_t)y * W + x + 1] != sc.sel || ib[(size_t)(y - 1) * W + x] != sc.sel || ib[(size_t)(y + 1) * W + x] != sc.sel;
            if (edge) for (int j = 0; j < th; j++) for (int i = 0; i < th; i++) vpix(x + i, y + j, 0xff00e5ff);
        }
    }
    em_overlay(); if (g_sec) return;
    if (g_edit_obj < 0) { gizmo_calc(); motion_path_draw(); gizmo_draw(); } else gz.valid = 0;
}
static int pick_at(int x, int y) { if (x < vp[0] || x >= vp[2] || y < vp[1] || y >= vp[3]) return -1; return ib[(size_t)y * W + x]; }
static void view_reset(void) {
    if (mode2d) { t_c2x = t_c2y = 0; t_z2d = 1; } else { t_yaw = .7f; t_pit = .45f; t_dist = 9; t_tx = 0; t_ty = .5f; t_tz = 0; }
    orb_vy = orb_vp = 0; cam_rate = 7.5f; cam_commit();
}
static void fit(void) { view_reset(); }
static void view_frame_sel(void) {
    if (sc.sel < 0) return; world_all(); float x = wm[sc.sel].m[3], y = wm[sc.sel].m[7], z = wm[sc.sel].m[11];
    if (mode2d) { t_c2x = x; t_c2y = y; } else { t_tx = x; t_ty = y; t_tz = z; }
    cam_rate = 8.f; cam_commit();
}

/* ================= hộp thoại "Create project" (mẫu 3D-LPEP / 2D-ONPN) ================= */
/* Vẽ theo toạ độ logic 1920x1080 (như thiết kế), tự co giãn vào khung fb. */
typedef struct { float x, y, w, h; } Rc;
#define N_TPL 2
static const char *TPN[N_TPL] = {"3D-LPEP", "2D-ONPN"};
static const int RESV[4] = {7680, 3840, 1920, 1280}, ARW[4] = {9, 16, 1, 4}, ARH[4] = {16, 9, 1, 3};
static const char *RESN[4] = {"7680 x 4320  8K", "3840 x 2160  4K", "1920 x 1080  FHD", "1280 x 720  HD"};
static const char *ARN[4] = {"9:16", "16:9", "1:1", "4:3"}, *FPSN[5] = {"240FPS", "120FPS", "60FPS", "30FPS", "24FPS"};
static const int FPSV[5] = {240, 120, 60, 30, 24};
#define MAXPIX 8294400   /* trần diện tích canvas (= 4K); 8K tự thu về 4K để không cạn RAM do hoàn tác */
static struct { int open, tpl, res, ar, fps, focus, nlen, slen, ok; char name[40], search[24], dir[440], hint[96]; } dlg;
static const Rc R_DLG = {175, 140, 1593, 838}, R_NAME = {210, 237, 1522, 100}, R_LEFT = {212, 384, 390, 458},
    R_SEARCH = {225, 394, 360, 54}, R_RIGHT = {616, 384, 1118, 458}, R_CARD = {628, 398, 280, 424},
    R_TAB3 = {937, 399, 372, 72}, R_TAB2 = {1329, 399, 372, 72}, R_PATH = {937, 487, 764, 70}, R_PICK = {1362, 499, 305, 48},
    R_SET = {937, 572, 764, 250}, R_RES = {950, 625, 320, 64}, R_AR = {1358, 625, 322, 64}, R_FPS = {950, 703, 320, 64},
    R_CANCEL = {1216, 875, 208, 72}, R_CREATE = {1439, 871, 294, 74};
static float dk = 1, dox, doy;
static void pick_folder(void); static void pick_fbx(void); static void pick_zip(void); static char pending_import[560];
static void dmap(void) { dk = fminf(W / 1920.f, H / 1080.f); dox = (W - 1920 * dk) / 2; doy = (H - 1080 * dk) / 2; }
static int X(float v) { return (int)(dox + v * dk + .5f); }
static int Y(float v) { return (int)(doy + v * dk + .5f); }
static int Z(float v) { return v <= 0 ? 0 : (int)fmaxf(1, v * dk + .5f); }
static void fbrr(int x, int y, int w, int h, int r, u32 c) {   /* hình chữ nhật bo góc, khử răng cưa */
    if (w <= 0 || h <= 0) return; if (r > h / 2) r = h / 2; if (r > w / 2) r = w / 2;
    for (int j = 0; j < h; j++) {
        float in[4], mxin = 0;
        for (int k = 0; k < 4; k++) {
            float yy = j + (k + .5f) / 4, dy = yy < r ? r - yy : (yy > h - r ? yy - (h - r) : 0);
            in[k] = dy > 0 ? r - sqrtf(fmaxf((float)r * r - dy * dy, 0)) : 0; if (in[k] > mxin) mxin = in[k];
        }
        int span = (int)ceilf(mxin);
        for (int i = 0; i <= span && i <= w - 1 - i; i++) {
            float cov = 0; for (int k = 0; k < 4; k++) { float v = (i + 1) - in[k]; cov += v < 0 ? 0 : (v > 1 ? 1 : v); } cov /= 4;
            fbpx(x + i, y + j, c, cov); if (w - 1 - i != i) fbpx(x + w - 1 - i, y + j, c, cov);
        }
        if (w - 2 * (span + 1) > 0) fbrect(x + span + 1, y + j, w - 2 * (span + 1), 1, c);
    }
}
static void dbox(Rc a, float rad, float b, u32 bc, u32 ic) {
    int x = X(a.x), y = Y(a.y), w = Z(a.w), h = Z(a.h), r = Z(rad), bb = Z(b);
    fbrr(x, y, w, h, r, bc); if (bb) fbrr(x + bb, y + bb, w - 2 * bb, h - 2 * bb, r > bb ? r - bb : 0, ic);
}
static void drect(Rc a, u32 c) { fbrect(X(a.x), Y(a.y), Z(a.w), Z(a.h), c); }
static float dsf(float lh) { return dk * lh / 7; }
static void dtext(float x, float y, float lh, const char *t, u32 c) { fbtextf(X(x), Y(y), t, dsf(lh), c); }
static void dtextw(float x, float y, float lh, float maxw, const char *t, u32 c) {   /* tự thu nhỏ cho vừa bề ngang */
    float f = dsf(lh); int mw = Z(maxw); while (f > 1 && textwf(t, f) > mw) f *= .93f; fbtextf(X(x), Y(y), t, f, c);
}
static void dctext(Rc a, float lh, const char *t, u32 c) {   /* căn giữa, tự nhỏ lại cho vừa */
    float f = dsf(lh); int w = Z(a.w); while (f > 1 && textwf(t, f) > w - 8) f *= .93f;
    fbtextf(X(a.x) + (w - textwf(t, f)) / 2, Y(a.y) + (Z(a.h) - (int)(7 * f)) / 2, t, f, c);
}
static void fbline(int x0, int y0, int x1, int y1, int t, u32 c) {
    int n = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0); if (!n) n = 1;
    for (int i = 0; i <= n; i++) fbrect(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, t, t, c);
}
static void dim(void) {
    for (size_t i = 0; i < (size_t)W * H; i++) { u32 c = fb[i]; fb[i] = 0xff000000u | (((c >> 16 & 255) * 35 / 100) << 16) | (((c >> 8 & 255) * 35 / 100) << 8) | ((c & 255) * 35 / 100); }
}
/* kích thước canvas theo mẫu; trả 1 nếu bị thu nhỏ vì quá trần */
static int dlg_size(int *w, int *h) {
    if (!dlg.tpl) { *w = 1280; *h = 720; return 0; }
    int L = RESV[dlg.res], a = ARW[dlg.ar], b = ARH[dlg.ar], cw, ch, cap = 0;
    if (a >= b) { cw = L; ch = L * b / a; } else { ch = L; cw = L * a / b; }
    if ((long)cw * ch > MAXPIX) { float k = sqrtf((float)MAXPIX / ((float)cw * ch)); cw = (int)(cw * k); ch = (int)(ch * k); cap = 1; }
    *w = cw < 1 ? 1 : cw; *h = ch < 1 ? 1 : ch; return cap;
}
static int file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (f) fclose(f); return f != NULL; }
static void mkdirs(const char *p) {
    char t[512]; snprintf(t, sizeof t, "%s", p);
    for (char *c = t + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(t, 0755); *c = '/'; }
    mkdir(t, 0755);
}
static void dlg_check(void) {
    char p[700]; dlg.ok = 0;
    if (!dlg.nlen) { snprintf(dlg.hint, sizeof dlg.hint, "Enter a project name."); return; }
    snprintf(p, sizeof p, "%s/%s.gkproj", dlg.dir, dlg.name);
    if (file_exists(p)) snprintf(dlg.hint, sizeof dlg.hint, "A project with this name already exists.");
    else { dlg.ok = 1; snprintf(dlg.hint, sizeof dlg.hint, "The name is unique - you can go ahead and create it."); }
}
static void dlg_open(void) {
    dlg.open = 1; dlg.focus = 0; dlg.nlen = dlg.slen = 0; dlg.name[0] = dlg.search[0] = 0;
    if (!dlg.dir[0]) { const char *h = getenv("HOME"); snprintf(dlg.dir, sizeof dlg.dir, "%s/GK KeyFL", h ? h : "."); }
    dlg_check();
}
static int dlg_create(void) {
    char meta[160], path[500]; int w, h, cap; dlg_check(); if (!dlg.ok) return 0;
    cap = dlg_size(&w, &h); mkdirs(dlg.dir);
    snprintf(path, sizeof path, "%s/%s.gkproj", dlg.dir, dlg.name);
    doc_new(1, 1);   /* cảnh nằm trong chunk SCEN; LAYR chỉ là chỗ giữ cho định dạng cũ */
    if (dlg.tpl) snprintf(meta, sizeof meta, "template=2D-ONPN\nratio=%s\nfps=%d\nresolution=%s\n", ARN[dlg.ar], FPSV[dlg.fps], RESN[dlg.res]);
    else snprintf(meta, sizeof meta, "template=3D-LPEP\n");
    ext_set("TMPL", meta);   /* chunk riêng: lưu lại mẫu + thông số, các bản cũ vẫn giữ nguyên */
    mode2d = dlg.tpl; default_scene(); anim_fps_from_tmpl(); fit(); scene_to_ext();
    if (!doc_save(path, key4)) { dlg.ok = 0; snprintf(dlg.hint, sizeof dlg.hint, "Cannot write %.60s", path); return 0; }
    snprintf(cur_path, sizeof cur_path, "%s", path); dlg.open = 0; fit();
    set_msg(cap ? "CREATED %dX%d (CAPPED)" : "CREATED %dX%d", w, h); return 1;
}
static int tpl_match(int i) {
    const char *a = TPN[i], *q = dlg.search; if (!*q) return 1;
    for (; *a; a++) { const char *x = a, *y = q; while (*x && *y && tolower((u8)*x) == tolower((u8)*y)) { x++; y++; } if (!*y) return 1; }
    return 0;
}
static Rc row_rc(int r) { return (Rc){225, 462 + r * 68, 360, 60}; }
static void dlg_text(const char *s) {
    for (; *s; s++) {
        u8 c = (u8)*s; if (c < 32 || c == 127 || (c > 126 && !font_ok)) continue;
        if (dlg.focus == 0) { if (strchr("\\/:*?\"<>|", c) || dlg.nlen >= 30) continue; dlg.name[dlg.nlen++] = (char)c; dlg.name[dlg.nlen] = 0; }
        else if (dlg.slen < 20) { dlg.search[dlg.slen++] = (char)c; dlg.search[dlg.slen] = 0; }
    }
    dlg_check();
}
enum { K_BACK, K_ENTER, K_ESC, K_TAB };
static void dlg_special(int k) {
    if (k == K_BACK) { if (dlg.focus == 0 && dlg.nlen) { do dlg.nlen--; while (dlg.nlen && (dlg.name[dlg.nlen] & 0xC0) == 0x80); dlg.name[dlg.nlen] = 0; }
        else if (dlg.focus == 1 && dlg.slen) { do dlg.slen--; while (dlg.slen && (dlg.search[dlg.slen] & 0xC0) == 0x80); dlg.search[dlg.slen] = 0; }
        dlg_check(); }
    else if (k == K_ENTER) dlg_create();
    else if (k == K_ESC) dlg.open = 0;
    else if (k == K_TAB) dlg.focus ^= 1;
}
static int dh(Rc a, float x, float y) { return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h; }
static void dlg_press(int px, int py) {
    dmap(); float x = (px - dox) / dk, y = (py - doy) / dk;
    for (int i = 0, r = 0; i < N_TPL; i++) if (tpl_match(i)) { if (dh(row_rc(r), x, y)) dlg.tpl = i; r++; }
    if (dh(R_NAME, x, y)) dlg.focus = 0;
    else if (dh(R_SEARCH, x, y)) dlg.focus = 1;
    else if (dh(R_TAB3, x, y)) dlg.tpl = 0;
    else if (dh(R_TAB2, x, y)) dlg.tpl = 1;
    else if (dh(R_PICK, x, y)) pick_folder();
    else if (dlg.tpl && dh(R_RES, x, y)) dlg.res = (dlg.res + 1) % 4;
    else if (dlg.tpl && dh(R_AR, x, y)) dlg.ar = (dlg.ar + 1) % 4;
    else if (dlg.tpl && dh(R_FPS, x, y)) dlg.fps = (dlg.fps + 1) % 5;
    else if (dh(R_CANCEL, x, y)) dlg.open = 0;
    else if (dh(R_CREATE, x, y)) dlg_create();
}
static void dlg_draw(void) {   /* giao diện tối, cùng bảng màu với editor */
    const u32 WH = 0xffffffffu, PNL = 0xff161a22, EDG = 0xff2a303c, FLD = 0xff1d222c, SUB = 0xff12161d, TXT = 0xffe8ebf1, DIM = 0xff8f98ab, ACC = 0xff22d3dd, ACD = 0xff0f6f78, SEL = 0xff113c43, BTN = 0xff222833, RED = 0xffff6b6b;
    char b[160]; int w, h;
    dmap(); dim(); { float sc_ = .94f + .06f * smoothstep1(dlg_a); dk *= sc_; dox = (W - 1920 * dk) / 2; doy = (H - 1080 * dk) / 2; }
    dbox(R_DLG, 28, 2, EDG, PNL);
    dtext(206, 158, 46, "Create project", TXT);
    dbox(R_NAME, 28, dlg.focus == 0 ? 3 : 2, dlg.focus == 0 ? ACC : EDG, FLD);
    dctext(R_NAME, 40, dlg.nlen ? dlg.name : "Name project", dlg.nlen ? TXT : DIM);
    dtext(220, 354, 24, dlg.hint, dlg.ok ? DIM : RED);
    if (dlg.ok) {
        int d = Z(26), cx = X(220) + textwf(dlg.hint, dsf(24)) + Z(14), cy = Y(348), t = d / 9 > 1 ? d / 9 : 1;
        fbrr(cx, cy, d, d, d / 2, 0xff2ecc71);
        fbline(cx + d * 25 / 100, cy + d / 2, cx + d * 43 / 100, cy + d * 72 / 100, t, WH); fbline(cx + d * 43 / 100, cy + d * 72 / 100, cx + d * 78 / 100, cy + d * 30 / 100, t, WH);
    }
    /* trái: tìm mẫu */
    dbox(R_LEFT, 18, 2, EDG, SUB);
    dbox(R_SEARCH, 27, dlg.focus == 1 ? 3 : 2, dlg.focus == 1 ? ACC : EDG, FLD);
    dctext(R_SEARCH, 28, dlg.slen ? dlg.search : "Search templates", dlg.slen ? TXT : DIM);
    int rows = 0;
    for (int i = 0; i < N_TPL; i++) if (tpl_match(i)) {
        dbox(row_rc(rows), 14, 2, dlg.tpl == i ? ACC : EDG, dlg.tpl == i ? SEL : FLD); dctext(row_rc(rows), 30, TPN[i], dlg.tpl == i ? WH : TXT); rows++;
    }
    if (!rows) dtext(228, 466, 20, "No matching template", DIM);
    /* phải */
    dbox(R_RIGHT, 18, 2, EDG, SUB);
    dbox(R_CARD, 14, 2, EDG, FLD);
    dbox((Rc){640, 405, 78, 78}, 16, 0, 0xff6a35ff, 0xff6a35ff); dctext((Rc){640, 405, 78, 78}, 36, "GK", WH);
    dtextw(724, 425, 44, 170, "KLM1", TXT); dtextw(648, 500, 40, 240, "GitHub", TXT); dtextw(648, 548, 28, 240, "description", DIM); dtext(640, 797, 18, "see all", ACC);
    dbox(R_TAB3, 30, 2, dlg.tpl == 0 ? ACC : EDG, dlg.tpl == 0 ? SEL : FLD); dctext(R_TAB3, 38, "3D-LPEP", dlg.tpl == 0 ? WH : TXT);
    dbox(R_TAB2, 30, 2, dlg.tpl == 1 ? ACC : EDG, dlg.tpl == 1 ? SEL : FLD); dctext(R_TAB2, 38, "2D-ONPN", dlg.tpl == 1 ? WH : TXT);
    dbox(R_PATH, 28, 2, EDG, FLD);
    { float f = dsf(26); int avail = Z(R_PICK.x - R_PATH.x - 40), skip = 0; char b2[460]; const char *t = dlg.dir;
      for (;;) { if (skip) snprintf(b2, sizeof b2, "...%s", t + skip); else snprintf(b2, sizeof b2, "%s", t);
          if (textwf(b2, f) <= avail || !t[skip]) break; skip++; while ((t[skip] & 0xC0) == 0x80) skip++; }
      fbtextf(X(955), Y(R_PATH.y + 20), b2, f, TXT); }
    dbox(R_PICK, 14, 2, EDG, BTN); dctext(R_PICK, 22, "Select save location", TXT);
    dbox(R_SET, 18, 2, EDG, FLD);
    dtext(956, 579, 30, TPN[dlg.tpl], ACC); drect((Rc){941, 616, 756, 2}, EDG);
    if (!dlg.tpl) dtext(948, 636, 24, "You can create it right now.", DIM);
    else {
        dbox(R_RES, 14, 2, EDG, BTN); dctext(R_RES, 26, RESN[dlg.res], TXT);
        dbox(R_AR, 14, 2, EDG, BTN); dctext(R_AR, 30, ARN[dlg.ar], TXT);
        dbox(R_FPS, 14, 2, EDG, BTN); dctext(R_FPS, 30, FPSN[dlg.fps], TXT);
        int cap = dlg_size(&w, &h); snprintf(b, sizeof b, "Canvas %d x %d%s", w, h, cap ? " (capped at 4K area)" : "");
        dtext(950, 788, 22, b, cap ? RED : DIM);
    }
    dbox(R_CANCEL, 28, 2, EDG, BTN); dctext(R_CANCEL, 34, "Cancel", TXT);
    dbox(R_CREATE, 28, dlg.ok ? 0 : 2, dlg.ok ? ACD : EDG, dlg.ok ? ACD : FLD); dctext(R_CREATE, 34, "Create project", dlg.ok ? WH : DIM);
    dmap();   /* trả hệ toạ độ về cỡ chuẩn cho xử lý chuột */
}

/* ================= bố cục làm việc =================
 * menu | toolbar | Hierarchy | khung nhìn cảnh | Inspector | bảng dưới (Console, KeyFLame, Task manager, Asset) | trạng thái */
static const char *MN[7] = {"File", "Edit", "Tool", "Win", "Run", "Plugin", "Help"};
typedef struct { const char *l; int id; const char *sc; } MI;
static int menu_open = -1, btab_dummy_ = 0, nassets, frame_n; static char assets[48][64]; static Btn ddb[24]; static int ddn;
static int plg_count(void); static void plg_label(int i, char *b, int n);
static int menu_get(int m, const MI **it) {
    static const MI FILE_[] = {{"New project", B_NEW, "Ctrl+N"}, {"Open", B_OPEN, "Ctrl+O"}, {"Save", B_SAVE, "Ctrl+S"}, {"Export PNG", B_PNG, "Ctrl+E"}, {"Import FBX...", B_IMPORT, ""}, {"Import ZIP...", B_IMPZIP, ""}, {"Export animation (PNGs)", B_ANIM, ""}, {"Export video (MP4)", B_VIDEO, ""}};
    static const MI EDIT0[] = {{"Undo", B_UNDO, "Ctrl+Z"}, {"Redo", B_REDO, "Ctrl+Y"}, {"Duplicate", B_DUP, "Ctrl+D"}, {"Delete", B_DELO, "Del"}};
    static const MI TOOL_[] = {{"Move", B_TOOL, "W"}, {"Rotate", B_TOOL + 1, "E"}, {"Scale", B_TOOL + 2, "R"}, {"Edit mode", B_EDIT, "Tab"}, {"Shading", B_SHADE, "Z"}, {"Camera view", B_CAMV, "C"}, {"Split view", B_SPLIT, "V"}};
    static const MI WIN_[] = {{"Frame selected", B_FRAME, "F"}, {"Reset view", B_RESETV, "0"}, {"Render: CPU/GPU/Path", B_RENDER, "P"}, {"Denoise path trace", B_DENOISE, "N"}};
    static const MI RUN_[] = {{"Play / Stop", B_RUNP, "F5"}, {"Reload plugins", B_PLGRL, ""}}, HLP_[] = {{"What's new", B_WHATS, ""}, {"About", B_ABOUT, ""}};
    static MI dyn[24]; static char lab[24][24];
    if (m == 1 || m == 7) {
        int n = 0; if (m == 1) for (; n < 4; n++) dyn[n] = EDIT0[n];
        for (int i = 0; i < allowed_n() && n < 24; i++) { snprintf(lab[n], 24, "%s%s", m == 1 ? "Add " : "", SHN[allowed_at(i)]); dyn[n] = (MI){lab[n], B_ADD + allowed_at(i), ""}; n++; }
        if (!mode2d) for (int k = 0; k < 2 && n < 24; k++) { snprintf(lab[n], 24, "%s%s", m == 1 ? "Add " : "", k ? "Torus" : "Cone"); dyn[n] = (MI){lab[n], B_CONE + k, ""}; n++; }
        if (!mode2d) for (int k = 0; k < 2 && n < 24; k++) { snprintf(lab[n], 24, "%s%s", m == 1 ? "Add " : "", k ? "Water" : "Terrain"); dyn[n] = (MI){lab[n], k ? B_WATERADD : B_TERR, ""}; n++; }
        if (!mode2d) for (int k = 0; k < 3 && n < 24; k++) { snprintf(lab[n], 24, "%s%s", m == 1 ? "Add " : "", k == 2 ? "Rocks" : k ? "Grass" : "Trees"); dyn[n] = (MI){lab[n], k == 2 ? B_ROCKS : k ? B_GRASS : B_TREES, ""}; n++; }
        *it = dyn; return n;
    }
    switch (m) { case 0: *it = FILE_; return 8; case 2: *it = TOOL_; return 7; case 3: *it = WIN_; return 4; case 4: *it = RUN_; return 2;
        case 5: { static MI pd[16]; static char pl[16][40]; int n = 0; pd[n++] = (MI){"Reload plugins", B_PLGRL, ""}; for (int i = 0; i < plg_count() && n < 16; i++) { plg_label(i, pl[n], 40); pd[n] = (MI){pl[n], B_PLG0 + i, ""}; n++; } if (n == 1) pd[n++] = (MI){"(none: run make plugins)", B_SOON, ""}; *it = pd; return n; } default: *it = HLP_; return 2; }
}
static void proj_dir(char *o, size_t n) { snprintf(o, n, "%s", cur_path); char *sl = strrchr(o, '/'); if (sl) *sl = 0; else snprintf(o, n, "."); }
static int has_ext(const char *nme, const char *ext) { size_t a = strlen(nme), b = strlen(ext); if (a < b) return 0; for (size_t i = 0; i < b; i++) if (tolower((unsigned char)nme[a - b + i]) != tolower((unsigned char)ext[i])) return 0; return 1; }
static void scan_assets(void) {   /* liệt kê .gkproj / .png trong thư mục project */
    char dir[440]; proj_dir(dir, sizeof dir); nassets = 0; DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && nassets < 48) {
        size_t l = strlen(e->d_name);
        if (l > 4 && (has_ext(e->d_name, ".gkproj") || has_ext(e->d_name, ".png") || has_ext(e->d_name, ".fbx") || has_ext(e->d_name, ".zip"))) snprintf(assets[nassets++], 64, "%.63s", e->d_name);
    }
    closedir(d); qsort(assets, nassets, 64, (int (*)(const void *, const void *))strcmp);
}
static void clip_text(char *o, size_t n, const char *s_, int maxw) {
    snprintf(o, n, "%s", s_);
    while (o[0] && text_w(o, S) > maxw) { size_t l = strlen(o); do l--; while (l && (o[l] & 0xC0) == 0x80); o[l] = 0; }
}
static void clip_ell(char *o, size_t n, const char *s_, int maxw) {   /* như clip_text nhưng thêm ".." khi bị cắt */
    snprintf(o, n, "%s", s_); if (text_w(o, S) <= maxw) return; size_t l = strlen(o);
    while (l > 1) { do l--; while (l && (o[l] & 0xC0) == 0x80); o[l] = 0; char tmp[200]; snprintf(tmp, sizeof tmp, "%s..", o); if (text_w(tmp, S) <= maxw) { snprintf(o, n, "%s", tmp); return; } }
}
static void txt(int x, int y, const char *s_, u32 c) { fbtext(x, y, s_, S, c); }
static void fbgrad(int x, int y, int w, int h, u32 c1, u32 c2) {
    for (int j = 0; j < h; j++) { float t = h > 1 ? j / (float)(h - 1) : 0; int r = (int)((c1 >> 16 & 255) + ((int)(c2 >> 16 & 255) - (int)(c1 >> 16 & 255)) * t), g = (int)((c1 >> 8 & 255) + ((int)(c2 >> 8 & 255) - (int)(c1 >> 8 & 255)) * t), b = (int)((c1 & 255) + ((int)(c2 & 255) - (int)(c1 & 255)) * t);
        fbrect(x, y + j, w, 1, 0xff000000u | r << 16 | g << 8 | b); }
}
static void fill_tri(int ax, int ay, int bx, int by, int cx, int cy, u32 c) {
    int x0 = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx), x1 = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx), y0 = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy), y1 = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
    float area = (float)((bx - ax) * (cy - ay) - (cx - ax) * (by - ay)); if (area == 0) return;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float w0 = ((bx - x) * (cy - y) - (cx - x) * (by - y)) / area, w1 = ((cx - x) * (ay - y) - (ax - x) * (cy - y)) / area, w2 = 1 - w0 - w1;
        if (w0 >= -.02f && w1 >= -.02f && w2 >= -.02f) fbrect(x, y, 1, 1, c);
    }
}
enum { I_MOVE, I_ROT, I_SCALE, I_UNDO, I_REDO, I_FRAME, I_RESET, I_PLAY, I_PAUSE, I_STOP, I_KEY };
static void arc_icon(int cx, int cy, int r, int a0, int a1, int t, u32 c) { for (int a = a0; a <= a1; a += 10) fbrect(cx + (int)(r * cosf(a * 0.0174533f)), cy + (int)(r * sinf(a * 0.0174533f)), t, t, c); }
static void icon(int k, int cx, int cy, int r, u32 c) {   /* biểu tượng vẽ bằng nét, kích thước theo r */
    int t = S > 1 ? 2 : 1, h = r / 2 + 1;
    switch (k) {
    case I_MOVE: fbline(cx - r, cy, cx + r, cy, t, c); fbline(cx, cy - r, cx, cy + r, t, c);
        fill_tri(cx + r + 1, cy, cx + r - h, cy - h, cx + r - h, cy + h, c); fill_tri(cx - r - 1, cy, cx - r + h, cy - h, cx - r + h, cy + h, c);
        fill_tri(cx, cy - r - 1, cx - h, cy - r + h, cx + h, cy - r + h, c); fill_tri(cx, cy + r + 1, cx - h, cy + r - h, cx + h, cy + r - h, c); break;
    case I_ROT: arc_icon(cx, cy, r, 80, 350, t, c); { float px = cx + r * cosf(80 * 0.0174533f), py = cy + r * sinf(80 * 0.0174533f);
        fill_tri((int)(px + h * sinf(80 * 0.0174533f) * 1.4f), (int)(py - h * cosf(80 * 0.0174533f) * 1.4f), (int)(px + h * cosf(80 * 0.0174533f)), (int)(py + h * sinf(80 * 0.0174533f)), (int)(px - h * cosf(80 * 0.0174533f)), (int)(py - h * sinf(80 * 0.0174533f)), c); } break;
    case I_SCALE: fbrect(cx - r, cy - r, 2 * r, t, c); fbrect(cx - r, cy + r - t, 2 * r, t, c); fbrect(cx - r, cy - r, t, 2 * r, c); fbrect(cx + r - t, cy - r, t, 2 * r, c);
        fbline(cx - r / 2, cy + r / 2, cx + r, cy - r, t, c); fbrect(cx + r - 2 * t, cy - r, 3 * t, 3 * t, c); break;
    case I_UNDO: case I_REDO: { int fl = k == I_UNDO ? 1 : -1; for (int a = 200; a <= 380; a += 10) fbrect(cx + fl * (int)(r * cosf(a * 0.0174533f)), cy + (int)(r * sinf(a * 0.0174533f)) + r / 3, t, t, c);
        int px = cx + fl * (int)(r * cosf(200 * 0.0174533f)), py = cy + (int)(r * sinf(200 * 0.0174533f)) + r / 3; fill_tri(px - h, py, px + h, py, px, py + h + 2, c); } break;
    case I_FRAME: { int l = r / 2 + 1; for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) { fbrect(cx + sx * r - (sx > 0 ? l : 0), cy + sy * r - (sy > 0 ? t : 0), l, t, c); fbrect(cx + sx * r - (sx > 0 ? t : 0), cy + sy * r - (sy > 0 ? l : 0), t, l, c); }
        fbrect(cx - t, cy - t, 2 * t, 2 * t, c); } break;
    case I_RESET: arc_icon(cx, cy, r, 0, 350, t, c); fbrect(cx - t, cy - t, 2 * t, 2 * t, c); break;
    case I_PLAY: fill_tri(cx - r / 2, cy - r, cx - r / 2, cy + r, cx + r, cy, c); break;
    case I_PAUSE: fbrect(cx - r / 2 - t, cy - r, r / 2 + t, 2 * r, c); fbrect(cx + 1, cy - r, r / 2 + t, 2 * r, c); break;
    case I_STOP: fbrect(cx - r + 1, cy - r + 1, 2 * r - 2, 2 * r - 2, c); break;
    case I_KEY: for (int dy = -r; dy <= r; dy++) { int w = r - abs(dy); fbrect(cx - w, cy + dy, 2 * w + 1, 1, c); } break;
    }
}
static void ui_btn_i(int id, int x, int y, int w, int h, const char *label, int ik, int active) {
    ui_btn(id, x, y, w, h, NULL, active); int r = 3 * S + S / 2; icon(ik, x + 6 * S + r, y + h / 2, r, 0xffeef0f4);
    if (label) { int fw0 = g_fw; g_fw = 0; fbtext(x + 6 * S + 2 * r + 4 * S, y + (h - 7 * S) / 2, label, S, 0xffeef0f4); g_fw = fw0; }
}
static void shadow_rect(int x, int y, int w, int h) {   /* bóng mờ phía dưới menu thả xuống */
    int sp = 6 * S;
    for (int d = sp; d > 0; d--) {
        float a = 0.07f * (1 - (d - 1) / (float)sp); int rx = x - d + S, ry = y - d + 2 * S, rw = w + 2 * d, rh = h + 2 * d;
        for (int i = 0; i < rw; i++) { fbpx(rx + i, ry, 0, a); fbpx(rx + i, ry + rh - 1, 0, a); }
        for (int j = 1; j < rh - 1; j++) { fbpx(rx, ry + j, 0, a); fbpx(rx + rw - 1, ry + j, 0, a); }
    }
}
static void head(int x, int y, int w, const char *t) {
    fbgrad(x, y, w, 12 * S, 0xff262c38, 0xff1a1e27); fbrect(x, y, 2 * S, 12 * S, C_ACC); txt(x + 5 * S, y + 2 * S + S / 2, t, C_DIM);
}
/* ---- trạng thái nhập: ô số trong Inspector, tên đối tượng, gizmo, camera ---- */
static int fld_edit = -1, fld_drag = -1, fld_x0, fld_moved, giz_axis = -1, giz_lx, giz_ly, cam_drag, cam_lx, cam_ly, g_shift, flen;
static float fld_v0; static char fbuf[32]; static double g_wheel = -1e9;
static float *fld_ptr(int i) {   /* 0-8: Transform; 10-11: đèn; 12-13: vật liệu */
    if (sc.sel < 0 || sc.sel >= sc.n || i < 0 || i > 19 || i == 9) return NULL; Obj *o = &sc.o[sc.sel];
    if (mode2d && i == 18) return &o->alpha; if (mode2d && i == 19) return &o->grad;
    if (i == 17) return &o->metal; if (i == 18) return &o->bounce; if (i == 19) return &o->mass;
    if (i >= 14) return &o->aoff[i - 14];
    if (i >= 10) return i == 10 ? &o->inten : i == 11 ? &o->range : i == 12 ? &o->spec : &o->emit;
    return i < 3 ? &o->p[i] : i < 6 ? &o->r[i - 3] : &o->s[i - 6];
}
static const float FSTEP[3] = {0.02f, 0.5f, 0.01f};
static float fld_step(int i) { if (i == 17 || i == 18) return 0.005f; if (i == 19) return mode2d ? 0.005f : 0.05f; if (i >= 14) return 0.05f; return i < 9 ? FSTEP[i / 3] : i == 10 ? 0.02f : i == 11 ? 0.1f : 0.005f; }
static void fld_clamp(int i) { float *p = fld_ptr(i); if (!p || i < 10 || (i >= 14 && i < 17)) return; float lo = 0, hi = 1; if (i == 19 && !mode2d) { lo = .05f; hi = 500; } if (i == 10) hi = 5; else if (i == 11) { lo = 0.5f; hi = 60; } if (*p < lo) *p = lo; if (*p > hi) *p = hi; }
static void scene_text(const char *s_) {
    for (; *s_; s_++) {
        unsigned char c = (unsigned char)*s_;
        if (fld_edit == 9) { if (c < 32 || c == 127 || c == '|' || (c > 126 && !font_ok) || flen >= 28) continue; }
        else if (!strchr("0123456789.-", c) || flen >= 12) continue;
        fbuf[flen++] = (char)c; fbuf[flen] = 0;
    }
}
enum { K_BACK2, K_ENTER2, K_ESC2 };
static void scene_special(int k) {
    if (fld_edit < 0) return;
    if (k == K_BACK2) { if (flen) { do flen--; while (flen && (fbuf[flen] & 0xC0) == 0x80); fbuf[flen] = 0; } return; }
    if (k == K_ENTER2 && sc.sel >= 0 && sc.sel < sc.n) {
        if (fld_edit == 9) { if (flen) { sc_push(); snprintf(sc.o[sc.sel].name, sizeof sc.o[sc.sel].name, "%s", fbuf); } }
        else { float *p = fld_ptr(fld_edit); if (p && flen) { sc_push(); *p = (float)atof(fbuf); fld_clamp(fld_edit); } }
    }
    fld_edit = -1;
}
static int depth_of(int i) { int d = 0; while (sc.o[i].parent >= 0 && sc.o[i].parent < i && d < 6) { i = sc.o[i].parent; d++; } return d; }
static int tl_x0, tl_x1, tl_ry, tl_rows[10], tl_nr, scrub, key_drag = -1, key_moved;
static int tl_key_at(int x, int y) {   /* keyframe dưới con trỏ trên timeline, -1 nếu không có */
    if (tl_x1 <= tl_x0) return -1; int rowh = 10 * S, r = (y - (tl_ry + 10 * S)) / rowh; if (y < tl_ry + 10 * S || r < 0 || r >= tl_nr) return -1; int obj = tl_rows[r];
    for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj && abs(tl_x0 + (int)(sc.k[k].t / dur * (tl_x1 - tl_x0)) - x) < 5 * S) return k;
    return -1;
}
static void key_drag_to(int x) {   /* kéo keyframe sang thời điểm mới (hít theo khung hình), không đè lên key khác của cùng đối tượng */
    if (key_drag < 0 || key_drag >= sc.nk || tl_x1 <= tl_x0) return;
    float t = qtime((x - tl_x0) / (float)(tl_x1 - tl_x0) * dur); if (t < 0) t = 0; if (t > dur) t = dur; Key *kk = &sc.k[key_drag]; if (fabsf(t - kk->t) < 1e-5f) return;
    float h = 0.5f / fpsv; for (int k = 0; k < sc.nk; k++) if (k != key_drag && sc.k[k].obj == kk->obj && fabsf(sc.k[k].t - t) < h) return;
    if (!key_moved) { key_moved = 1; sc_push(); } kk->t = t; ptime = t; anim_apply();
}
static void scrub_at(int x, int y) {   /* đặt đầu phát theo vị trí chuột; hít vào keyframe gần nhất */
    if (tl_x1 <= tl_x0) return;
    float t = (x - tl_x0) / (float)(tl_x1 - tl_x0) * dur; int rowh = 10 * S, r = (y - (tl_ry + 10 * S)) / rowh;
    if (y >= tl_ry + 10 * S && r >= 0 && r < tl_nr) { int obj = tl_rows[r];
        for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj && abs(tl_x0 + (int)(sc.k[k].t / dur * (tl_x1 - tl_x0)) - x) < 5 * S) { t = sc.k[k].t; sc.sel = obj; } }
    ptime = qtime(t); anim_apply();
}
static int sl_drag = -1, sl_x0, sl_w;
static void slider_set(int i, int x) {
    float v = sl_w > 0 ? (x - sl_x0) / (float)sl_w : 0; if (v < 0) v = 0; if (v > 1) v = 1;
    if (i == 0) lt.yaw = v * 6.2831853f; else if (i == 1) lt.pit = 0.087f + v * 1.484f; else if (i == 2) lt.inten = v * 2.f; else if (i == 3) lt.amb = v;
}
static int hit_btn(int id, int x, int y, int w, int h) { if (!clip_rect(&x, &y, &w, &h)) return 0; if (nb < 256) btns[nb++] = (Btn){x, y, w, h, id}; return mx >= x && mx < x + w && my >= y && my < y + h; }
static void fbrr_a(int x, int y, int w, int h, int r, u32 c, float a) {   /* bo góc trong suốt, mép mịn */
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        float px = i + .5f, py = j + .5f, dx = px < r ? r - px : px > w - r ? px - (w - r) : 0, dy = py < r ? r - py : py > h - r ? py - (h - r) : 0;
        float d = (dx > 0 && dy > 0) ? sqrtf(dx * dx + dy * dy) - r : -1, cov = d < -.5f ? 1 : d > .5f ? 0 : .5f - d; if (cov > 0) fbpx(x + i, y + j, c, cov * a);
    }
}
static void round_frame(int x0, int y0, int x1, int y1, int r) {   /* bo tròn khung nhìn: phủ góc bằng màu nền + viền mảnh */
    int w = x1 - x0, h = y1 - y0;
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
        float d = sqrtf((r - i - .5f) * (r - i - .5f) + (r - j - .5f) * (r - j - .5f)), a = d - r + .5f; a = a < 0 ? 0 : a > 1 ? 1 : a;
        float b = 1.2f - fabsf(d - (r - .8f)); b = b < 0 ? 0 : b > 1 ? 1 : b; if (d > r + .5f) b = 0;
        int xs[2] = {x0 + i, x1 - 1 - i}, ys[2] = {y0 + j, y1 - 1 - j};
        for (int q = 0; q < 4; q++) { int X = xs[q & 1], Y = ys[q >> 1]; if (a > 0) fbpx(X, Y, C_BG, a); if (b > 0 && a < 1) fbpx(X, Y, C_LINE, b * .9f); }
    }
    fbrect(x0 + r, y0, w - 2 * r, 1, C_LINE); fbrect(x0 + r, y1 - 1, w - 2 * r, 1, C_LINE); fbrect(x0, y0 + r, 1, h - 2 * r, C_LINE); fbrect(x1 - 1, y0 + r, 1, h - 2 * r, C_LINE);
}
static void card(int x, int y, int w, int h) { fbrr(x, y, w, h, 5 * S, C_LINE); fbrr(x + 1, y + 1, w - 2, h - 2, 5 * S - 1, C_PANEL); fbrect(x + 6 * S, y + 1, w - 12 * S, 1, 0xff212733); }
static void caps(int x, int y, const char *t, u32 c) { int fw0 = g_fw; g_fw = 0; fbtextf(x, y, t, S * 0.85f, c); g_fw = fw0; }
static int capsw(const char *t) { int fw0 = g_fw; g_fw = 0; int w = textwf(t, S * 0.85f); g_fw = fw0; return w; }
static void switch_ui(int x, int y, int on) {
    static float a_; static int last_ = -9; if (last_ != sc.sel) { last_ = sc.sel; a_ = on; }   /* đổi đối tượng thì không chạy hiệu ứng */
    int w = 14 * S, h = 8 * S; tween(&a_, on ? 1.f : 0.f, 22.f);
    fbrr(x, y, w, h, h / 2, mixc(0xff3a4252, C_ACC, a_)); fbrr(x + S + (int)((w - h) * a_ + .5f), y + S, h - 2 * S, h - 2 * S, (h - 2 * S) / 2, 0xffffffff);
}
static u32 mixc(u32 a, u32 b, float t) { int r = (int)((a >> 16 & 255) * (1 - t) + (b >> 16 & 255) * t), g = (int)((a >> 8 & 255) * (1 - t) + (b >> 8 & 255) * t), bl = (int)((a & 255) * (1 - t) + (b & 255) * t); return 0xff000000u | r << 16 | g << 8 | bl; }
static void shape_glyph(int sh, int cx, int cy, int r, u32 c) {   /* biểu tượng nhỏ theo loại đối tượng, tô bằng màu đối tượng */
    int t = S > 1 ? 2 : 1; u32 lt_ = mixc(c, 0xffffffff, .35f);
    switch (sh) {
    case SH_EMPTY: fbrect(cx - r, cy, 2 * r + 1, t, C_DIM); fbrect(cx, cy - r, t, 2 * r + 1, C_DIM); break;
    case SH_MESH: case SH_CUBE: fbrr(cx - r, cy - r, 2 * r, 2 * r, S, c); fbrect(cx - r, cy - r, 2 * r, r / 2 + 1, lt_); break;
    case SH_SPHERE: case SH_CIRCLE: fbrr(cx - r, cy - r, 2 * r, 2 * r, r, c); if (sh == SH_SPHERE) fbrr(cx - r / 2, cy - r / 2, r / 2 + 1, r / 2 + 1, r / 4 + 1, lt_); break;
    case SH_PLANE: for (int j = -r / 2; j <= r / 2; j++) fbrect(cx - r - j, cy + j, 2 * r, 1, c); break;
    case SH_CYL: fbrr(cx - r * 2 / 3, cy - r, r * 4 / 3 + 1, 2 * r, r / 2, c); fbrr(cx - r * 2 / 3, cy - r, r * 4 / 3 + 1, r / 2 + 1, r / 4 + 1, lt_); break;
    case SH_QUAD: fbrr(cx - r, cy - r, 2 * r, 2 * r, S, c); break;
    case SH_LIGHT: fbrr(cx - r / 2, cy - r / 2, r, r, r / 2, c); for (int k = 0; k < 8; k += 2) { float an = k * 0.785398f; fbrect(cx + (int)(cosf(an) * r) - t / 2, cy + (int)(sinf(an) * r) - t / 2, t, t, c); } break;
    default: fill_tri(cx, cy - r, cx - r, cy + r, cx + r, cy + r, c); break;
    }
}
static float fe_a[16], fh_a[16];
static void field_bg(int idx, int x, int y, int w, int h, int ed, int hov) {
    int k = idx & 15; float e = tween(&fe_a[k], ed ? 1.f : 0.f, 20.f), hv = tween(&fh_a[k], hov ? 1.f : 0.f, 20.f);
    fbrr(x, y, w, h, 3 * S, mixc(mixc(0xff262c38, 0xff3a4252, hv), C_ACC, e)); fbrr(x + 1, y + 1, w - 2, h - 2, 3 * S - 1, mixc(C_IN, 0xff10242a, e));
}
static void field_box(int idx, int x, int y, int w, int h, u32 axc) {
    int ed = fld_edit == idx, hov = hit_btn(B_FLD + idx, x, y, w, h);
    field_bg(idx, x, y, w, h, ed, hov);
    fbrr(x + 2 * S, y + 3 * S, 2 * S, h - 6 * S, S, axc);
    char b[32], t[32]; float *pv = fld_ptr(idx); if (ed) snprintf(b, sizeof b, "%s|", fbuf); else snprintf(b, sizeof b, "%.2f", pv ? *pv : 0);
    clip_text(t, sizeof t, b, w - 10 * S); txt(x + 7 * S, y + (h - 7 * S) / 2, t, ed ? 0xffffffff : C_TXT);
}
static void field_lbl(int idx, int x, int y, int w, int h, const char *lab) {   /* ô số có nhãn nằm trong ô */
    int ed = fld_edit == idx, hov = hit_btn(B_FLD + idx, x, y, w, h);
    field_bg(idx, x, y, w, h, ed, hov);
    txt(x + 5 * S, y + (h - 7 * S) / 2, lab, C_DIM); char b[32], t[32]; float *pv = fld_ptr(idx);
    if (ed) snprintf(b, sizeof b, "%s|", fbuf); else snprintf(b, sizeof b, "%.2f", pv ? *pv : 0);
    clip_text(t, sizeof t, b, w - text_w(lab, S) - 12 * S); txt(x + 9 * S + text_w(lab, S), y + (h - 7 * S) / 2, t, ed ? 0xffffffff : C_TXT);
}
static void selector(int idp, int idn, int x, int y, int w, int h, const char *text) {   /* ô chọn có mũi tên trái/phải */
    fbrr(x, y, w, h, 3 * S, C_IN); ui_btn(idp, x, y, 12 * S, h, "<", 0); ui_btn(idn, x + w - 12 * S, y, 12 * S, h, ">", 0);
    char t[96]; clip_text(t, sizeof t, text, w - 30 * S); txt(x + (w - text_w(t, S)) / 2, y + (h - 7 * S) / 2, t, C_TXT);
}

/* ---- widget kiểu chuyên nghiệp: tiêu đề mục có đường kẻ, ô thanh trượt, nhóm phân đoạn, biểu tượng con mắt, cặp khoá-giá trị ---- */
static void section(int x, int y, int w, const char *t) {
    caps(x, y, t, C_ACC); int tw = capsw(t); fbrect(x + tw + 6 * S, y + 3 * S, w - tw - 6 * S, 1, 0xff232a35);
}
static void field_bar(int idx, int x, int y, int w, int h, const char *lab, float lo, float hi) {   /* ô số có thanh lấp đầy theo giá trị (kéo hoặc bấm để gõ như ô số thường) */
    int ed = fld_edit == idx, hov = hit_btn(B_FLD + idx, x, y, w, h); field_bg(idx, x, y, w, h, ed, hov);
    float *pv = fld_ptr(idx), v = pv && hi > lo ? (*pv - lo) / (hi - lo) : 0; v = v < 0 ? 0 : v > 1 ? 1 : v;
    int fw_ = (int)((w - 2) * v + .5f); if (fw_ > 0 && !ed) { int r_ = 3 * S - 1; if (r_ > fw_ / 2) r_ = fw_ / 2; fbrr_a(x + 1, y + 1, fw_, h - 2, r_, C_ACC, .26f); if (fw_ > 3 * S) fbrect(x + fw_ - S + 1, y + 3 * S, S, h - 6 * S, C_ACC); }
    txt(x + 6 * S, y + (h - 7 * S) / 2, lab, C_DIM);
    char b[32], t[32]; if (ed) snprintf(b, sizeof b, "%s|", fbuf); else snprintf(b, sizeof b, "%.2f", pv ? *pv : 0);
    clip_text(t, sizeof t, b, w - text_w(lab, S) - 16 * S); txt(x + w - 6 * S - text_w(t, S), y + (h - 7 * S) / 2, t, ed ? 0xffffffff : C_TXT);
}
static void seg_box(int x, int y, int w, int h) { fbrr(x, y, w, h, 4 * S, 0xff2a303c); fbrr(x + 1, y + 1, w - 2, h - 2, 4 * S - 1, 0xff12151b); }
static void eye_icon(int x, int y, float a, u32 c) {   /* ô 9S x 6S; a > .5 = hiện (có tròng đen), ngược lại = ẩn (gạch chéo) */
    int w = 9 * S, h = 6 * S; fbrr(x, y, w, h, h / 2, c); fbrr(x + 1, y + 1, w - 2, h - 2, h / 2 > 1 ? h / 2 - 1 : 1, C_PANEL);
    if (a > .5f) fbrr(x + (w - 3 * S) / 2, y + (h - 3 * S) / 2, 3 * S, 3 * S, 3 * S / 2, c); else fbline(x + S, y + h + S / 2, x + w - S, y - S / 2, S, c);
}
static void kv(int x, int y, int w, const char *k, const char *v) {
    char t[96]; txt(x, y, k, C_DIM); clip_text(t, sizeof t, v, w - text_w(k, S) - 8 * S); txt(x + w - text_w(t, S), y, t, C_TXT);
}
static void cam_tick(void) {
    if (!g_gui) { cam_moving = 0; return; }
    float dt = g_dt; cam_moving = 0;
    if (!mode2d && cam_drag != 1 && (fabsf(orb_vy) + fabsf(orb_vp)) > .02f) {   /* quán tính sau khi thả chuột */
        if (now_ms() - cam_mv_ms > 70) orb_vy = orb_vp = 0;
        else { t_yaw += orb_vy * dt; t_pit += orb_vp * dt; if (t_pit > 1.5f) t_pit = 1.5f; if (t_pit < -1.5f) t_pit = -1.5f; float k = expf(-4.f * dt); orb_vy *= k; orb_vp *= k; cam_moving = 1; }
    } else if (cam_drag != 1) orb_vy = orb_vp = 0;
    float rz = cam_rate > 12.f ? 12.f : cam_rate;
#define CAMSTEP(cur, tgt, rate) do { float d_ = (tgt) - (cur); if (fabsf(d_) > 1e-4f * (1.f + fabsf(tgt))) { (cur) += d_ * (1.f - expf(-(rate) * dt)); cam_moving = 1; } else (cur) = (tgt); } while (0)
    CAMSTEP(cyaw, t_yaw, cam_rate); CAMSTEP(cpit, t_pit, cam_rate); CAMSTEP(cdist, t_dist, rz); CAMSTEP(ctx_, t_tx, cam_rate); CAMSTEP(cty_, t_ty, cam_rate); CAMSTEP(ctz_, t_tz, cam_rate);
    CAMSTEP(c2x, t_c2x, cam_rate); CAMSTEP(c2y, t_c2y, cam_rate); CAMSTEP(z2d, t_z2d, rz);
#undef CAMSTEP
    if (cam_moving) g_busy = 1;
}
#include "gk_ui16.h"
static unsigned fly_keys;
#include "gk_plugin.h"
static const char *tip_text(int id) {
    if (id >= B_TOOL && id < B_TOOL + 3) { static const char *T[3] = {"Move  (W)", "Rotate  (E)  -  hold Ctrl to snap 15 deg", "Scale  (R)  -  hold Ctrl to snap 0.1"}; return T[id - B_TOOL]; }
    switch (id) {
        case B_UNDO: return "Undo  (Ctrl+Z)"; case B_REDO: return "Redo  (Ctrl+Y)"; case B_FRAME: return "Frame selected  (F)"; case B_RESETV: return "Reset view  (0)";
        case B_PLAY: return "Play / pause  (Space)"; case B_STOP: return "Stop and go to start"; case B_KEY: return "Add keyframe at playhead  (K)"; case B_DKEY: return "Delete keyframe at playhead";
        case B_DURM: return "Shorter animation"; case B_DURP: return "Longer animation"; case B_INTERP: return "Interpolation: Smooth / Linear  (M)"; case B_LOOP: return "Playback: Loop / Play once / Ping-pong"; case B_SPEED: return "Playback speed: 0.25x / 0.5x / 1x / 2x"; case B_AUTO: return "Auto key: edits create keyframes at the playhead  (A)"; case B_ADDL: return "Add object"; case B_DELL: return "Delete selected object";
        case B_RULER: return "Click to scrub, drag a diamond to move a keyframe"; default: return NULL;
    }
}
/* 0.18.2: đường nhanh khi chỉ xoay/kéo camera: không vẽ lại bảng UI, chỉ vẽ lại khung 3D và chỉ tải phần đó lên màn hình */
static int g_ui_dirty = 1, ui_ok, ui_w, ui_h, ui_fast_n, ui_nb, ui_ddn, g_up_full = 1; static int *g_insp_scroll, *g_insp_max;
static void ui_vp_chips(void) {   /* nhãn nổi trên khung nhìn (tên chế độ + Playing) */
    char b[160];
    { const char *m = mode2d ? "2D  Orthographic" : "3D  Perspective"; int cw = text_w(m, S) + 14 * S;   /* nhãn nổi trên khung nhìn */
      fbrr_a(LB + 8 * S, TOP + 8 * S, cw, 12 * S, 6 * S, 0xff000000, .55f); txt(LB + 15 * S, TOP + 8 * S + 2 * S + S / 2, m, 0xffdfe5f0);
      { float pa = tween(&play_a, playing ? 1.f : 0.f, 14.f);
        if (pa > .01f) { snprintf(b, sizeof b, "Playing  %.2f s", ptime); int pw = text_w(b, S) + 22 * S, px0 = LB + 14 * S + cw; fbrr_a(px0, TOP + 8 * S, pw, 12 * S, 6 * S, 0xffb3202a, .85f * pa);
          fbrr_a(px0 + 6 * S, TOP + 8 * S + 4 * S, 4 * S, 4 * S, 2 * S, 0xffffffff, pa * (.5f + .45f * sinf((float)now_ms() * .007f)));
          txt(px0 + 13 * S, TOP + 8 * S + 2 * S + S / 2, b, mixc(0xffb3202a, 0xffffffff, pa)); } } }
}
#include "gk_phys.h"
static void ui_draw(void) {
    char b[160], t[160]; int x, y, i, r; const int G = GAP, py = TOP, ph = VB - TOP;
    const int nb0 = nb, ddn0 = ddn; nb = 0; ddn = 0; frame_n++;
    { static double last; struct timespec ts_; clock_gettime(CLOCK_MONOTONIC, &ts_); double now = ts_.tv_sec + ts_.tv_nsec * 1e-9; float dt = last > 0 ? (float)(now - last) : 0; last = now; g_dt = (dt <= 0 || dt >= 0.1f) ? 1.f / 60 : dt < .05f ? dt : .05f; if (dt > 0.1f) dt = 0.1f;
      if (playing && dur > 0) {
          ptime += dt * play_speed * play_dir;
          if (play_mode == 0) { while (ptime > dur) ptime -= dur; }
          else if (play_mode == 1) { if (ptime >= dur) { ptime = dur; playing = 0; } }
          else { if (ptime > dur) { ptime = 2 * dur - ptime; play_dir = -1; } else if (ptime < 0) { ptime = -ptime; play_dir = 1; } }
          if (ptime < 0) ptime = 0; if (ptime > dur) ptime = dur; anim_apply(); phys_tick(dt); vp_force = 1; } }
    if (g_play) plg_update(g_dt);
    g_busy = 0; cam_tick();
    if (g_gui && !g_ui_dirty && ui_ok && ui_w == W && ui_h == H && (cam_drag || cam_moving) && !playing && !g_play && !autokey && giz_axis < 0 && fld_drag < 0 && sl_drag < 0 && !scrub && !em_op && menu_open < 0 && !whats_open && !dlg.open && !pending_import[0] && ui_fast_n < 120 && !getenv("GK_NOFAST")) {
        ui_fast_n++; g_interact = 1; show_sun = btab == 4;
        { double pv = now_ms(); draw_viewport(LB, TOP, W - RB, VB); g_pf_vp += now_ms() - pv; } round_frame(LB, TOP, W - RB, VB, 5 * S); vp_hud(); ui_vp_chips();
        nb = nb0; ddn = ddn0; g_up_full = 0; if (cam_moving || cam_drag) g_busy = 1; return;
    }
    if (frame_n % 90 == 1) scan_assets();
    if (pending_import[0]) { char pth[560]; snprintf(pth, sizeof pth, "%s", pending_import); pending_import[0] = 0; vp_force = 1; import_any(pth); }
    fbrect(0, 0, W, H, C_BG);
    if (g_edit_obj >= 0 && (sc.sel != g_edit_obj || g_edit_obj >= sc.n || em_m < 0 || MNV[em_m] < 1)) em_exit();
    if (g_camview >= sc.n || (g_camview >= 0 && sc.o[g_camview].shape != SH_CAMERA)) g_camview = -1;
    show_sun = btab == 4;
    g_interact = playing || cam_moving || cam_drag || giz_axis >= 0 || fld_drag >= 0 || sl_drag >= 0 || scrub || em_op || now_ms() - g_wheel < 200;
    { double pv = now_ms(); draw_viewport(LB, TOP, W - RB, VB); g_pf_vp += now_ms() - pv; } round_frame(LB, TOP, W - RB, VB, 5 * S); vp_hud();
    ui_vp_chips();
    /* ---- menu ---- */
    fbgrad(0, 0, W, MBH, 0xff14171e, 0xff0d0f13); fbrect(0, MBH - 1, W, 1, 0xff1a1f28); int hx[8]; x = 6 * S; hx[7] = G;
    { int ls = 9 * S, ly = (MBH - ls) / 2; fbrr(x, ly, ls, ls, 3 * S, C_ACC); icon(I_KEY, x + ls / 2, ly + ls / 2, 2 * S + S / 2, 0xff0b0d11); x += ls + 4 * S; }   /* logo: hình thoi keyframe */
    for (i = 0; i < 7; i++) {
        int w = text_w(MN[i], S) + 14 * S; hx[i] = x; int over = hit_btn(B_MENU + i, x, 0, w, MBH); if (over && menu_open >= 0) menu_open = i;
        static float mh_a[8]; float ha = tween(&mh_a[i], menu_open == i ? 1.f : over ? .5f : 0.f, 20.f);
        if (ha > .01f) fbrr_a(x + S, S + S / 2, w - 2 * S, MBH - 3 * S, 3 * S, ha > .5f ? C_HEAD : 0xff262c38, ha > .5f ? .5f + ha * .5f : ha * 1.6f);
        txt(x + 7 * S, (MBH - 7 * S) / 2, MN[i], mixc(C_TXT, C_ACC, ha > .5f ? (ha - .5f) * 2 : 0)); x += w;
    }
    { const char *pn = strrchr(cur_path, '/'); pn = pn ? pn + 1 : cur_path; snprintf(b, sizeof b, "%s", pn); char *dot = strrchr(b, '.'); if (dot) *dot = 0;
      clip_text(t, sizeof t, b, W / 3); txt((W - text_w(t, S)) / 2, (MBH - 7 * S) / 2, t, C_TXT); }
    snprintf(b, sizeof b, "GK KeyFL  v%s", GK_VERSION); txt(W - text_w(b, S) - 8 * S, (MBH - 7 * S) / 2, b, C_ACC);
    /* ---- thanh công cụ ---- */
    fbgrad(0, MBH, W, TBH, 0xff10131a, 0xff0b0d11); fbrect(0, MBH + TBH - 1, W, 1, 0xff1a1f28);
    x = G + 3 * S; y = MBH + 3 * S; int bh = 16 * S;
    static const char *GN[3] = {"Move", "Rotate", "Scale"}; static const int GI[3] = {I_MOVE, I_ROT, I_SCALE};
    {   /* nhóm 1: công cụ gizmo (điều khiển phân đoạn) */
        int ws[3], tot = 4 * S; for (i = 0; i < 3; i++) { ws[i] = text_w(GN[i], S) + 26 * S; tot += ws[i]; }
        seg_box(x, y, tot, bh); int sx = x + 2 * S; g_flat = 1;
        for (i = 0; i < 3; i++) { ui_btn_i(B_TOOL + i, sx, y + 2 * S, ws[i], bh - 4 * S, GN[i], GI[i], gizmo_mode == i); sx += ws[i]; }
        g_flat = 0; x += tot + 8 * S;
    }
    {   /* nhóm 2, 3: hoàn tác / làm lại; khung nhìn */
        struct TBI { int id; const char *l; int ic; }; static const struct TBI g1[2] = {{B_UNDO, "Undo", I_UNDO}, {B_REDO, "Redo", I_REDO}}, g2[2] = {{B_FRAME, "Frame", I_FRAME}, {B_RESETV, "Reset view", I_RESET}};
        const struct TBI *gs[2] = {g1, g2};
        for (int gi = 0; gi < 2; gi++) {
            int ws[2], tot = 4 * S; for (int k = 0; k < 2; k++) { ws[k] = text_w(gs[gi][k].l, S) + 26 * S; tot += ws[k]; }
            seg_box(x, y, tot, bh); int sx = x + 2 * S; g_flat = 1;
            for (int k = 0; k < 2; k++) { ui_btn_i(gs[gi][k].id, sx, y + 2 * S, ws[k], bh - 4 * S, gs[gi][k].l, gs[gi][k].ic, 0); sx += ws[k]; }
            g_flat = 0; x += tot + 8 * S;
        }
    }
    { char rl[40]; if (g_render == R_PT && !mode2d) snprintf(rl, sizeof rl, "Path %d spp", g_pt_n); else snprintf(rl, sizeof rl, "%s", mode2d ? "CPU" : g_render == R_PT ? "Path" : RNAME[g_render]);
      int w = text_w("Path 000 spp", S) + 26 * S, act_ = g_render != R_CPU && !mode2d;
      ui_btn(B_RENDER, x, y, w, bh, NULL, act_);
      u32 dc = mode2d ? 0xff8f98ab : g_render == R_GPU ? 0xff3ddc84 : g_render == R_PT ? 0xffffd54f : 0xff8f98ab;   /* chấm màu: GPU xanh, Path vàng, CPU xám */
      fbrr(x + 7 * S, y + (bh - 4 * S) / 2, 4 * S, 4 * S, 2 * S, dc);
      { int fw0 = g_fw; g_fw = 0; fbtext(x + 14 * S, y + (bh - 7 * S) / 2, rl, S, 0xffe3e7ee); g_fw = fw0; }
      x += w + 2 * S; }
    snprintf(b, sizeof b, mode2d ? "Right-drag: pan   Wheel: zoom" : "Right-drag: orbit   +WASD/QE: fly (Shift fast)   Shift+right-drag: pan   Wheel: zoom");
    if (W - text_w(b, S) - 10 * S <= x + 4 * S) snprintf(b, sizeof b, mode2d ? "RMB: pan" : "RMB: orbit  WASDQE");   /* cửa sổ hẹp: bản ngắn */
    if (W - text_w(b, S) - 10 * S > x + 4 * S) fbtextf(W - text_w(b, S) - 10 * S, y + (bh - 7 * S) / 2, b, S, 0xff6b7488);
    /* ---- Hierarchy ---- */
    card(G, py, LB - 2 * G, ph); caps(G + 8 * S, py + 5 * S, "HIERARCHY", C_DIM);
    { char cb[16]; snprintf(cb, sizeof cb, "%d", sc.n); fbtextf(G + 8 * S + capsw("HIERARCHY") + 6 * S, py + 5 * S, cb, S * 0.85f, 0xff566074); }
    ui_btn(B_ADDL, LB - G - 32 * S, py + 3 * S, 13 * S, 12 * S, "+", menu_open == 7); ui_btn(B_DELL, LB - G - 17 * S, py + 3 * S, 13 * S, 12 * S, "-", 0);
    fbrect(G + 6 * S, py + 17 * S, LB - 2 * G - 12 * S, 1, C_LINE);
    int nrows = (ph - 22 * S) / (14 * S); if (nrows > 24) nrows = 24; if (nrows < 1) nrows = 1; hier_rows = nrows;
    { static int last_sel = -2; if (sc.sel != last_sel) { if (sc.sel >= 0) { if (sc.sel < hier_off) hier_off = sc.sel; else if (sc.sel >= hier_off + nrows) hier_off = sc.sel - nrows + 1; } last_sel = sc.sel; }
      if (hier_off > sc.n - nrows) hier_off = sc.n - nrows; if (hier_off < 0) hier_off = 0; }
    if (sc.n > nrows) { int th_ = nrows * 14 * S, ty = py + 20 * S, bh_ = th_ * nrows / sc.n; if (bh_ < 8 * S) bh_ = 8 * S; fbrect(LB - G - 5 * S, ty, 2 * S, th_, C_LINE); fbrect(LB - G - 5 * S, ty + (th_ - bh_) * hier_off / (sc.n - nrows), 2 * S, bh_, C_DIM); }
    for (i = hier_off, r = 0; i < sc.n && r < nrows; i++, r++) {
        int yy = py + 20 * S + r * 14 * S; int rx0 = G + 4 * S, rw = LB - 2 * G - 8 * S, ind = depth_of(i) * 7 * S;
        int ho = hit_btn(B_SEL + r, rx0 + 14 * S, yy, rw - 14 * S, 13 * S); hit_btn(B_EYE + r, rx0, yy, 14 * S, 13 * S);
        { static float hr_s[MAXO], hr_h[MAXO], hr_e[MAXO]; float sa = tween(&hr_s[i], sc.sel == i ? 1.f : 0.f, 18.f), ha = tween(&hr_h[i], ho && sc.sel != i ? 1.f : 0.f, ho ? 24.f : 12.f), ea = tween(&hr_e[i], sc.o[i].active ? 1.f : 0.f, 16.f);
          if (ha > .01f) fbrr_a(rx0 + 14 * S, yy, rw - 14 * S, 13 * S, 3 * S, 0xff1d222c, ha);
          if (sa > .01f) { fbrr_a(rx0 + 14 * S, yy, rw - 14 * S, 13 * S, 3 * S, C_SEL, sa); int bh2 = (int)(9 * S * sa + .5f); if (bh2 > 0) fbrr(rx0 + 14 * S, yy + (13 * S - bh2) / 2, 2 * S, bh2, S, C_ACC); }
          eye_icon(rx0 + 2 * S + S / 2, yy + 3 * S + S / 2, ea, mixc(0xff48516a, C_ACC, ea)); }
        if (ind) { fbrect(rx0 + 18 * S + ind - 5 * S, yy, S, 13 * S, C_LINE); fbrect(rx0 + 18 * S + ind - 5 * S, yy + 6 * S + S / 2, 4 * S, S, C_LINE); }
        shape_glyph(sc.o[i].shape, rx0 + 24 * S + ind, yy + 6 * S + S / 2, 3 * S, sc.o[i].shape == SH_EMPTY ? C_DIM : (sc.o[i].col | 0xff000000u));
        clip_ell(t, sizeof t, sc.o[i].name, rw - 34 * S - ind); txt(rx0 + 31 * S + ind, yy + 3 * S, t, sc.o[i].active ? (sc.sel == i ? 0xffffffff : C_TXT) : 0xff5d6677);
    }
    /* ---- Inspector ---- */
    int cx0 = W - RB + G, cw0 = RB - 2 * G; card(cx0, py, cw0, ph); caps(cx0 + 8 * S, py + 5 * S, "INSPECTOR", C_DIM); fbrect(cx0 + 6 * S, py + 17 * S, cw0 - 12 * S, 1, C_LINE);
    static int insp_scroll_, insp_max_; static float insp_sa_;   /* cuộn Inspector bằng con lăn chuột khi màn hình thấp */
    if (insp_scroll_ > insp_max_) insp_scroll_ = insp_max_; if (insp_scroll_ < 0) insp_scroll_ = 0; g_insp_scroll = &insp_scroll_; g_insp_max = &insp_max_;
    tween(&insp_sa_, (float)insp_scroll_, 22.f); int ytop0 = py + 22 * S, ysc = (int)(insp_sa_ + .5f);
    y = ytop0 - ysc; int ix = cx0 + 8 * S, iw = cw0 - 16 * S, lim = py + ph - 3 * S; (void)lim;
    cl_on = 1; cl_x0 = cx0 + 1; cl_x1 = cx0 + cw0 - 1; cl_y0 = py + 19 * S; cl_y1 = py + ph - 2 * S;
#define ROOM(h_) (1)
    if (sc.sel >= 0 && sc.sel < sc.n) {
        Obj *o = &sc.o[sc.sel]; int ed9 = fld_edit == 9, hv = hit_btn(B_FLD + 9, ix, y, iw, 15 * S);
        fbrr(ix, y, iw, 15 * S, 3 * S, ed9 ? C_ACC : hv ? 0xff3a4252 : 0xff262c38); fbrr(ix + 1, y + 1, iw - 2, 15 * S - 2, 3 * S - 1, ed9 ? 0xff10242a : C_IN);
        shape_glyph(o->shape, ix + 9 * S, y + 7 * S + S / 2, 3 * S, o->shape == SH_EMPTY ? C_DIM : (o->col | 0xff000000u));
        if (ed9) snprintf(b, sizeof b, "%s|", fbuf); else snprintf(b, sizeof b, "%s", o->name);
        clip_text(t, sizeof t, b, iw - 24 * S); txt(ix + 18 * S, y + (15 * S - 7 * S) / 2, t, C_TXT); y += 17 * S;
        hit_btn(B_ACT, ix, y, iw, 12 * S); txt(ix + 2 * S, y + (12 * S - 7 * S) / 2, "Active", C_TXT); switch_ui(ix + iw - 16 * S, y + 2 * S, o->active); y += 15 * S;
        static const char *RN[3] = {"Pos", "Rot", "Scale"}; static const u32 AXC[3] = {0xffe5483f, 0xff4cd45c, 0xff4a8cf0};
        if (ROOM(11 * S)) { section(ix, y, iw, "TRANSFORM"); y += 11 * S; }
        for (int row = 0; row < 3 && ROOM(16 * S); row++) {
            txt(ix, y + (13 * S - 7 * S) / 2, RN[row], C_DIM); int lx = ix + 22 * S, bw = (iw - 22 * S - 4 * S) / 3;
            for (int c = 0; c < 3; c++) field_box(row * 3 + c, lx + c * (bw + 2 * S), y, bw, 13 * S, AXC[c]);
            y += 15 * S;
        }
        y += 2 * S;
        if (ROOM(30 * S)) {
            section(ix, y, iw, "MESH"); y += 11 * S; txt(ix, y + (13 * S - 7 * S) / 2, "Shape", C_DIM); if (o->shape == SH_MESH) { fbrr(ix + 22 * S, y, iw - 22 * S, 13 * S, 3 * S, C_IN); clip_text(t, sizeof t, o->mesh < nmesh ? MNAME[o->mesh] : "Mesh", iw - 34 * S); txt(ix + 28 * S, y + (13 * S - 7 * S) / 2, t, C_TXT); }
            else selector(B_SHP, B_SHN, ix + 22 * S, y, iw - 22 * S, 13 * S, SHN[o->shape]); y += 16 * S;
        }
        if (ROOM(28 * S)) {
            for (i = 0; i < 16; i++) {
                int px = ix + 2 * S + (i % 8) * 13 * S, pyy = y + (i / 8) * 13 * S, sel = PAL[i] == (o->col | 0xff000000u); hit_btn(B_COL + i, px - S, pyy - S, 12 * S, 12 * S);
                if (sel) { fbrr(px - S, pyy - S, 12 * S, 12 * S, 6 * S, C_ACC); fbrr(px, pyy, 10 * S, 10 * S, 5 * S, C_PANEL); }
                fbrr(px + S, pyy + S, 8 * S, 8 * S, 4 * S, PAL[i]);
            }
            y += 24 * S;
        }
        if (o->shape != SH_EMPTY && ROOM(o->shape == SH_LIGHT ? 36 * S : 48 * S)) {
            section(ix, y, iw, o->shape == SH_LIGHT ? "LIGHT" : mode2d ? "FILL" : "MATERIAL"); y += 11 * S;
            if (o->shape == SH_LIGHT) { field_bar(10, ix, y, iw, 11 * S, "Power", 0, 5); y += 12 * S; field_bar(11, ix, y, iw, 11 * S, "Range", .5f, 60); y += 12 * S; }
            else if (mode2d) { field_bar(18, ix, y, iw, 11 * S, "Alpha", 0, 1); y += 12 * S; field_bar(19, ix, y, iw, 11 * S, "Shade", 0, 1); y += 12 * S; }
            else { field_bar(12, ix, y, iw, 11 * S, "Spec", 0, 1); y += 12 * S; field_bar(13, ix, y, iw, 11 * S, "Glow", 0, 1); y += 12 * S; field_bar(17, ix, y, iw, 11 * S, "Metal", 0, 1); y += 12 * S; }
            y += 4 * S;
        }
        if (!mode2d && (o->shape == SH_CUBE || o->shape == SH_SPHERE || o->shape == SH_PLANE || o->shape == SH_CYL || o->shape == SH_MESH) && ROOM(16 * S)) {
            static const char *PHN[3] = {"Physics: off", "Physics: dynamic", "Physics: static"}; int ww = o->shape == SH_PLANE ? 36 * S : 0;
            ui_btn(B_PHYS, ix, y, iw - (ww ? ww + 3 * S : 0), 13 * S, PHN[o->phys % 3], o->phys > 0);
            if (ww) ui_btn(B_WATER, ix + iw - ww, y, ww, 13 * S, "Water", o->water);
            y += 15 * S;
            if (o->phys == 1 && ROOM(24 * S)) { field_bar(18, ix, y, iw, 11 * S, "Bounce", 0, 1); y += 12 * S; field_lbl(19, ix, y, iw, 11 * S, "Mass"); y += 12 * S; }
            else if (o->phys == 2 && ROOM(12 * S)) { field_bar(18, ix, y, iw, 11 * S, "Bounce", 0, 1); y += 12 * S; }
            y += 3 * S;
        }
        if (ROOM(14 * S)) { snprintf(b, sizeof b, "%s", o->parent >= 0 && o->parent < sc.n ? sc.o[o->parent].name : "None"); txt(ix, y + (13 * S - 7 * S) / 2, "Parent", C_DIM); selector(B_PARP, B_PARN, ix + 28 * S, y, iw - 28 * S, 13 * S, b); y += 16 * S; }
    } else if (ROOM(10 * S)) { txt(ix, y, "Nothing selected", C_DIM); y += 14 * S; }
    if (ROOM(32 * S)) { y += 3 * S; section(ix, y, iw, "PROJECT"); y += 12 * S; }
    if (ROOM(10 * S)) { if (!tmpl_get("template", b, sizeof b)) snprintf(b, sizeof b, "%s", mode2d ? "2D-ONPN" : "3D-LPEP"); kv(ix, y, iw, "Template", b); y += 11 * S; }
    if (ROOM(10 * S) && tmpl_get("resolution", b, sizeof b)) { kv(ix, y, iw, "Size", b); y += 11 * S; }
    if (ROOM(10 * S) && tmpl_get("fps", b, sizeof b)) { snprintf(t, sizeof t, "%.20s", b); kv(ix, y, iw, "Frame rate", t); y += 11 * S; }
    if (ROOM(10 * S)) { kv(ix, y, iw, "4key", key4[0] ? "on" : "off"); y += 11 * S; }
    cl_on = 0;
    { int content = y + ysc - ytop0 + 3 * S, view = py + ph - 3 * S - ytop0; insp_max_ = content > view ? content - view : 0;
      if (insp_max_ > 0) { int bx = cx0 + cw0 - 4 * S, by0 = cl_y0 + 2 * S, bh_ = cl_y1 - by0 - 2 * S, th_ = bh_ * view / content; if (th_ < 10 * S) th_ = 10 * S;
          fbrr_a(bx, by0, 2 * S, bh_, S, 0xff2a303c, .6f); fbrr_a(bx, by0 + (bh_ - th_) * ysc / insp_max_, 2 * S, th_, S, 0xff566074, .95f); }
      if (fabsf(insp_sa_ - insp_scroll_) > .4f) g_busy = 1; }
    /* ---- bảng dưới ---- */
    int dy0 = VB + G, ch_ = H - ST - dy0, by = dy0 + 20 * S; card(G, dy0, W - 2 * G, ch_);
    static const char *TABN[7] = {"Console", "KeyFLame", "Task manager", "Asset", "Lighting", "Modifiers", "Graph"};
    { int txs[7], tws[7]; x = G + 6 * S; for (i = 0; i < 7; i++) { tws[i] = text_w(TABN[i], S) + 18 * S; txs[i] = x; x += tws[i] + 2 * S; }
      static float pill_x = -1, pill_w, tb_h[7], tb_s[7]; static int last_tab = -1; if (pill_x < 0) { pill_x = (float)txs[btab]; pill_w = (float)tws[btab]; }
      if (last_tab < 0) last_tab = btab; if (btab != last_tab) { last_tab = btab; tab_fade = 0; }
      tween(&pill_x, (float)txs[btab], 18.f); tween(&pill_w, (float)tws[btab], 18.f); tween(&tab_fade, 1.f, 13.f);
      fbrr((int)(pill_x + .5f), dy0 + 3 * S, (int)(pill_w + .5f), 14 * S, 4 * S, 0xff222833); fbrr((int)(pill_x + .5f) + 6 * S, dy0 + 15 * S, (int)(pill_w + .5f) - 12 * S, 2 * S, S, C_ACC);
      for (i = 0; i < 7; i++) {
        int ho = hit_btn(B_TABS + i, txs[i], dy0 + 3 * S, tws[i], 14 * S); float hv = tween(&tb_h[i], ho && btab != i ? 1.f : 0.f, 20.f), sl = tween(&tb_s[i], btab == i ? 1.f : 0.f, 16.f);
        if (hv > .01f) fbrr_a(txs[i], dy0 + 3 * S, tws[i], 14 * S, 4 * S, C_BTN, hv);
        g_fw = sl > .5f ? 0 : 1; txt(txs[i] + 9 * S, dy0 + 3 * S + (14 * S - 7 * S) / 2, TABN[i], mixc(mixc(C_DIM, C_TXT, hv), 0xffffffff, sl)); g_fw = 1;
      } }
    fbrect(G + 6 * S, dy0 + 19 * S, W - 2 * G - 12 * S, 1, C_LINE);
    if (btab == 0) {
        int lh = 10 * S, nl = (ch_ - 20 * S - 4 * S) / lh, st = logn > nl ? logn - nl : 0;
        if (!logn) txt(10 * S, by + 4 * S, "Console is empty.", C_DIM);
        for (int k = st; k < logn; k++) { clip_text(t, sizeof t, conlog[k % LOGN], W - 24 * S); txt(10 * S, by + 3 * S + (k - st) * lh, t, k == logn - 1 ? C_TXT : C_DIM); }
    } else if (btab == 1) {
        int bx = 10 * S, yy = by + 2 * S, h = 12 * S;
        ui_btn_i(B_PLAY, bx, yy, 50 * S, h, playing ? "Pause" : "Play", playing ? I_PAUSE : I_PLAY, playing); bx += 52 * S;
        ui_btn_i(B_STOP, bx, yy, 44 * S, h, "Stop", I_STOP, 0); bx += 46 * S;
        ui_btn_i(B_KEY, bx, yy, 46 * S, h, "Key", I_KEY, 0); bx += 48 * S;
        ui_btn(B_DKEY, bx, yy, 46 * S, h, "- Key", 0); bx += 54 * S;
        snprintf(b, sizeof b, "%.2f / %.0f s   %d fps", ptime, dur, fpsv); txt(bx, yy + (h - 7 * S) / 2, b, C_TXT); bx += text_w(b, S) + 12 * S;
        txt(bx, yy + (h - 7 * S) / 2, "Length", C_DIM); bx += text_w("Length", S) + 6 * S;
        ui_btn(B_DURM, bx, yy, 11 * S, h, "-", 0); ui_btn(B_DURP, bx + 13 * S, yy, 11 * S, h, "+", 0); bx += 32 * S;
        ui_btn(B_INTERP, bx, yy, 46 * S, h, interp_smooth ? "Smooth" : "Linear", interp_smooth); bx += 48 * S;
        ui_btn(B_AUTO, bx, yy, 40 * S, h, "Auto", autokey); bx += 42 * S;
        ui_btn(B_LOOP, bx, yy, 58 * S, h, play_mode == 0 ? "Loop" : play_mode == 1 ? "Once" : "PingPong", play_mode != 0); bx += 60 * S;
        { char sp_[24]; snprintf(sp_, sizeof sp_, "%gx", play_speed); ui_btn(B_SPEED, bx, yy, 32 * S, h, sp_, play_speed != 1.f); }
        int tx0 = 74 * S, tx1 = W - 16 * S, ry = yy + h + 3 * S, rowh = 10 * S, maxr = (H - ST - (ry + 10 * S) - 3 * S) / rowh;
        if (maxr > 10) maxr = 10; if (maxr < 0) maxr = 0;
        tl_nr = 0; if (sc.sel >= 0 && maxr > 0) tl_rows[tl_nr++] = sc.sel;
        for (int o2 = 0; o2 < sc.n && tl_nr < maxr; o2++) if (o2 != sc.sel && anim_has(o2)) tl_rows[tl_nr++] = o2;
        tl_x0 = tx0; tl_x1 = tx1; tl_ry = ry; int th = 10 * S + tl_nr * rowh; hit_btn(B_RULER, tx0, ry, tx1 - tx0, th);
        fbrr(tx0, ry, tx1 - tx0, 9 * S, 2 * S, 0xff10131a);
        caps(10 * S, ry + S, "TRACKS", 0xff566074);
        if (dur <= 20) for (int q = 0; q <= (int)(dur * 4); q++) { if (q % 4 == 0) continue; int xx = tx0 + (int)(q / 4.f / dur * (tx1 - tx0)); fbrect(xx, ry + 7 * S, S, 2 * S, 0xff353d4b); }   /* vạch phụ mỗi 0,25 giây */
        { int st = dur > 20 ? 5 : 1; for (int sec = 0; sec <= (int)dur; sec += st) { int xx = tx0 + (int)(sec / dur * (tx1 - tx0)); fbrect(xx, ry + 4 * S, S, 5 * S, 0xff5d6677); snprintf(t, sizeof t, "%d", sec); fbtextf(xx + 2 * S, ry + S / 2, t, S * 0.85f, C_DIM); } }
        for (int rr = 0; rr < tl_nr; rr++) {
            int ty = ry + 10 * S + rr * rowh, obj = tl_rows[rr];
            fbrr(tx0, ty, tx1 - tx0, rowh - S, S, obj == sc.sel ? 0xff15232c : rr & 1 ? 0xff141820 : 0xff12151b);
            shape_glyph(sc.o[obj].shape, 13 * S, ty + (rowh - S) / 2, 2 * S, sc.o[obj].shape == SH_EMPTY ? C_DIM : (sc.o[obj].col | 0xff000000u));
            clip_ell(t, sizeof t, sc.o[obj].name, tx0 - 26 * S); txt(19 * S, ty + (rowh - 7 * S) / 2, t, obj == sc.sel ? C_TXT : C_DIM);
            { float t0_ = 1e9f, t1_ = -1e9f; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj) { if (sc.k[k].t < t0_) t0_ = sc.k[k].t; if (sc.k[k].t > t1_) t1_ = sc.k[k].t; }
              if (t1_ > t0_) { int bx0 = tx0 + (int)(t0_ / dur * (tx1 - tx0)), bx1 = tx0 + (int)(t1_ / dur * (tx1 - tx0)); fbrr_a(bx0, ty + (rowh - S) / 2 - S, bx1 - bx0, 2 * S, S, C_ACC, .28f); } }
            for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj) {
                int cx = tx0 + (int)(sc.k[k].t / dur * (tx1 - tx0)), cy = ty + (rowh - S) / 2, hh = 3 * S; u32 kc = fabsf(sc.k[k].t - ptime) < 0.5f / fpsv ? 0xffffd54f : C_ACC;
                for (int dyy = -hh - S; dyy <= hh + S; dyy++) { int ww = hh + S - abs(dyy); fbrect(cx - ww, cy + dyy, 2 * ww + 1, 1, 0xff0b0d11); }   /* viền tối quanh hình thoi */
                for (int dyy = -hh; dyy <= hh; dyy++) { int ww = hh - abs(dyy); fbrect(cx - ww, cy + dyy, 2 * ww + 1, 1, dyy < 0 ? mixc(kc, 0xffffffff, .25f) : kc); }
            }
        }
        {   /* đầu kim phát: cờ đỏ + nhãn thời gian */
            int xp = tx0 + (int)(ptime / dur * (tx1 - tx0)); u32 pc = 0xffff5a5f;
            fbrect(xp, ry + 7 * S, S, th - 7 * S, pc); fbrr(xp - 3 * S, ry, 7 * S, 6 * S, 2 * S, pc); fill_tri(xp - 3 * S, ry + 4 * S, xp + 4 * S, ry + 4 * S, xp + S / 2, ry + 9 * S, pc);
            snprintf(t, sizeof t, "%.2f s", ptime); int bw_ = textwf(t, S * 0.85f) + 8 * S, bx_ = xp + 6 * S; if (bx_ + bw_ > tx1) bx_ = xp - bw_ - 5 * S;
            fbrr_a(bx_, ry, bw_, 9 * S, 3 * S, 0xff0b0d11, .82f); fbtextf(bx_ + 4 * S, ry + S, t, S * 0.85f, 0xffffb3b6);
        }
    } else if (btab == 2) {
        int yy = by + 4 * S;
        snprintf(b, sizeof b, "Mode: %s    Objects: %d/%d    Keys: %d    Triangles drawn: %d", mode2d ? "2D" : "3D", sc.n, MAXO, sc.nk, stat_tris); txt(10 * S, yy, b, C_TXT); yy += 10 * S;
        snprintf(b, sizeof b, "Undo steps: %d/%d    Redo steps: %d    Imported meshes: %d", sun, UNDOMAX, srn, nmesh); txt(10 * S, yy, b, C_TXT); yy += 10 * S;
        snprintf(b, sizeof b, "Viewport: %d x %d px", W - LB - RB, VB - TOP); txt(10 * S, yy, b, C_TXT); yy += 10 * S;
        clip_text(t, sizeof t, cur_path, W - 24 * S); txt(10 * S, yy, t, C_DIM);
    } else if (btab == 3) {
        char dir[440]; proj_dir(dir, sizeof dir); clip_text(t, sizeof t, dir, W / 2); txt(W - text_w(t, S) - 12 * S, dy0 + 6 * S, t, C_DIM);
        const char *cur = strrchr(cur_path, '/'); cur = cur ? cur + 1 : cur_path;
        int cw = 60 * S, ch = 48 * S, per = (W - 16 * S) / cw; if (per < 1) per = 1;
        if (!nassets) txt(10 * S, by + 4 * S, "No project files in this folder yet.", C_DIM);
        for (i = 0; i < nassets; i++) {
            int cx = 8 * S + (i % per) * cw, cy = by + 3 * S + (i / per) * ch; if (cy + ch > H - ST) break;
            size_t l = strlen(assets[i]); int gk = has_ext(assets[i], ".gkproj"), fbx_ = has_ext(assets[i], ".fbx");
            ui_btn(B_ASSET + i, cx, cy, cw - 2 * S, ch - 2 * S, NULL, !strcmp(assets[i], cur));
            fbrr(cx + (cw - 2 * S - 24 * S) / 2, cy + 3 * S, 24 * S, 24 * S, 5 * S, gk ? C_ACC2 : fbx_ ? 0xffe08a2e : C_ACC);
            const char *tag = gk ? "GK" : fbx_ ? "FBX" : "PNG"; fbtext(cx + (cw - 2 * S - text_w(tag, S)) / 2, cy + 3 * S + (24 * S - 7 * S) / 2, tag, S, 0xffffffff);
            snprintf(b, sizeof b, "%s", assets[i]); if (gk) b[l - 7] = 0; else if (fbx_) b[l - 4] = 0; clip_ell(t, sizeof t, b, cw - 8 * S); txt(cx + (cw - 2 * S - text_w(t, S)) / 2, cy + 31 * S, t, C_TXT);
        }
    } else if (btab == 5) {
        mods_tab(by);
    } else if (btab == 6) {
        graph_tab(by);
    } else {
        if (mode2d) txt(10 * S, by + 4 * S, "Lighting applies to 3D scenes (3D-LPEP). 2D scenes are drawn flat.", C_DIM);
        else {
            static const char *SLN[4] = {"Sun direction", "Sun height", "Intensity", "Ambient"}; static const char *TGN[3] = {"Shadows", "Specular", "Fog"};
            float sv[4] = {lt.yaw / 6.2831853f, (lt.pit - 0.087f) / 1.484f, lt.inten / 2.f, lt.amb}; int tgv[3] = {lt.shadows, lt.spec, lt.fog};
            int sx0 = 92 * S, sw = 160 * S, yy = by + 2 * S; sl_x0 = sx0; sl_w = sw;
            for (int k = 0; k < 4; k++) {
                float v = sv[k] < 0 ? 0 : sv[k] > 1 ? 1 : sv[k]; hit_btn(B_SL + k, sx0 - 3 * S, yy, sw + 6 * S, 11 * S);
                txt(10 * S, yy + 2 * S, SLN[k], C_DIM);
                fbrr(sx0, yy + 4 * S, sw, 3 * S, S, 0xff2b313d); fbrr(sx0, yy + 4 * S, (int)(sw * v) + 1, 3 * S, S, C_ACC); fbrr(sx0 + (int)(sw * v) - 3 * S, yy + S, 6 * S, 9 * S, 3 * S, sl_drag == k ? 0xffffffff : 0xffd5dae4);
                if (k < 2) snprintf(b, sizeof b, "%d deg", (int)((k ? lt.pit : lt.yaw) * 57.2958f)); else snprintf(b, sizeof b, "%.2f", k == 2 ? lt.inten : lt.amb);
                txt(sx0 + sw + 10 * S, yy + 2 * S, b, C_TXT); yy += 14 * S;
            }
            ui_btn(B_SKY, sx0 + sw + 150 * S, by + 2 * S, 86 * S, 11 * S, SKYN[lt.sky & 3], 1); ui_btn(B_SUNV, sx0 + sw + 150 * S, by + 16 * S, 86 * S, 11 * S, lt.nosun ? "Sun disc: off" : "Sun disc: on", !lt.nosun); txt(sx0 + sw + 150 * S, by + 31 * S, "Clouds", C_DIM); ui_btn(B_GRPX1, sx0 + sw + 190 * S, by + 29 * S, 12 * S, 11 * S, "-", 0); snprintf(b, sizeof b, "%d%%", (int)(lt.cloud * 100 + .5f)); txt(sx0 + sw + 206 * S, by + 31 * S, b, lt.cloud > .01f ? C_ACC : C_DIM); ui_btn(B_GRPX2, sx0 + sw + 232 * S, by + 29 * S, 12 * S, 11 * S, "+", 0);
            for (int k = 0; k < 3; k++) ui_btn(B_TG + k, sx0 + sw + 70 * S, by + 2 * S + k * 14 * S, 70 * S, 11 * S, TGN[k], tgv[k]);
            if (g_render == R_GPU) {   /* hậu kỳ siêu thực: chỉ có ở chế độ GPU */
                int fx0 = sx0 + sw + 250 * S, fy = by + 2 * S;
                ui_btn(B_FXM, fx0, fy, 80 * S, 11 * S, "Realism", fxc.on); ui_btn(B_FXAO, fx0, fy + 14 * S, 80 * S, 11 * S, "SSAO", fxc.on && fxc.ao); ui_btn(B_FXBL, fx0, fy + 28 * S, 80 * S, 11 * S, "Bloom", fxc.on && fxc.bloom);
                ui_btn(B_FXSR, fx0 + 84 * S, fy, 80 * S, 11 * S, "Reflect", fxc.on && fxc.ssr); ui_btn(B_FXSH, fx0 + 84 * S, fy + 14 * S, 80 * S, 11 * S, "Sun rays", fxc.on && fxc.shafts); ui_btn(B_FXAE, fx0 + 84 * S, fy + 28 * S, 80 * S, 11 * S, "Auto exp", fxc.on && fxc.aexp);
                ui_btn(B_FXLK, fx0 + 168 * S, fy, 90 * S, 11 * S, LOOKN[fxc.look & 3], fxc.on);
                ui_btn(B_FXEM, fx0 + 168 * S, fy + 14 * S, 12 * S, 11 * S, "-", 0); snprintf(b, sizeof b, "EV %+.1f", fxc.ev); txt(fx0 + 184 * S, fy + 16 * S, b, C_TXT); ui_btn(B_FXEP, fx0 + 246 * S, fy + 14 * S, 12 * S, 11 * S, "+", 0);
                ui_btn(B_FXDF, fx0 + 168 * S, fy + 28 * S, 90 * S, 11 * S, "Depth of field", fxc.on && fxc.dof);
            }
        }
    }
    if (tab_fade < .99f) { int fx0 = G + 1, fy0 = dy0 + 20 * S, fw = W - 2 * G - 2, fh = ch_ - 21 * S; float fa = 1.f - tab_fade; for (int yy = fy0; yy < fy0 + fh; yy++) for (int xx = fx0; xx < fx0 + fw; xx++) fbpx(xx, yy, C_PANEL, fa); }
    if (g_play) { int bw = 2 * S; u32 gc = 0xff3ddc84; fbrr_a(LB, TOP, W - RB - LB, bw, 0, gc, .85f); fbrr_a(LB, VB - bw, W - RB - LB, bw, 0, gc, .85f); fbrr_a(LB, TOP, bw, VB - TOP, 0, gc, .85f); fbrr_a(W - RB - bw, TOP, bw, VB - TOP, 0, gc, .85f);
        txt(LB + 12 * S, TOP + (autokey ? 33 : 23) * S, "PLAY   F5 / ESC = STOP", 0xff8cf0b4); if (g_gui) g_busy = 1; }
    if (autokey) { int bw = 2 * S; float pulse = .55f + .25f * sinf((float)now_ms() * .006f); fbrr_a(LB, TOP, W - RB - LB, bw, 0, 0xffe5483f, pulse); fbrr_a(LB, VB - bw, W - RB - LB, bw, 0, 0xffe5483f, pulse); fbrr_a(LB, TOP, bw, VB - TOP, 0, 0xffe5483f, pulse); fbrr_a(W - RB - bw, TOP, bw, VB - TOP, 0, 0xffe5483f, pulse);
        txt(LB + 12 * S, TOP + 23 * S, "AUTO KEY", 0xffff8a80); if (g_gui) g_busy = 1; }
    if (giz_axis >= 0 && sc.sel >= 0) {   /* số liệu khi đang kéo gizmo */
        Obj *go = &sc.o[sc.sel]; float *gv = gizmo_mode == 0 ? go->p : gizmo_mode == 1 ? go->r : go->s; char gb[112];
        snprintf(gb, sizeof gb, "%s   X %.2f   Y %.2f   Z %.2f%s", gizmo_mode == 0 ? "Move" : gizmo_mode == 1 ? "Rotate" : "Scale", gv[0], gv[1], gv[2], g_ctrl ? "    [snap]" : "");
        fbrr_a(LB + 8 * S, VB - 19 * S, text_w(gb, S) + 14 * S, 13 * S, 4 * S, 0xff000000, .6f); txt(LB + 15 * S, VB - 19 * S + 3 * S + S / 2, gb, g_ctrl ? C_ACC : 0xffffffff);
    }
    {   /* chú thích nút: rê chuột giữ yên ~0,5 giây */
        static int tip_id = -1; static double tip_t0; static float tip_a; int hid = -1;
        if (!dlg.open && menu_open < 0 && g_pid < 0) for (int i = 0; i < nb; i++) if (mx >= btns[i].x && mx < btns[i].x + btns[i].w && my >= btns[i].y && my < btns[i].y + btns[i].h) { hid = btns[i].id; break; }
        const char *tt = hid >= 0 ? tip_text(hid) : NULL; if (!tt) hid = -1;
        if (hid != tip_id) { tip_id = hid; tip_t0 = now_ms(); }
        int show = hid >= 0 && now_ms() - tip_t0 > 500; if (hid >= 0 && !show && g_gui) g_busy = 1;
        float ta = tween(&tip_a, show ? 1.f : 0.f, 18.f);
        if (ta > .02f && tt) { int tw = text_w(tt, S) + 14 * S, tx = mx + 10 * S, ty = my + 16 * S; if (tx + tw > W - 4) tx = W - 4 - tw; if (ty + 14 * S > H - 2) ty = my - 18 * S;
            fbrr_a(tx, ty, tw, 13 * S, 4 * S, 0xff0a0c10, .92f * ta); fbrr_a(tx, ty, tw, 13 * S, 4 * S, 0xff3a4252, .0f); txt(tx + 7 * S, ty + 3 * S + S / 2, tt, mixc(0xff161a22, 0xffe8ebf1, ta)); }
    }
    /* ---- thanh trạng thái: chấm trạng thái + thông báo bên trái, số liệu có vạch ngăn bên phải (FPS đổi màu theo ngưỡng) ---- */
    fbgrad(0, H - ST, W, ST, 0xff10131a, 0xff0b0d11); fbrect(0, H - ST, W, 1, 0xff1d222c);
    {
        int sy = H - ST + (ST - 7 * S) / 2; char seg[4][56]; u32 segc[4]; int ns = 0;
        snprintf(seg[ns], sizeof seg[0], "%d objects", sc.n); segc[ns++] = C_DIM;
        snprintf(seg[ns], sizeof seg[0], "%d tris", stat_tris); segc[ns++] = C_DIM;
        snprintf(seg[ns], sizeof seg[0], "%s  %.1f ms%s", mode2d ? "CPU" : RNAME[g_render], g_ms3d, g_lowres ? (g_div == 3 ? " (1/3)" : g_div == 4 ? " (1/4)" : " (1/2)") : ""); segc[ns++] = C_DIM;
        if (g_fps > 0.5f) { snprintf(seg[ns], sizeof seg[0], "%.0f FPS", g_fps); segc[ns++] = g_fps >= 50.f ? 0xff3ddc84 : g_fps >= 25.f ? 0xffffd54f : 0xffff6b6b; }
        int xr = W - 10 * S;
        for (int k = ns - 1; k >= 0; k--) { xr -= text_w(seg[k], S); txt(xr, sy, seg[k], segc[k]); if (k > 0) { xr -= 6 * S; fbrect(xr, H - ST + 3 * S, 1, ST - 6 * S, 0xff262c38); xr -= 7 * S; } }
        int has_msg = msg_ttl > 0; float a = 1, en = 1;
        if (has_msg) { a = g_gui ? fminf((240 - msg_ttl) / 10.f, msg_ttl / 30.f) : 1.f; a = a < 0 ? 0 : a > 1 ? 1 : a; en = g_gui ? fminf(1.f, (240 - msg_ttl) / 10.f) : 1.f; if (en < 0) en = 0; }
        fbrr(8 * S, H - ST + (ST - 4 * S) / 2, 4 * S, 4 * S, 2 * S, has_msg ? 0xffffd54f : 0xff3ddc84);
        if (has_msg) { txt(17 * S, sy + (int)((1.f - en) * 3 * S), msg, mixc(0xff0b0d11, 0xffffd54f, a)); msg_ttl--; }
        else txt(17 * S, sy, "Ready", 0xff566074);
    }
    /* ---- menu thả xuống (trên cùng) ---- */
    { static int dd_last = 0, dd_prev = -1; static float dd_hv[16]; if (menu_open >= 0) dd_last = menu_open; if (menu_open != dd_prev) { dd_prev = menu_open; memset(dd_hv, 0, sizeof dd_hv); }
      float da = tween(&dd_a, menu_open >= 0 ? 1.f : 0.f, 22.f);
      if (da > .01f) {
        const MI *it; int n = menu_get(dd_last, &it), w = (dd_last == 5 ? 150 : 120) * S, rh = 14 * S, dx0 = hx[dd_last], ytop = dd_last == 7 ? py + 20 * S : MBH;
        if (dx0 + w > W) dx0 = W - w; int mh = n * rh + 6 * S; ytop -= (int)((1.f - smoothstep1(da)) * 5 * S);
        snap_save(dx0 - 8 * S, ytop - 8 * S, w + 16 * S, mh + 22 * S);
        shadow_rect(dx0, ytop, w, mh); fbrr(dx0 - 1, ytop - 1, w + 2, mh + 2, 5 * S, 0xff353c4a); fbrr(dx0, ytop, w, mh, 5 * S - 1, 0xff181c24);
        for (int k = 0; k < n; k++) {
            int yy = ytop + 3 * S + k * rh, hov = mx >= dx0 && mx < dx0 + w && my >= yy && my < yy + rh;
            float hv = tween(&dd_hv[k & 15], hov && menu_open >= 0 ? 1.f : 0.f, 26.f); if (hv > .01f) fbrr_a(dx0 + 3 * S, yy, w - 6 * S, rh, 3 * S, C_SEL, hv);
            if (ddn < 24) ddb[ddn++] = (Btn){dx0, yy, w, rh, it[k].id};
            txt(dx0 + 9 * S, yy + (rh - 7 * S) / 2, it[k].l, it[k].id == B_SOON ? 0xff5d6677 : mixc(C_TXT, 0xffffffff, hv));
            if (it[k].sc[0]) txt(dx0 + w - text_w(it[k].sc, S) - 9 * S, yy + (rh - 7 * S) / 2, it[k].sc, C_DIM);
        }
        snap_blend(da);
      } }
    {   /* bảng "What's new" */
        static float wa; float a = tween(&wa, whats_open ? 1.f : 0.f, 14.f);
        if (a > .01f) {
            static const char *L[] = {"What's new in " GK_VERSION, "", "- Pro UI pass: two font weights, grouped toolbar, bordered buttons, slider-style material fields, status bar with colour-coded FPS", "- Timeline: playhead flag with time label, 0.25 s ticks, outlined keyframes, track icons; Hierarchy: eye icons and tree guides; Inspector scrolls with the mouse wheel", "- Add > Rocks (boulders with moss on slopes and shores), height fog with valley mist, moving cloud shadows, sun glare with lens ghosts", "- Realism upgrade: terrain is eroded and shaded per pixel (grass / dirt / sand / rock strata / snow, wet shoreline, micro relief), water is a real transparent layer (refraction, depth absorption, caustics, shore foam, reflections), trees use hundreds of outward-facing leaves, grass blades are curved and shaded", "- Fix: lighting of non-uniformly scaled objects (terrain, ground, pillars) used a wrong normal matrix", "- Add > Trees / Add > Grass: scatter pines, broadleaf trees and grass tufts over the terrain (one merged mesh each, sways in the wind on Play)", "- Add > Terrain (procedural island terrain, coloured by height and slope; physics collides with the real surface) and Add > Water (planes get a Water button: ripples, reflections and sun glitter in GPU Realism)", "- Physics (Inspector > PHYSICS): Off / Dynamic / Static, Bounce, Mass. Press Play: objects fall, bounce, stack and collide; Stop restores the scene", "- Material: new Metal slider (metals tint their reflections with the base colour); Depth of field button focuses on the selected object", "- Realism (GPU mode): PBR, sky-lit IBL, soft PCSS shadows, SSAO + contact shadows, reflections, bloom, sun rays, auto exposure, ACES + looks", "- Still frames converge: 24 sub-pixel jittered frames are averaged when you stop moving", "- Lighting tab: Realism / SSAO / Bloom / Reflect / Sun rays / Auto exp / Look / EV", "", "0.20", "- Plugins (C/C++): plugins/*.so load at start (Plugin menu); Run > Play (F5) runs them, scene restores on Stop", "- C++ SDK gk_sdk.hpp + examples: Character controller (WASD, Space, Shift), Drag & Drop (mouse, Ctrl = snap, stacks)", "", "0.19 and earlier", "- Performance: back-face culling for closed meshes, sub-pixel triangle culling, adaptive 1/2-1/4 resolution while orbiting", "- Graph tab: per-key easing (Linear/Constant/Ease/Bounce/Back/Bezier) + draggable Bezier handles", "- Autosave every 60 s to <name>.autosave.gkproj", "", "0.16.0", "- Edit Mode (Tab): vertex/edge/face, G S R, Extrude, Inset, Bevel", "- Modifiers: Subdivision, Mirror, Array; Add Cone/Torus/Camera/Bone", "- Z: Wireframe/Solid/Material  C: camera view  V: split view", "- Graph tab: keyframe curves; Bone + Bind to bones = skinning", "", "0.15.0", "- New gizmo: arrows + plane handles, rotation rings, scale cubes", "- Hold Ctrl while dragging to snap (15 deg / 0.25 / 0.1)", "- Drag keyframe diamonds on the timeline to retime them",
                "- Hover a button for a tooltip with its shortcut", "- Motion path of the selected object shown in the viewport", "- Auto key (A): moving things at the playhead records keyframes", "- Playback modes Loop / Once / PingPong and speed 0.25x-2x", "- Keys 1 2 3 4: front / right / top / perspective view (smooth glide)", "- Tab: next object, H: hide/show, Ctrl+C / Ctrl+V: copy / paste pose", "- Arrow keys / PgUp / PgDn nudge (Shift x4, Ctrl fine)", "- , and . step one frame; Home / End jump to start / end", "", "Click anywhere to close.   Help > What's new to open again."};
            int nL = (int)(sizeof L / sizeof *L), lh = 11 * S, cw2 = 300 * S; if (cw2 > W - 24 * S) cw2 = W - 24 * S;
            int maxw = cw2 - 26 * S, maxl = (H - 64 * S) / lh; if (maxl > 70) maxl = 70; if (maxl < 6) maxl = 6;
            static char wl[72][200]; static u32 wcol[72]; int nw = 0, trunc = 0;   /* ngắt dòng theo bề ngang hộp; quá cao thì cắt và chỉ về README */
#define WPUSH(txt_, col_) do { if (nw < maxl) { snprintf(wl[nw], sizeof wl[0], "%s", txt_); wcol[nw++] = (col_); } else trunc = 1; } while (0)
            for (int i = 0; i < nL && !trunc; i++) {
                u32 c = i == 0 ? C_ACC : (L[i][0] == '-' ? C_TXT : (L[i][0] >= '0' && L[i][0] <= '9') ? C_ACC : C_DIM);
                const char *p = L[i]; char ln[200] = "";
                if (!*p) { WPUSH("", c); continue; }
                while (*p) {
                    while (*p == ' ') p++; if (!*p) break;
                    const char *e = p; while (*e && *e != ' ') e++;
                    char wd[120]; int wn = (int)(e - p); if (wn > 118) wn = 118; memcpy(wd, p, wn); wd[wn] = 0;
                    int fresh = !ln[0] || !strcmp(ln, "  "); char tl[330]; snprintf(tl, sizeof tl, "%s%s%s", ln, fresh ? "" : " ", wd);
                    if (!fresh && text_w(tl, S) > maxw) { WPUSH(ln, c); snprintf(ln, sizeof ln, "  %s", wd); } else snprintf(ln, sizeof ln, "%.199s", tl);
                    p = e;
                }
                if (ln[0]) WPUSH(ln, c);
            }
            if (trunc && nw > 0) { snprintf(wl[nw - 1], sizeof wl[0], "Older versions: see README.md"); wcol[nw - 1] = 0xff566074; }
#undef WPUSH
            int ch2 = nw * lh + 38 * S, cx0 = (W - cw2) / 2, cy0 = (H - ch2) / 2 - (int)((1.f - smoothstep1(a)) * 8 * S);
            snap_save(0, 0, W, H); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) fbpx(x, y, 0xff000000, .55f);
            shadow_rect(cx0, cy0, cw2, ch2); fbrr(cx0 - 1, cy0 - 1, cw2 + 2, ch2 + 2, 7 * S, 0xff2a303c); fbrr(cx0, cy0, cw2, ch2, 7 * S - 1, 0xff161a22);
            fbrect(cx0 + 10 * S, cy0 + 1, cw2 - 20 * S, 1, 0xff262d3a);
            for (int i = 0; i < nw; i++) { g_fw = wcol[i] == C_ACC ? 0 : 1; txt(cx0 + 12 * S, cy0 + 12 * S + i * lh + (i ? 3 * S : 0), wl[i], wcol[i]); } g_fw = 1;
            fbrect(cx0 + 12 * S, cy0 + ch2 - 17 * S, cw2 - 24 * S, 1, 0xff232a35); caps(cx0 + 12 * S, cy0 + ch2 - 12 * S, "CLICK ANYWHERE TO CLOSE", 0xff566074);
            snap_blend(a);
        }
    }
    { float da = tween(&dlg_a, dlg.open ? 1.f : 0.f, 16.f); if (da > .01f) { snap_save(0, 0, W, H); dlg_draw(); snap_blend(da); } }
    ui_ok = 1; ui_w = W; ui_h = H; ui_fast_n = 0; g_ui_dirty = 0; g_up_full = 1;
}

/* ================= xử lý nhập ================= */
static void png_path(char *o, size_t n) { snprintf(o, n, "%s", cur_path); char *d = strrchr(o, '.'); if (d && !strchr(d, '/')) *d = 0; strncat(o, ".png", n - strlen(o) - 1); }
/* Xuất hoạt ảnh thành chuỗi PNG: prefix_0000.png, prefix_0001.png, ... (đúng fps, từ 0 đến hết thời lượng). Trả về số khung đã ghi. */
static int export_anim(const char *prefix, int x0, int y0, int w, int h) {
    int n = (int)(dur * fpsv + 0.5f) + 1, ok = 0; if (n < 1) n = 1; if (n > 3600) n = 3600;
    float keep = ptime; u32 *t = malloc((size_t)w * h * 4); if (!t) return 0;
    for (int i = 0; i < n; i++) {
        char p[600]; snprintf(p, sizeof p, "%s_%04d.png", prefix, i);
        ptime = (float)i / fpsv; anim_apply(); ov_on = 0; draw_scene(x0, y0, x0 + w, y0 + h); ov_on = 1;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) t[(size_t)y * w + x] = fb[(size_t)(y0 + y) * W + x0 + x] | 0xff000000u;
        if (!png_write(p, t, w, h)) break; ok++;
    }
    free(t); ptime = keep; anim_apply(); return ok;
}
/* ---- video: đẩy khung hình thô vào ffmpeg qua pipe (không qua shell) ---- */
static const char *video_codec(void) {   /* libx264 nếu có (Fedora ffmpeg-free thường không có), không thì mpeg4 */
    static char all[65536]; FILE *f = popen("ffmpeg -hide_banner -encoders 2>/dev/null", "r"); if (!f) return NULL;
    size_t n = fread(all, 1, sizeof all - 1, f); all[n] = 0; pclose(f);
    if (strstr(all, " libx264 ")) return "libx264"; if (strstr(all, " mpeg4 ")) return "mpeg4"; return NULL;
}
static int export_video(const char *path, int x0, int y0, int w, int h) {   /* trả về số khung, 0 = lỗi */
    const char *codec = video_codec(); if (!codec) return 0;
    int n = (int)(dur * fpsv + 0.5f) + 1; if (n < 1) n = 1; if (n > 3600) n = 3600;
    int ew = w & ~1, eh = h & ~1; if (ew < 2 || eh < 2) return 0;
    char size[32], rate[16], out[620]; snprintf(size, sizeof size, "%dx%d", ew, eh); snprintf(rate, sizeof rate, "%d", fpsv);
    snprintf(out, sizeof out, "%s%s", path[0] == '-' ? "./" : "", path);
    u32 *t = malloc((size_t)ew * eh * 4); int fd[2]; if (!t || pipe(fd)) { free(t); return 0; }
    pid_t pid = fork(); if (pid < 0) { close(fd[0]); close(fd[1]); free(t); return 0; }
    if (!pid) { dup2(fd[0], 0); close(fd[0]); close(fd[1]);
        execlp("ffmpeg", "ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "bgra", "-s", size, "-r", rate, "-i", "-",
               "-c:v", codec, "-pix_fmt", "yuv420p", strcmp(codec, "mpeg4") ? "-crf" : "-q:v", strcmp(codec, "mpeg4") ? "18" : "2", out, (char *)NULL); _exit(127); }
    close(fd[0]); void (*old)(int) = signal(SIGPIPE, SIG_IGN); float keep = ptime; int ok = 0;
    for (int i = 0; i < n; i++) {
        ptime = (float)i / fpsv; anim_apply(); ov_on = 0; draw_scene(x0, y0, x0 + w, y0 + h); ov_on = 1;
        for (int y = 0; y < eh; y++) for (int x = 0; x < ew; x++) t[(size_t)y * ew + x] = fb[(size_t)(y0 + y) * W + x0 + x] | 0xff000000u;
        const char *q = (const char *)t; size_t left = (size_t)ew * eh * 4; while (left) { ssize_t k = write(fd[1], q, left); if (k <= 0) break; q += k; left -= (size_t)k; }
        if (left) break; ok++;
    }
    close(fd[1]); int st = 0; waitpid(pid, &st, 0); signal(SIGPIPE, old); free(t); ptime = keep; anim_apply();
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 && ok == n ? ok : 0;
}
static void act(int id) {
    char p[560];
    if (plg_act(id)) return;
    if (g_play && (id == B_NEW || id == B_OPEN || id == B_SAVE || id == B_UNDO || id == B_REDO || id == B_IMPORT || id == B_IMPZIP || id == B_ANIM || id == B_VIDEO || id == B_DUP || id == B_DELO || id == B_DELL || id == B_EDIT || id == B_KEY || id == B_DKEY || id == B_CONE || id == B_TORUS || id == B_TERR || id == B_WATERADD || id == B_TREES || id == B_GRASS || id == B_ROCKS || (id >= B_ADD && id < B_ADD + SH_N))) { set_msg("STOP PLAY FIRST (F5)"); return; }
    if (act16(id)) return;
    if (id == B_NEW) dlg_open();
    else if (id == B_OPEN) { int r = load_project(cur_path); if (!r) { set_msg("OPENED"); } else set_msg(r == 3 ? "NEED 4KEY (GK_4KEY)" : r == 1 ? "CANNOT READ FILE" : "BAD FILE"); }
    else if (id == B_SAVE) { scene_to_ext(); set_msg(doc_save(cur_path, key4) ? "SAVED" : "SAVE FAILED"); scan_assets(); }
    else if (id == B_PNG) {
        int x0 = LB, y0 = TOP, w = W - RB - LB, h = VB - TOP; png_path(p, sizeof p); ov_on = 0; draw_scene(x0, y0, x0 + w, y0 + h); ov_on = 1;
        u32 *t = malloc((size_t)w * h * 4); int ok = 0;
        if (t) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) t[(size_t)y * w + x] = fb[(size_t)(y0 + y) * W + x0 + x] | 0xff000000u; ok = png_write(p, t, w, h); free(t); }
        set_msg(ok ? "PNG EXPORTED (VIEWPORT)" : "EXPORT FAILED"); scan_assets();
    }
    else if (id == B_UNDO) { if (g_edit_obj >= 0) { if (!em_hist(0)) set_msg("NOTHING TO UNDO"); } else if (!sc_undo(0)) set_msg("NOTHING TO UNDO"); }
    else if (id == B_REDO) { if (g_edit_obj >= 0) { if (!em_hist(1)) set_msg("NOTHING TO REDO"); } else if (!sc_undo(1)) set_msg("NOTHING TO REDO"); }
    else if (id >= B_TOOL && id < B_TOOL + 3) gizmo_mode = id - B_TOOL;
    else if (id == B_RENDER) gpu_cycle();
    else if (id == B_FRAME) view_frame_sel();
    else if (id == B_RESETV) fit();
    else if (id == B_IMPORT) pick_fbx();
    else if (id == B_IMPZIP) pick_zip();
    else if (id == B_ANIM) {
        int x0 = LB, y0 = TOP, w = W - RB - LB, h = VB - TOP; png_path(p, sizeof p); char *d = strrchr(p, '.'); if (d) *d = 0;
        int n = export_anim(p, x0, y0, w, h); set_msg(n ? "ANIMATION EXPORTED: %d FRAMES" : "EXPORT FAILED", n); scan_assets();
    }
    else if (id == B_VIDEO) {
        png_path(p, sizeof p); char *d = strrchr(p, '.'); if (d) strcpy(d, ".mp4");
        int n = export_video(p, LB, TOP, W - RB - LB, VB - TOP); set_msg(n ? "VIDEO EXPORTED: %d FRAMES" : "VIDEO FAILED (CAN FFMPEG: dnf install ffmpeg-free)", n); scan_assets();
    }
    else if (id == B_INTERP) { interp_smooth ^= 1; anim_apply(); set_msg("INTERPOLATION: %s", interp_smooth ? "SMOOTH" : "LINEAR"); }
    else if (id == B_DENOISE) { g_denoise ^= 1; vp_force = 1; G.view_sig = 0; set_msg("DENOISE: %s", g_denoise ? "ON" : "OFF"); }
    else if (id == B_PLAY) { playing ^= 1; play_dir = 1; if (playing && ptime >= dur - 1e-4f) ptime = 0; }
    else if (id == B_LOOP) { play_mode = (play_mode + 1) % 3; play_dir = 1; set_msg("PLAYBACK: %s", play_mode == 0 ? "LOOP" : play_mode == 1 ? "PLAY ONCE" : "PING-PONG"); }
    else if (id == B_SPEED) { static const float SP_[4] = {.25f, .5f, 1.f, 2.f}; int i = 0; for (int k = 0; k < 4; k++) if (fabsf(SP_[k] - play_speed) < 1e-3f) i = k; play_speed = SP_[(i + 1) % 4]; set_msg("PLAYBACK SPEED %gx", play_speed); }
    else if (id == B_STOP) { playing = 0; ptime = 0; phys_end(); anim_apply(); vp_force = 1; }
    else if (id == B_KEY) { if (sc.sel < 0) set_msg("SELECT AN OBJECT"); else { key_set(sc.sel); set_msg("KEY AT %.2f S", ptime); } }
    else if (id == B_DKEY) { if (sc.sel < 0 || !key_del(sc.sel)) set_msg("NO KEY HERE"); }
    else if (id == B_DURM || id == B_DURP) { dur += id == B_DURP ? 1 : -1; if (dur < 1) dur = 1; if (dur > 60) dur = 60; if (ptime > dur) ptime = dur; }
    else if (id >= B_ADD && id < B_ADD + SH_N) { int k = add_obj(id - B_ADD); if (k < 0) set_msg("MAX OBJECTS"); else set_msg("ADDED %s", sc.o[k].name); }
    else if (id == B_ADDL) menu_open = menu_open == 7 ? -1 : 7;
    else if (id == B_DUP) { if (dup_obj(sc.sel) < 0) set_msg("CANNOT DUPLICATE"); }
    else if (id == B_DELO || id == B_DELL) { if (sc.sel >= 0) del_obj(sc.sel); }
    else if (id == B_ACT) { if (sc.sel >= 0) { sc_push(); sc.o[sc.sel].active ^= 1; } }
    else if (id == B_PARP) parent_cycle(-1);
    else if (id == B_PARN) parent_cycle(1);
    else if (id == B_SHP) shape_cycle(-1);
    else if (id == B_SHN) shape_cycle(1);
    else if (id >= B_COL && id < B_COL + 16) { if (sc.sel >= 0) { sc_push(); sc.o[sc.sel].col = PAL[id - B_COL]; } }
    else if (id >= B_SEL && id < B_SEL + 24) { int i = hier_off + id - B_SEL; if (i < sc.n) sc.sel = i; }
    else if (id >= B_EYE && id < B_EYE + 24) { int i = hier_off + id - B_EYE; if (i < sc.n) { sc_push(); sc.o[i].active ^= 1; } }
    else if (id >= B_MENU && id < B_MENU + 7) menu_open = menu_open == id - B_MENU ? -1 : id - B_MENU;
    else if (id >= B_TABS && id < B_TABS + 7) { btab = id - B_TABS; vp_force = 1; }
    else if (id >= B_TG && id < B_TG + 3) { if (id == B_TG) lt.shadows ^= 1; else if (id == B_TG + 1) lt.spec ^= 1; else lt.fog ^= 1; }
    else if (id == B_TERR || id == B_WATERADD) { int k = id == B_TERR ? add_terrain_obj() : add_water_obj(); if (k < 0) set_msg("CANNOT ADD"); else { vp_force = 1; G.view_sig = 0; set_msg(id == B_TERR ? "ADDED %s (hide or delete Ground if it overlaps; press F to frame)" : "ADDED %s (GPU Realism shows ripples + reflections)", sc.o[k].name); } }
    else if (id == B_TREES || id == B_GRASS || id == B_ROCKS) { int k = id == B_ROCKS ? add_rocks_obj() : add_scatter_obj(id == B_GRASS); if (k == -2) set_msg("ADD A TERRAIN FIRST (Add > Terrain)"); else if (k < 0) set_msg("CANNOT ADD"); else { vp_force = 1; G.view_sig = 0; set_msg("ADDED %s (%d triangles; sways with wind on Play)", sc.o[k].name, MNT[MESH0 + sc.o[k].mesh]); } }
    else if (id == B_WATER) { if (sc.sel >= 0 && sc.sel < sc.n) { sc_push(); Obj *o = &sc.o[sc.sel]; o->water ^= 1; if (o->water) { o->col = 0xff0c3a4a; o->spec = .95f; } vp_force = 1; G.view_sig = 0; set_msg("WATER: %s", o->water ? "on (ripples + reflections in GPU Realism)" : "off"); } }
    else if (id == B_PHYS) { if (sc.sel >= 0 && sc.sel < sc.n) { sc_push(); Obj *o = &sc.o[sc.sel]; o->phys = (o->phys + 1) % 3; set_msg("PHYSICS: %s", o->phys == 1 ? "dynamic (falls and collides on Play)" : o->phys == 2 ? "static (solid collider)" : "off"); } }
    else if (id >= B_FXM && id <= B_FXDF) {
        if (id == B_FXM) fxc.on ^= 1; else if (id == B_FXAO) fxc.ao ^= 1; else if (id == B_FXBL) fxc.bloom ^= 1; else if (id == B_FXSR) fxc.ssr ^= 1;
        else if (id == B_FXSH) fxc.shafts ^= 1; else if (id == B_FXAE) fxc.aexp ^= 1; else if (id == B_FXLK) fxc.look = (fxc.look + 1) & 3;
        else if (id == B_FXDF) fxc.dof ^= 1; else if (id == B_FXEM) { fxc.ev -= .25f; if (fxc.ev < -3) fxc.ev = -3; } else { fxc.ev += .25f; if (fxc.ev > 3) fxc.ev = 3; }
        vp_force = 1; set_msg("REALISM: %s  look %s  EV %+.2f", fxc.on ? "ON" : "OFF", LOOKN[fxc.look & 3], fxc.ev);
    }
    else if (id == B_SOON) set_msg("COMING SOON");
    else if (id == B_AUTO) { autokey ^= 1; set_msg("AUTO KEY %s", autokey ? "ON: edits at the playhead create keyframes" : "OFF"); }
    else if (id == B_WHATS) whats_open = 1;
    else if (id == B_ABOUT) set_msg("GK KEYFL EDITOR " GK_VERSION);
    else if (id >= B_ASSET && id < B_ASSET + 48) {
        int i = id - B_ASSET; if (i >= nassets) return; size_t l = strlen(assets[i]);
        if (l > 7 && !strcmp(assets[i] + l - 7, ".gkproj")) { char d[440]; proj_dir(d, sizeof d); snprintf(cur_path, sizeof cur_path, "%s/%s", d, assets[i]); act(B_OPEN); }
        else if (has_ext(assets[i], ".fbx") || has_ext(assets[i], ".zip")) { char d[440]; proj_dir(d, sizeof d); snprintf(pending_import, sizeof pending_import, "%s/%s", d, assets[i]); }
        else set_msg("%.40s", assets[i]);
    }
}
static int in_view(int x, int y) { return x >= LB && x < W - RB && y >= TOP && y < VB; }
static void on_press(int x, int y, int b) {
    mx = x; my = y;
    if (dlg.open) { if (b == 1) dlg_press(x, y); return; }
    if (em_op) { if (b == 1) em_confirm(); else em_cancel(); return; }
    if (b != 1) { if (in_view(x, y)) { cam_drag = (mode2d || g_shift) ? 2 : 1; cam_lx = x; cam_ly = y; cam_rate = 22.f; orb_vy = orb_vp = 0; cam_mv_ms = now_ms(); } return; }
    if (menu_open >= 0) {
        for (int i = 0; i < ddn; i++) if (x >= ddb[i].x && x < ddb[i].x + ddb[i].w && y >= ddb[i].y && y < ddb[i].y + ddb[i].h) { menu_open = -1; act(ddb[i].id); return; }
        int onhdr = 0; for (int i = 0; i < nb; i++) if (((btns[i].id >= B_MENU && btns[i].id < B_MENU + 7) || btns[i].id == B_ADDL) && x >= btns[i].x && x < btns[i].x + btns[i].w && y >= btns[i].y && y < btns[i].y + btns[i].h) onhdr = 1;
        if (!onhdr) { menu_open = -1; return; }
    }
    int cid = -1; for (int i = 0; i < nb; i++) if (x >= btns[i].x && x < btns[i].x + btns[i].w && y >= btns[i].y && y < btns[i].y + btns[i].h) { cid = btns[i].id; break; }
    g_pid = cid;
    if (whats_open) { whats_open = 0; return; }
    if (fld_edit >= 0 && cid != B_FLD + fld_edit) scene_special(K_ENTER2);
    if (cid >= 0) {
        if (cid >= B_SL && cid < B_SL + 4) { sl_drag = cid - B_SL; slider_set(sl_drag, x); return; }
        if (cid == B_RULER) { int kd = tl_key_at(x, y); if (kd >= 0) { key_drag = kd; key_moved = 0; sc.sel = sc.k[kd].obj; ptime = sc.k[kd].t; anim_apply(); return; } scrub = 1; scrub_at(x, y); return; }
        if ((cid >= B_FLD && cid < B_FLD + 9) || (cid >= B_FLD + 10 && cid < B_FLD + 20)) { float *pv = fld_ptr(cid - B_FLD); if (pv) { fld_drag = cid - B_FLD; fld_x0 = x; fld_moved = 0; fld_v0 = *pv; } return; }
        if (cid == B_FLD + 9) { if (sc.sel >= 0) { fld_edit = 9; snprintf(fbuf, sizeof fbuf, "%s", sc.o[sc.sel].name); flen = (int)strlen(fbuf); } return; }
        act(cid); return;
    }
    if (graph_press(x, y)) return;
    if (in_view(x, y)) {
        if (g_edit_obj >= 0) { em_pick(x, y, g_shift); return; }
        int a = gizmo_hit((float)x, (float)y); if (a >= 0) { sc_push(); giz_axis = a; giz_act = a; giz_lx = x; giz_ly = y; if (gizmo_mode == 1 && !mode2d) giz_th = ring_nearest(a, (float)x, (float)y, NULL);
            { Obj *go = &sc.o[sc.sel >= 0 ? sc.sel : 0]; memcpy(giz_raw, gizmo_mode == 0 ? go->p : gizmo_mode == 1 ? go->r : go->s, 12); } return; }
        sc.sel = pick_at(x, y);
    }
}
static void on_motion(int x, int y) {
    mx = x; my = y;
    if (em_op) { em_apply(x, y); return; }
    if (gr_drag != -1) { graph_motion(x, y); return; }
    if (key_drag >= 0) { key_drag_to(x); return; }
    if (scrub) { scrub_at(x, y); return; }
    if (sl_drag >= 0) { slider_set(sl_drag, x); return; }
    if (fld_drag >= 0) {
        float *pv = fld_ptr(fld_drag); if (!pv) return;
        if (!fld_moved && abs(x - fld_x0) > 2) { fld_moved = 1; sc_push(); }
        if (fld_moved) { *pv = fld_v0 + (x - fld_x0) * fld_step(fld_drag); fld_clamp(fld_drag); } return;
    }
    if (giz_axis < 0 && !cam_drag && gz.valid && in_view(x, y)) giz_hover = gizmo_hit((float)x, (float)y); else if (giz_axis < 0) giz_hover = -1;
    if (giz_axis >= 0 && gz.valid && sc.sel >= 0) {
        int a = giz_axis; float mdx = (float)(x - giz_lx), mdy = (float)(y - giz_ly); giz_lx = x; giz_ly = y; Obj *o = &sc.o[sc.sel];
        float kpx = gz.len / (50.f * S);   /* đơn vị thế giới trên một điểm ảnh tại độ sâu của đối tượng */
        if (gizmo_mode == 1 && !mode2d) {   /* kéo dọc theo vòng: góc xoay theo hướng tiếp tuyến trên màn hình */
            float p0x, p0y, p1x, p1y, iv, e_ = .05f; ring_pt(a, giz_th, &p0x, &p0y, &iv); ring_pt(a, giz_th + e_, &p1x, &p1y, &iv);
            float tx = p1x - p0x, ty = p1y - p0y, t2 = tx * tx + ty * ty; if (t2 < 1e-4f) return;
            float dth = e_ * (mdx * tx + mdy * ty) / t2; if (dth > .5f) dth = .5f; if (dth < -.5f) dth = -.5f;
            giz_th += dth; giz_raw[a] += dth * 57.29578f; o->r[a] = snapv(giz_raw[a], 15.f);
        } else if (a == 3) {
            if (gizmo_mode == 2) { float f = 1.f + (mdx - mdy) * .006f; if (f < .2f) f = .2f; for (int k = 0; k < (mode2d ? 2 : 3); k++) o->s[k] *= f; memcpy(giz_raw, o->s, 12); }
            else {
                float v[3] = {0, 0, 0}, lv[3];
                if (mode2d) { v[0] = mdx * kpx; v[1] = -mdy * kpx; } else for (int k = 0; k < 3; k++) v[k] = ((k == 0 ? cam.rx : k == 1 ? cam.ry : cam.rz) * mdx - (k == 0 ? cam.ux : k == 1 ? cam.uy : cam.uz) * mdy) * kpx;
                if (o->parent >= 0) m3_inv_apply(&wm[o->parent], v, lv); else memcpy(lv, v, sizeof lv);
                for (int k = 0; k < 3; k++) { giz_raw[k] += lv[k]; o->p[k] = snapv(giz_raw[k], .25f); }
            }
        } else if (a >= 4) {   /* kéo trên mặt phẳng: giải mdx,mdy theo hai trục */
            int k = a - 4, u = (k + 1) % 3, w2 = (k + 2) % 3; float eax = (gz.ex[u] - gz.ox) / gz.len, eay = (gz.ey[u] - gz.oy) / gz.len, ebx = (gz.ex[w2] - gz.ox) / gz.len, eby = (gz.ey[w2] - gz.oy) / gz.len, det = eax * eby - eay * ebx;
            float na = hypotf(eax, eay), nb = hypotf(ebx, eby); if (na < 1e-3f || nb < 1e-3f || fabsf(det) < .2f * na * nb) return;
            float al = (mdx * eby - mdy * ebx) / det, be = (eax * mdy - eay * mdx) / det, v[3] = {0, 0, 0}, lv[3]; v[u] = al; v[w2] = be;
            if (o->parent >= 0) m3_inv_apply(&wm[o->parent], v, lv); else memcpy(lv, v, sizeof lv);
            for (int q = 0; q < 3; q++) { giz_raw[q] += lv[q]; o->p[q] = snapv(giz_raw[q], .25f); }
        } else {
            float dx = gz.ex[a] - gz.ox, dy = gz.ey[a] - gz.oy, l = hypotf(dx, dy); if (l < 1e-3f) return; dx /= l; dy /= l; float along = mdx * dx + mdy * dy;
            if (gizmo_mode == 0) {
                float pp = gz.ppu[a]; if (pp < 1e-4f) return; float v[3] = {0, 0, 0}, lv[3]; v[a] = along / pp;
                if (o->parent >= 0) m3_inv_apply(&wm[o->parent], v, lv); else memcpy(lv, v, sizeof lv);
                for (int k = 0; k < 3; k++) { giz_raw[k] += lv[k]; o->p[k] = snapv(giz_raw[k], .25f); }
            } else if (gizmo_mode == 1) o->r[a] += along * 0.6f;
            else { giz_raw[a] += along / (gz.ppu[a] > 1e-4f ? gz.ppu[a] : 50.f); o->s[a] = snapv(giz_raw[a], .1f); }
        }
        return;
    }
    if (cam_drag) {
        int dx = x - cam_lx, dy = y - cam_ly; cam_lx = x; cam_ly = y;
        cam_rate = 22.f;
        if (mode2d) { t_c2x -= dx / (40.f * S * t_z2d); t_c2y += dy / (40.f * S * t_z2d); }
        else if (cam_drag == 1) {
            t_yaw -= dx * 0.008f; t_pit += dy * 0.008f; if (t_pit > 1.5f) t_pit = 1.5f; if (t_pit < -1.5f) t_pit = -1.5f;
            double nw = now_ms(), se = (nw - cam_mv_ms) / 1000.0; cam_mv_ms = nw;
            if (se > 0.004) { float vy = -dx * 0.008f / (float)se, vp = dy * 0.008f / (float)se; orb_vy += (vy - orb_vy) * .4f; orb_vp += (vp - orb_vp) * .4f; }
        }
        else { float k = t_dist / cam.fpx; t_tx += (-cam.rx * dx + cam.ux * dy) * k; t_ty += (-cam.ry * dx + cam.uy * dy) * k; t_tz += (-cam.rz * dx + cam.uz * dy) * k; }
    }
}
static void on_release(int x, int y) {
    (void)x; (void)y;
    if (fld_drag >= 0) { if (fld_moved && autokey && sc.sel >= 0) key_set(sc.sel); if (!fld_moved) { float *pv = fld_ptr(fld_drag); if (pv) { fld_edit = fld_drag; snprintf(fbuf, sizeof fbuf, "%g", *pv); flen = (int)strlen(fbuf); } } fld_drag = -1; }
    if (autokey && giz_axis >= 0 && sc.sel >= 0) key_set(sc.sel);   /* Auto key: thả gizmo là ghi keyframe */
    gr_drag = -1; giz_axis = -1; giz_act = -1; cam_drag = 0; scrub = 0; key_drag = -1; sl_drag = -1; g_pid = -1;
}
/* 0.19.0: bay camera kiểu Unity - giữ chuột phải + W/A/S/D (tới/trái/lùi/phải), Q/E (xuống/lên), Shift = nhanh x3, lăn chuột (khi giữ chuột phải) = đổi tốc độ */
static float fly_speed = 1.f; static int fly_busy; static unsigned fly_keys;   /* fly_keys: bit W,A,S,D,Q,E đang giữ (theo sự kiện phím) */
static int fly_apply(double dt, int w, int a, int s, int d, int q, int e, int fast) {
    if (mode2d || !cam_drag || dlg.open || fld_edit >= 0) return 0; int fw = (w != 0) - (s != 0), rt = (d != 0) - (a != 0), up = (e != 0) - (q != 0); if (!fw && !rt && !up) return 0;
    float sp = (t_dist * .9f + 1.5f) * (fast ? 3.f : 1.f) * (float)dt * fly_speed;
    t_tx += (cam.fx * fw + cam.rx * rt) * sp; t_ty += (cam.fy * fw + cam.ry * rt + up) * sp; t_tz += (cam.fz * fw + cam.rz * rt) * sp; cam_rate = 30.f; return 1;
}
#ifdef GK_SDL3
static void fly_sc(int sc, int down) { int b = sc == SDL_SCANCODE_W ? 0 : sc == SDL_SCANCODE_A ? 1 : sc == SDL_SCANCODE_S ? 2 : sc == SDL_SCANCODE_D ? 3 : sc == SDL_SCANCODE_Q ? 4 : sc == SDL_SCANCODE_E ? 5 : -1; if (b < 0) return; if (down) fly_keys |= 1u << b; else fly_keys &= ~(1u << b); }
#endif
static void fly_key(int k, int down) { const char *m = "wasdqe"; for (int i = 0; i < 6; i++) if (k == m[i] || k == m[i] - 32) { if (down) fly_keys |= 1u << i; else fly_keys &= ~(1u << i); } }
static void on_wheel(int x, int y, float d) {
    if (cam_drag && !mode2d) { fly_speed *= d > 0 ? 1.25f : .8f; if (fly_speed < .1f) fly_speed = .1f; if (fly_speed > 20.f) fly_speed = 20.f; set_msg("FLY SPEED x%.1f", fly_speed); return; }
    if (x < LB && y >= TOP && y < VB && sc.n > hier_rows) { hier_off += d > 0 ? -3 : 3; if (hier_off > sc.n - hier_rows) hier_off = sc.n - hier_rows; if (hier_off < 0) hier_off = 0; return; }   /* cuộn danh sách đối tượng */
    if (x >= W - RB && y >= TOP && y < VB && g_insp_max && *g_insp_max > 0) { *g_insp_scroll += d > 0 ? -12 * S : 12 * S; if (*g_insp_scroll > *g_insp_max) *g_insp_scroll = *g_insp_max; if (*g_insp_scroll < 0) *g_insp_scroll = 0; return; }   /* cuộn Inspector */
    if (dlg.open || !in_view(x, y)) return;
    g_wheel = now_ms();
    if (d > 5) d = 5; if (d < -5) d = -5; cam_rate = 18.f;
    if (mode2d) {   /* thu phóng quanh con trỏ chuột */
        float oz = t_z2d, nz = oz * powf(1.1f, d); if (nz < 0.1f) nz = 0.1f; if (nz > 20) nz = 20;
        float k0 = 40.f * S * oz, k1 = 40.f * S * nz, wx = t_c2x + (mx - cam.cx) / k0, wy = t_c2y - (my - cam.cy) / k0;
        t_c2x = wx - (mx - cam.cx) / k1; t_c2y = wy + (my - cam.cy) / k1; t_z2d = nz;
    }
    else { t_dist *= powf(0.9f, d); if (t_dist < 0.5f) t_dist = 0.5f; if (t_dist > 200) t_dist = 200; }
}
static void on_key(int ctrl, int shift, int c) {
    if (whats_open) { whats_open = 0; return; }
    if (g_edit_obj >= 0 && em_key(ctrl, shift, c)) return;
    if (c >= 128 && c <= 135 && c != 134 && c != 135 && sc.sel >= 0) {   /* mũi tên: đẩy đối tượng; PgUp/PgDn: lên xuống */
        float st = ctrl ? .05f : shift ? 1.f : .25f, d[3] = {0, 0, 0}; Obj *o = &sc.o[sc.sel];
        if (c == 128) d[0] = -st; else if (c == 129) d[0] = st; else if (c == 130) d[mode2d ? 1 : 2] = mode2d ? st : -st; else if (c == 131) d[mode2d ? 1 : 2] = mode2d ? -st : st; else if (c == 132) d[1] = st; else d[1] = -st;
        sc_push(); for (int k = 0; k < 3; k++) o->p[k] += d[k]; if (autokey) key_set(sc.sel); return;
    }
    if (c == 134) { ptime = 0; anim_apply(); return; } if (c == 135) { ptime = dur; anim_apply(); return; }
    if ((c == ',' || c == '.') && !ctrl) { ptime = qtime(ptime + (c == '.' ? 1.f : -1.f) / fpsv); anim_apply(); return; }   /* c = ký tự thường ASCII; 127 = Delete */
    if (ctrl && (c == 'c' || c == 'v') && sc.sel >= 0) {   /* sao chép / dán tư thế (vị trí, xoay, co giãn) */
        Obj *o = &sc.o[sc.sel];
        if (c == 'c') { memcpy(pose_clip, o->p, 12); memcpy(pose_clip + 3, o->r, 12); memcpy(pose_clip + 6, o->s, 12); pose_has = 1; set_msg("POSE COPIED"); }
        else if (pose_has) { sc_push(); memcpy(o->p, pose_clip, 12); memcpy(o->r, pose_clip + 3, 12); memcpy(o->s, pose_clip + 6, 12); if (autokey) key_set(sc.sel); set_msg("POSE PASTED"); }
        return;
    }
    if (ctrl) { if (c == 'z') act(shift ? B_REDO : B_UNDO); else if (c == 'y') act(B_REDO); else if (c == 's') act(B_SAVE); else if (c == 'o') act(B_OPEN); else if (c == 'n') act(B_NEW); else if (c == 'e') act(B_PNG); else if (c == 'd') act(B_DUP); return; }
    switch (c) { case '1': case '2': case '3': case '4': if (!mode2d) { static const float VY[4] = {0.f, 1.5707963f, 0.f, .7f}, VP[4] = {0.f, 0.f, 1.5f, .45f}; t_yaw = VY[c - '1']; t_pit = VP[c - '1']; cam_rate = 8.f; orb_vy = orb_vp = 0; cam_commit(); set_msg("VIEW: %s", c == '1' ? "FRONT" : c == '2' ? "RIGHT" : c == '3' ? "TOP" : "PERSPECTIVE"); } break;
         case 9: act(B_EDIT); break;
         case '[': case ']': if (sc.n > 1) { sc.sel = c == '[' ? (sc.sel <= 0 ? sc.n - 1 : sc.sel - 1) : (sc.sel + 1) % sc.n; } break;
         case 'z': act(B_SHADE); break; case 'c': act(B_CAMV); break; case 'v': act(B_SPLIT); break;
         case 'h': if (sc.sel >= 0) { sc_push(); sc.o[sc.sel].active ^= 1; } break;
         case 'w': gizmo_mode = 0; break; case 'e': gizmo_mode = 1; break; case 'r': gizmo_mode = 2; break; case 'f': view_frame_sel(); break; case '0': fit(); break; case ' ': act(B_PLAY); break; case 'k': act(B_KEY); break; case 'p': act(B_RENDER); break; case 'm': act(B_INTERP); break; case 'a': act(B_AUTO); break; case 'n': act(B_DENOISE); break; case 127: act(B_DELO); break; }
}

/* ================= SDL3 ================= */
#ifdef GK_SDL3
static SDL_Window *g_win;
static void SDLCALL folder_cb(void *u, const char *const *l, int f) { (void)u; (void)f; if (l && l[0]) { snprintf(dlg.dir, sizeof dlg.dir, "%s", l[0]); dlg_check(); } }
static void pick_folder(void) { SDL_ShowOpenFolderDialog(folder_cb, NULL, g_win, dlg.dir, false); }
static void SDLCALL fbx_cb(void *u, const char *const *l, int f) { (void)u; (void)f; if (l && l[0]) snprintf(pending_import, sizeof pending_import, "%s", l[0]); }
static void pick_fbx(void) { static const SDL_DialogFileFilter ff[] = {{"FBX models", "fbx"}, {"All files", "*"}}; SDL_ShowOpenFileDialog(fbx_cb, NULL, g_win, ff, 2, NULL, false); }
static void pick_zip(void) { static const SDL_DialogFileFilter ff[] = {{"ZIP models", "zip"}, {"All files", "*"}}; SDL_ShowOpenFileDialog(fbx_cb, NULL, g_win, ff, 2, NULL, false); }
static int g_btn;
static int sdl_plgkey(SDL_Keycode k) {   /* SDL -> mã phím của plugin (chữ thường ASCII + 128.. cho phím đặc biệt) */
    if (k >= 32 && k < 127) return (int)k;
    switch (k) { case SDLK_ESCAPE: return 27; case SDLK_RETURN: return 10; case SDLK_TAB: return 9; case SDLK_LEFT: return 128; case SDLK_RIGHT: return 129; case SDLK_UP: return 130; case SDLK_DOWN: return 131; case SDLK_PAGEUP: return 132; case SDLK_PAGEDOWN: return 133; case SDLK_LSHIFT: case SDLK_RSHIFT: return 200; case SDLK_LCTRL: case SDLK_RCTRL: return 201; default: return 0; }
}
static int in_vp(int x, int y) { return x >= LB && x < W - RB && y >= TOP && y < VB; }
static int sdl_event(const SDL_Event *ep, float sx, float sy, int *run) {   /* trả về 1 nếu sự kiện có thể làm đổi khung nhìn 3D */
    const SDL_Event e = *ep; int dirty = 1;
    switch (e.type) {
        case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: *run = 0; break;
        case SDL_EVENT_MOUSE_MOTION: { g_ctrl = (SDL_GetModState() & SDL_KMOD_CTRL) != 0; int px = mx, py = my, nx = (int)(e.motion.x * sx), ny = (int)(e.motion.y * sy); g_shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0; if (g_play && plg_mouse_event(GK_EV_MOVE, nx, ny, 0, 0, g_shift, g_ctrl)) { mx = nx; my = ny; dirty = 1; break; } on_motion(nx, ny); dirty = g_btn > 0 || in_vp(px, py) || in_vp(nx, ny); break; }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: g_btn++; g_shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0; g_ctrl = (SDL_GetModState() & SDL_KMOD_CTRL) != 0; { int bx = (int)(e.button.x * sx), by = (int)(e.button.y * sy), bb = e.button.button == SDL_BUTTON_LEFT ? 1 : 2; if (!(g_play && plg_mouse_event(GK_EV_DOWN, bx, by, bb, 0, g_shift, g_ctrl))) on_press(bx, by, bb); } break;
        case SDL_EVENT_MOUSE_BUTTON_UP: if (g_btn > 0) g_btn--; { int bx = (int)(e.button.x * sx), by = (int)(e.button.y * sy); if (g_play) plg_mouse_event(GK_EV_UP, bx, by, e.button.button == SDL_BUTTON_LEFT ? 1 : 2, 0, g_shift, g_ctrl); on_release(bx, by); } break;
        case SDL_EVENT_MOUSE_WHEEL: if (g_play && plg_mouse_event(GK_EV_WHEEL, mx, my, 0, e.wheel.y, g_shift, g_ctrl)) break; on_wheel(mx, my, e.wheel.y); break;
        case SDL_EVENT_DROP_FILE: if (e.drop.data && !g_play) snprintf(pending_import, sizeof pending_import, "%s", e.drop.data); break;
        case SDL_EVENT_TEXT_INPUT: if (dlg.open) dlg_text(e.text.text); else if (fld_edit >= 0) scene_text(e.text.text); break;
        case SDL_EVENT_KEY_UP: if (g_play) { plg_key_event(sdl_plgkey(e.key.key), 0); break; } fly_key((int)e.key.key, 0); fly_sc((int)e.key.scancode, 0); break;
        case SDL_EVENT_KEY_DOWN: { SDL_Keycode k = e.key.key;
            if (k == SDLK_F5 && !dlg.open && fld_edit < 0) { if (!e.key.repeat) plg_play(!g_play); break; }
            if (g_play) { if (!e.key.repeat) { int pc = sdl_plgkey(k); if (!plg_key_event(pc, 1) && pc == 27) plg_play(0); } break; }
            fly_key((int)k, 1); fly_sc((int)e.key.scancode, 1);
            if (dlg.open) { if (k == SDLK_BACKSPACE) dlg_special(K_BACK); else if (k == SDLK_RETURN) dlg_special(K_ENTER); else if (k == SDLK_ESCAPE) dlg_special(K_ESC); else if (k == SDLK_TAB) dlg_special(K_TAB); break; }
            if (fld_edit >= 0) { if (k == SDLK_BACKSPACE) scene_special(K_BACK2); else if (k == SDLK_RETURN) scene_special(K_ENTER2); else if (k == SDLK_ESCAPE) { fld_edit = -1; } break; }
            if (k == SDLK_DELETE) { on_key(0, 0, 127); break; }
            if (k == SDLK_RETURN) { on_key(0, 0, 10); break; }
            if (k == SDLK_ESCAPE) { on_key(0, 0, 27); break; }
            if (k == SDLK_TAB) { on_key(0, (e.key.mod & SDL_KMOD_SHIFT) != 0, 9); break; }
            { int vk = k == SDLK_LEFT ? 128 : k == SDLK_RIGHT ? 129 : k == SDLK_UP ? 130 : k == SDLK_DOWN ? 131 : k == SDLK_PAGEUP ? 132 : k == SDLK_PAGEDOWN ? 133 : k == SDLK_HOME ? 134 : k == SDLK_END ? 135 : 0;
              if (vk) { on_key((e.key.mod & SDL_KMOD_CTRL) != 0, (e.key.mod & SDL_KMOD_SHIFT) != 0, vk); break; } }
            if (cam_drag && !mode2d && (k == 'w' || k == 'a' || k == 's' || k == 'd' || k == 'q' || k == 'e' || e.key.scancode == SDL_SCANCODE_W || e.key.scancode == SDL_SCANCODE_A || e.key.scancode == SDL_SCANCODE_S || e.key.scancode == SDL_SCANCODE_D || e.key.scancode == SDL_SCANCODE_Q || e.key.scancode == SDL_SCANCODE_E)) break;   /* đang giữ chuột phải: WASDQE là phím bay, không phải phím tắt công cụ */
            if (k > 31 && k < 127) on_key((e.key.mod & SDL_KMOD_CTRL) != 0, (e.key.mod & SDL_KMOD_SHIFT) != 0, (int)k); break; }
        case SDL_EVENT_WINDOW_FOCUS_LOST: fly_keys = 0; memset(plg_keys, 0, sizeof plg_keys); dirty = 1; break;
        default: dirty = e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST; break;
    }
    return dirty;
}
/* 0.17.0: tự lưu bản dự phòng "<tên>.autosave.gkproj" cạnh tệp dự án mỗi 60 giây nếu cảnh đã đổi */
static void autosave_tick(void) {
    static unsigned last_gen; static Uint64 last_t;
    if (g_play) return;
    Uint64 now = SDL_GetTicks(); if (now - last_t < 60000) return; last_t = now;
    if (g_gen == last_gen) return;
    char p[560]; snprintf(p, sizeof p, "%.500s", cur_path); char *d = strrchr(p, '.'); char *sl = strrchr(p, '/');
    if (d && (!sl || d > sl)) *d = 0; strncat(p, ".autosave.gkproj", sizeof p - strlen(p) - 1);
    scene_to_ext(); if (doc_save(p, key4)) { last_gen = g_gen; set_msg("AUTOSAVED"); }
}
static int run_sdl(void) {
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("GK KeyFL Editor", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, NULL) : NULL; if (!ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    g_win = win; SDL_StartTextInput(win); { const char *vs = getenv("GK_VSYNC"); SDL_SetRenderVSync(ren, vs && atoi(vs) > 0 ? 1 : 0); }   /* mặc định tắt vsync, tự giữ nhịp theo GK_FPS (240) */
     SDL_Texture *tex = NULL; int tw = 0, th = 0, run = 1, first = 1; float sx = 1, sy = 1, fx = 1;
    fb_resize(1280, 720); fit(); cam_sync(); g_gui = 1; whats_open = 1;
    if (g_render < 0) { g_render = gpu_init() && !G.soft ? R_GPU : R_CPU; set_msg(g_render == R_GPU ? "GPU: %.60s" : "RENDER: CPU (P TO SWITCH)", G.name); }
    while (run) {
        int pw = 0, ph = 0, ww = 0, wh = 0; SDL_GetWindowSizeInPixels(win, &pw, &ph); SDL_GetWindowSize(win, &ww, &wh);
        if (pw > 0 && ph > 0 && (pw != W || ph != H)) fb_resize(pw, ph);
        sx = ww > 0 ? (float)pw / ww : 1; sy = wh > 0 ? (float)ph / wh : 1; (void)fx;
        static int flytest = -1; if (flytest < 0) flytest = getenv("GK_FLYTEST") != NULL;
        if (flytest) { static int fr; fr++; SDL_Event ev; SDL_zero(ev);
            if (fr == 6) { ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN; ev.button.button = SDL_BUTTON_RIGHT; ev.button.x = (float)(LB + 100); ev.button.y = (float)(TOP + 100); SDL_PushEvent(&ev); }
            if (fr == 9) { ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = SDLK_W; SDL_PushEvent(&ev); }
            if (fr % 5 == 0) fprintf(stderr, "[flytest] frame %d cam_drag=%d keys=%u fly_busy=%d target=(%.2f %.2f %.2f) cur=(%.2f %.2f %.2f)\n", fr, cam_drag, fly_keys, fly_busy, t_tx, t_ty, t_tz, ctx_, cty_, ctz_);
            if (fr == 60) run = 0; }
        static int ptest = -1; if (ptest < 0) ptest = getenv("GK_PLAYTEST") != NULL;
        if (ptest) {   /* GK_PLAYTEST=1: đẩy sự kiện SDL thật (F5, phím D, kéo chuột) rồi kiểm tra plugin - dùng với SDL_VIDEODRIVER=offscreen */
            static int fr, okc, bad; static float p0[3], c0[3]; static int px_, py_; SDL_Event ev; SDL_zero(ev); fr++; whats_open = 0;
#define PT(c, msg) do { if (c) { okc++; fprintf(stderr, "[playtest] ok   %s\n", msg); } else { bad++; fprintf(stderr, "[playtest] FAIL %s\n", msg); } } while (0)
            if (fr == 3) { ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = SDLK_F5; SDL_PushEvent(&ev); }
            if (fr == 6) { PT(g_play && h_obj_find("Player") >= 0, "F5 enters Play and the character is built"); h_obj_get(h_obj_find("Player"), GK_WPOS, p0); ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = SDLK_D; SDL_PushEvent(&ev); }
            if (fr == 26) { float q[3]; h_obj_get(h_obj_find("Player"), GK_WPOS, q); PT(hypotf(q[0] - p0[0], q[2] - p0[2]) > 1.f, "holding D moves the character"); ev.type = SDL_EVENT_KEY_UP; ev.key.key = SDLK_D; SDL_PushEvent(&ev); }
            if (fr == 30) { float cw[3]; int cb = h_obj_find("Cube"); h_obj_get(cb, GK_WPOS, c0); memcpy(cw, c0, 12); float sx_, sy_, iv_; project(cw, &sx_, &sy_, &iv_); px_ = (int)sx_; py_ = (int)sy_;
                ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN; ev.button.button = SDL_BUTTON_LEFT; ev.button.down = true; ev.button.x = px_ / sx; ev.button.y = py_ / sy; SDL_PushEvent(&ev); }
            if (fr >= 32 && fr <= 38) { ev.type = SDL_EVENT_MOUSE_MOTION; ev.motion.x = (px_ + (fr - 31) * 14) / sx; ev.motion.y = py_ / sy; SDL_PushEvent(&ev); }
            if (fr == 42) { float q[3]; h_obj_get(h_obj_find("Cube"), GK_WPOS, q); PT(hypotf(q[0] - c0[0], q[2] - c0[2]) > .5f && q[1] > .55f, "mouse drag lifts and moves the cube"); ev.type = SDL_EVENT_MOUSE_BUTTON_UP; ev.button.button = SDL_BUTTON_LEFT; ev.button.x = (px_ + 98) / sx; ev.button.y = py_ / sy; SDL_PushEvent(&ev); }
            if (fr == 70) { float q[3]; h_obj_get(h_obj_find("Cube"), GK_WPOS, q); PT(fabsf(q[1] - .5f) < .03f, "drop: cube settles back on the floor"); ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = SDLK_ESCAPE; SDL_PushEvent(&ev); }
            if (fr == 74) { PT(!g_play && sc.n == 6 && fabsf(sc.o[2].p[0] - c0[0] + 0) > -1e9f && h_obj_find("Player") < 0, "Esc stops Play and the scene is restored"); fprintf(stderr, "[playtest] %s (%d ok, %d failed)\n", bad ? "FAILED" : "PASSED", okc, bad); run = 0; }
#undef PT
        }
        { static int ti_on = 1; int want = dlg.open || fld_edit >= 0; if (want != ti_on) { if (want) SDL_StartTextInput(win); else SDL_StopTextInput(win); ti_on = want; } }   /* bộ gõ (IME) chỉ bật khi đang gõ vào ô nhập: nếu không nó nuốt phím W/A/S/D/Q/E */
        { static double fly_t; double nw = now_ms(), dt = fly_t > 0 ? (nw - fly_t) / 1000.0 : 0; fly_t = nw; if (dt > .1) dt = .1; fly_busy = 0;
          if (cam_drag && !mode2d) { fly_busy = fly_apply(dt, fly_keys & 1, fly_keys & 2, fly_keys & 4, fly_keys & 8, fly_keys & 16, fly_keys & 32, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0); } }
        SDL_Event e; int any = 0, d3 = 0, busy = first || fly_busy || playing || g_play || g_busy || cam_moving || msg_ttl > 0 || pending_import[0] || sk_pending || ((g_pt_pending || g_lowres) && !dlg.open);
        if (!busy) { if (!SDL_WaitEventTimeout(&e, 500)) continue; any = 1; g_ui_dirty = 1; d3 |= sdl_event(&e, sx, sy, &run); }   /* đứng yên: không vẽ lại, không tốn CPU */
        while (SDL_PollEvent(&e)) { any = 1; if (!((e.type == SDL_EVENT_MOUSE_MOTION && cam_drag) || e.type == SDL_EVENT_MOUSE_WHEEL)) g_ui_dirty = 1; d3 |= sdl_event(&e, sx, sy, &run); }
        (void)any; autosave_tick(); first = 0; d3 |= cam_moving | g_play; vp_reuse = !d3 && !playing; g_vpc = 1;
        static int spin = -1; static double pf_ui, pf_pr, pf_t0; static int pf_n; if (spin < 0) spin = getenv("GK_SPIN") != NULL;
        if (spin) { whats_open = 0; dlg.open = 0; if (getenv("GK_SPIN") && atoi(getenv("GK_SPIN")) == 2) { lt.cloud = .7f; t_pit = .0f; } t_yaw += .04f; if (cam_drag == 0) cam_mv_ms = now_ms(); }   /* GK_SPIN=1: tự xoay camera để đo hiệu năng, in số liệu mỗi giây */
        double pf_a = now_ms(); ui_draw(); pf_ui += now_ms() - pf_a;
        if (!tex || tw != W || th != H) { g_up_full = 1; if (tex) SDL_DestroyTexture(tex); tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, W, H); tw = W; th = H; }
        { double pf_b = now_ms(); if (tex) { if (g_up_full) SDL_UpdateTexture(tex, NULL, fb, W * 4); else { SDL_Rect ur = {LB, TOP, W - RB - LB, VB - TOP}; if (ur.x < 0) ur.x = 0; if (ur.y < 0) ur.y = 0; if (ur.x + ur.w > W) ur.w = W - ur.x; if (ur.y + ur.h > H) ur.h = H - ur.y; SDL_UpdateTexture(tex, &ur, (const Uint8 *)fb + ((size_t)ur.y * W + ur.x) * 4, W * 4); } SDL_RenderClear(ren); SDL_RenderTexture(ren, tex, NULL, NULL); SDL_RenderPresent(ren); } pf_pr += now_ms() - pf_b; pf_n++;
          if (spin && now_ms() - pf_t0 > 1000) { if (pf_t0 > 0) fprintf(stderr, "[spin] %.0f fps  ui_draw %.2f ms (viewport %.2f, sky %.2f, 3D %.2f)  upload+present %.2f ms  %s\n", pf_n * 1000.0 / (now_ms() - pf_t0), pf_ui / pf_n, g_pf_vp / pf_n, g_pf_sky / pf_n, g_ms3d, pf_pr / pf_n, RNAME[g_render]); pf_t0 = now_ms(); pf_ui = pf_pr = 0; g_pf_vp = g_pf_sky = 0; pf_n = 0; } }
        {   /* giữ nhịp đúng GK_FPS (mặc định 240): ngủ phần lớn, chờ chính xác phần còn lại; FPS thật = trung bình trượt của khoảng cách giữa hai khung */
            static Uint64 next_ns, last_ns; static double fps_ema; static int tgt; if (!tgt) { const char *e = getenv("GK_FPS"); tgt = e && atoi(e) >= 10 ? atoi(e) : 240; if (tgt > 1000) tgt = 1000; }
            Uint64 per = 1000000000ull / (Uint64)tgt, nowns = SDL_GetTicksNS();
            if (g_busy || g_lowres || playing || g_play || cam_moving || g_pt_pending) {
                if (next_ns > nowns) SDL_DelayPrecise(next_ns - nowns); nowns = SDL_GetTicksNS();
                next_ns = (next_ns && nowns < next_ns + per * 4) ? next_ns + per : nowns + per;
                if (last_ns && nowns > last_ns) { double inst = 1e9 / (double)(nowns - last_ns); fps_ema = fps_ema > 0 ? fps_ema * .9 + inst * .1 : inst; g_fps = (float)fps_ema; } last_ns = nowns;
            } else { next_ns = 0; last_ns = 0; fps_ema = 0; g_fps = 0; }
        }
    }
    plg_unload_all(); if (tex) SDL_DestroyTexture(tex); SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit(); return 0;
}
#else
static void pick_folder(void) { set_msg("FOLDER PICKER NEEDS WINDOW"); }
static void pick_fbx(void) { set_msg("USE: --import FILE.FBX"); }
static void pick_zip(void) { set_msg("USE: --import FILE.ZIP"); }
#endif

/* ================= chế độ không màn hình ================= */
static u32 doc_hash(void) { u32 *t = malloc((size_t)D.w * D.h * 4); flatten(t, 0); u32 h = 2166136261u; for (size_t i = 0; i < (size_t)D.w * D.h; i++) { h ^= t[i]; h *= 16777619u; } free(t); return h; }
static void demo_draw(void) {   /* cảnh mẫu có hoạt ảnh để chụp ảnh */
    if (nmesh) { btab = 0; return; }   /* có mesh nhập vào: không dựng hoạt ảnh mẫu */
    int o = sc.sel; if (o < 0) return; Obj *ob = &sc.o[o]; float x0 = ob->p[0], y0 = ob->p[1];
    ptime = 0; key_set(o); ptime = 2; ob->p[0] = x0 + 2; ob->p[1] = y0 + 1; key_set(o); ptime = 4; ob->p[0] = x0; ob->p[1] = y0; ob->r[1] = 90; ob->r[2] = 45; key_set(o);
    ptime = 1.3f; anim_apply(); btab = 1; set_msg("SCENE READY");
}
static int selftest(void) {
    int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
    doc_new(64, 48); D.cur = 1; push_undo(); draw_line(2, 2, 60, 40, 3, 0xffff0000u, 0); push_undo(); draw_rect(10, 10, 50, 30, 2, 0xff0000ffu); push_undo(); flood(20, 20, 0xff00ff00u);
    u32 h1 = doc_hash(); CHECK(do_undo(0)); u32 h2 = doc_hash(); CHECK(h1 != h2); CHECK(do_undo(1)); CHECK(doc_hash() == h1);
    CHECK(doc_save("/tmp/t1.gkproj", NULL)); CHECK(doc_load("/tmp/t1.gkproj", NULL) == 0); CHECK(doc_hash() == h1 && D.n == 2 && D.w == 64);
    D.ext = malloc(sizeof(Chunk)); memcpy(D.ext[0].type, "KEYF", 4); D.ext[0].len = 5; D.ext[0].data = malloc(5); memcpy(D.ext[0].data, "hello", 5); D.next = 1;
    CHECK(doc_save("/tmp/t2.gkproj", "ab12")); CHECK(doc_load("/tmp/t2.gkproj", NULL) == 3); CHECK(doc_load("/tmp/t2.gkproj", "zzzz") == 3);
    doc_new(8, 8); CHECK(doc_load("/tmp/t2.gkproj", "ab12") == 0); CHECK(doc_hash() == h1 && D.next == 1 && !memcmp(D.ext[0].data, "hello", 5));
    CHECK(doc_save("/tmp/t3.gkproj", NULL)); CHECK(doc_load("/tmp/t3.gkproj", NULL) == 0 && D.next == 1);
    CHECK(doc_load("/tmp/nonexistent.gkproj", NULL) == 1); CHECK(export_png("/tmp/t1.png"));
    FILE *f = fopen("/tmp/bad.gkproj", "wb"); fputs("GKPJ garbage garbage garbage", f); fclose(f); CHECK(doc_load("/tmp/bad.gkproj", NULL) == 2);
    remove("/tmp/gkdlg/TST.gkproj"); snprintf(dlg.dir, sizeof dlg.dir, "/tmp/gkdlg"); dlg_open(); dlg.tpl = 1; dlg.res = 3; dlg.ar = 1; dlg.fps = 2;
    dlg_text("TST"); CHECK(dlg.ok); CHECK(dlg_create()); CHECK(!dlg.open && mode2d == 1 && sc.n == 4 && D.next >= 2 && !memcmp(D.ext[0].type, "TMPL", 4));
    CHECK(file_exists("/tmp/gkdlg/TST.gkproj")); dlg_open(); dlg_text("TST"); CHECK(!dlg.ok); dlg_special(K_ESC); CHECK(!dlg.open);
    dlg.res = 0; dlg.ar = 0; { int w, h; CHECK(dlg_size(&w, &h) == 1 && w == 2160 && h == 3840); dlg.ar = 1; CHECK(dlg_size(&w, &h) == 1 && w == 3840 && h == 2160); }
    dlg_open(); dlg_text("a/b"); CHECK(dlg.nlen == 2); dlg.open = 0;
    snprintf(cur_path, sizeof cur_path, "/tmp/gkdlg/TST.gkproj"); scan_assets(); CHECK(nassets >= 1 && !strcmp(assets[0], "TST.gkproj"));
    { char tv[32]; CHECK(tmpl_get("template", tv, sizeof tv) && !strcmp(tv, "2D-ONPN")); CHECK(tmpl_get("fps", tv, sizeof tv) && !strcmp(tv, "60")); CHECK(!tmpl_get("nope", tv, sizeof tv)); }
    { const MI *it; CHECK(menu_get(0, &it) == 8 && menu_get(2, &it) == 7 && menu_get(1, &it) == 4 + 9 && menu_get(7, &it) == 9); }
    /* xuất hoạt ảnh: khung đếm đúng, ptime được khôi phục */
    mode2d = 0; default_scene(); dur = 1; fpsv = 10; ptime = 0.3f; sc.nk = 0; sc.sel = 2; key_set(2); ptime = 1; sc.o[2].p[0] = 4; key_set(2); ptime = 0.3f; fb_resize(64, 48);
    CHECK(export_anim("/tmp/gkanim", 0, 0, 64, 48) == 11); CHECK(fabsf(ptime - 0.3f) < 1e-5f); CHECK(file_exists("/tmp/gkanim_0000.png") && file_exists("/tmp/gkanim_0010.png") && !file_exists("/tmp/gkanim_0011.png"));
    /* texture + UV + ZIP: giải ảnh png, khứ hồi tệp, đọc ZIP (deflate) */
    { static const u8 PNG2[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,2,0,0,0,253,212,154,115,0,0,0,18,73,68,65,84,120,156,99,248,207,192,192,0,194,12,255,129,0,0,31,238,5,251,11,217,104,139,0,0,0,0,73,69,78,68,174,66,96,130}, ZIP[] = {80,75,3,4,20,0,0,0,8,0,56,172,137,93,70,136,32,112,19,0,0,0,224,1,0,0,11,0,0,0,100,47,104,101,108,108,111,46,116,120,116,203,72,205,201,201,87,40,207,47,202,73,81,200,24,101,15,59,54,0,80,75,1,2,20,3,20,0,0,0,8,0,56,172,137,93,70,136,32,112,19,0,0,0,224,1,0,0,11,0,0,0,0,0,0,0,0,0,0,0,128,1,0,0,0,0,100,47,104,101,108,108,111,46,116,120,116,80,75,5,6,0,0,0,0,1,0,1,0,57,0,0,0,60,0,0,0,0,0};
      int ti = tex_add("t.png", PNG2, sizeof PNG2); CHECK(ti >= 0 && TX[ti].w == 2 && TX[ti].nm == 2); float tc[4]; tex_sample(&TX[ti], .25f, .75f, 0, tc); CHECK(tc[0] > .9f && tc[1] < .1f && tc[2] < .1f);   /* (0.25,0.75) -> góc trên-trái ảnh (v lật) = đỏ */
      ZE *ze; int nz = zip_open(ZIP, sizeof ZIP, &ze); CHECK(nz == 1 && !strcmp(ze[0].name, "d/hello.txt")); size_t zn; u8 *zd = nz == 1 ? zip_get(ZIP, sizeof ZIP, &ze[0], &zn) : NULL; CHECK(zd && zn == 480 && !memcmp(zd, "hello world hello", 17)); free(zd); free(ze);
      mesh_lib_clear(); mesh_gen++; ti = tex_add("t.png", PNG2, sizeof PNG2); float *v = malloc(36); int *t = malloc(12); float vv[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0}; memcpy(v, vv, 36); t[0] = 0; t[1] = 1; t[2] = 2;
      int mi = mesh_add("tri", v, 3, t, 1); CHECK(mi == 0); MUV[MESH0] = malloc(24); for (int k = 0; k < 6; k++) MUV[MESH0][k] = k * .1f; MTs[MESH0] = calloc(2, 1); MNS[MESH0] = 2; MSL[MESH0][0].col = 0xff112233u; MSL[MESH0][0].tex = ti; MSL[MESH0][1].col = 0xff445566u; MSL[MESH0][1].tex = -1;
      meshes_to_ext(); mesh_lib_clear(); CHECK(nmesh == 0 && ntex == 0); meshes_from_ext();
      CHECK(nmesh == 1 && ntex == 1 && TX[0].w == 2 && MUV[MESH0] && fabsf(MUV[MESH0][5] - .5f) < 1e-6f && MNS[MESH0] == 2 && MSL[MESH0][0].col == 0xff112233u && MSL[MESH0][0].tex == 0 && MSL[MESH0][1].tex == -1 && MTs[MESH0]);
      mesh_lib_clear(); meshes_to_ext(); }
    /* cảnh 3D: dựng, khứ hồi tệp, hoàn tác, vẽ, chọn, xoá/đổi cha */
    mode2d = 0; default_scene(); CHECK(sc.n == 6); world_all(); CHECK(vis[2] && fabsf(wm[2].m[7] - .5f) < 1e-5f);
    sc_push(); sc.o[2].p[0] = 3; CHECK(sc_undo(0) && sc.o[2].p[0] == 0); CHECK(sc_undo(1) && sc.o[2].p[0] == 3); sc.o[2].p[0] = 0;
    sc.o[3].r[1] = 90; sc.o[3].parent = 2; scene_to_ext(); { Scene bak = sc; memset(&sc, 0, sizeof sc); scene_from_ext(); CHECK(sc.n == 6 && !strcmp(sc.o[3].name, "Sphere") && sc.o[3].parent == 2 && fabsf(sc.o[3].r[1] - 90) < 1e-4f && sc.o[2].col == bak.o[2].col); }
    { float v[3] = {1, 0, 0}, o[3]; M4 w = m4_trs((float[]){0, 0, 0}, (float[]){0, 90, 0}, (float[]){2, 2, 2}); m3_inv_apply(&w, v, o); CHECK(fabsf(o[0]) < 1e-4f && fabsf(fabsf(o[2]) - .5f) < 1e-4f); }
    mode2d = 0;   /* chunk TMPL còn lại từ bài thử hộp thoại là 2D */
    fb_resize(1280, 720); fit(); sc.sel = -1; sc.o[3].parent = 0; draw_scene(LB, TOP, W - RB, VB); CHECK(pick_at((LB + W - RB) / 2, (TOP + VB) / 2) == 2); CHECK(stat_tris > 100);
    sc.sel = 1; del_obj(1); CHECK(sc.n == 5 && sc.o[1].parent == 0 && !strcmp(sc.o[1].name, "Cube")); CHECK(dup_obj(1) == 5 && sc.n == 6); CHECK(add_obj(SH_SPHERE) == 6 && sc.n == 7);
    mode2d = 1; default_scene(); fit(); draw_scene(LB, TOP, W - RB, VB); CHECK(pick_at(cam.cx + (int)(1.6f * cam.ppu), cam.cy) == 2);
    /* hoạt ảnh keyframe */
    mode2d = 1; default_scene(); sc.o[1].alpha = .5f; sc.o[1].grad = .75f; sc.o[2].shape = SH_HEART; scene_to_ext(); memset(&sc, 0, sizeof sc); scene_from_ext(); CHECK(fabsf(sc.o[1].alpha - .5f) < 1e-4f && fabsf(sc.o[1].grad - .75f) < 1e-4f && sc.o[2].shape == SH_HEART); mode2d = 0; default_scene();   /* 2D: alpha/gradient/hình mới lưu và mở lại đúng */
    mode2d = 0; default_scene(); fpsv = 30; dur = 5; sc.sel = 2; ptime = 0; key_set(2); ptime = 2; sc.o[2].p[0] = 4; key_set(2);
    CHECK(sc.nk == 2); ptime = 1; anim_apply(); CHECK(fabsf(sc.o[2].p[0] - 2) < 1e-4f); ptime = 3; anim_apply(); CHECK(fabsf(sc.o[2].p[0] - 4) < 1e-4f);
    ptime = 2; key_set(2); CHECK(sc.nk == 2); CHECK(key_del(2) && sc.nk == 1 && !key_del(2)); CHECK(sc_undo(0) && sc.nk == 2);
    scene_to_ext(); memset(&sc, 0, sizeof sc); scene_from_ext(); mode2d = 0; CHECK(sc.nk == 2 && fabsf(dur - 5) < 1e-4f); fpsv = 30;
    sc.sel = 1; CHECK(dup_obj(2) == 6 && sc.nk == 4); del_obj(1); CHECK(sc.k[0].obj == 1 && sc.nk == 4);
    /* ánh sáng: bóng đổ làm tối, lưu/đọc */
    mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); { unsigned long s1 = 0, s0 = 0;
        lt.shadows = 1; draw_scene(LB, TOP, W - RB, VB); for (int y = TOP; y < VB; y++) for (int x = LB; x < W - RB; x++) s1 += fb[(size_t)y * W + x] >> 8 & 255;
        lt.shadows = 0; draw_scene(LB, TOP, W - RB, VB); for (int y = TOP; y < VB; y++) for (int x = LB; x < W - RB; x++) s0 += fb[(size_t)y * W + x] >> 8 & 255;
        CHECK(s1 < s0); }
    lt.shadows = 1; lt.inten = 1.5f; lt.yaw = 2.0f; scene_to_ext(); lt = (Light){0, 1, 0, 0, 0, 0, 0}; scene_from_ext(); mode2d = 0;
    CHECK(fabsf(lt.inten - 1.5f) < 1e-4f && fabsf(lt.yaw - 2.0f) < 1e-4f && lt.shadows == 1);
    /* đèn điểm + vật liệu */
    mode2d = 0; default_scene(); CHECK(sc.n == 6 && sc.o[5].shape == SH_LIGHT); fb_resize(1280, 720); fit(); { unsigned long a = 0, b2 = 0;
        draw_scene(LB, TOP, W - RB, VB); for (int y = TOP; y < VB; y++) for (int x = LB; x < W - RB; x++) a += fb[(size_t)y * W + x] >> 8 & 255;
        sc.o[5].active = 0; draw_scene(LB, TOP, W - RB, VB); for (int y = TOP; y < VB; y++) for (int x = LB; x < W - RB; x++) b2 += fb[(size_t)y * W + x] >> 8 & 255;
        CHECK(a > b2); }
    default_scene(); sc.o[2].spec = .8f; sc.o[2].emit = .3f; sc.o[2].metal = .6f; sc.o[5].inten = 3.f; scene_to_ext(); memset(&sc, 0, sizeof sc); scene_from_ext(); mode2d = 0;
    CHECK(fabsf(sc.o[2].metal - .6f) < 1e-4f && fabsf(sc.o[2].spec - .8f) < 1e-4f && fabsf(sc.o[2].emit - .3f) < 1e-4f && fabsf(sc.o[5].inten - 3.f) < 1e-4f && sc.o[5].shape == SH_LIGHT && sc.o[1].spec == 0);
    mode2d = 0; default_scene();
    /* 0.17.0: loại mặt sau: mesh kín dựng sẵn được nhận ra, hướng ngoài đúng; mặt phẳng (hở) thì không */
    { for (int shp = 0; shp < 2; shp++) { int m = shp ? SH_SPHERE : SH_CUBE; u8 *cl = cull_build(m); CHECK(cl != NULL);
        if (cl) { int ok = 1, nc = 0; for (int tt = 0; tt < MNT[m]; tt++) if (cl[tt]) { nc++; const float *a = &MVp[m][3 * MTp[m][3 * tt]], *b = &MVp[m][3 * MTp[m][3 * tt + 1]], *c = &MVp[m][3 * MTp[m][3 * tt + 2]];
            float gx = (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), gy = (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]), gz = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
            float cx = a[0] + b[0] + c[0], cy = a[1] + b[1] + c[1], cz = a[2] + b[2] + c[2]; float o = (cl[tt] == 1 ? 1.f : -1.f) * (gx * cx + gy * cy + gz * cz); if (o <= 0) { ok = 0; } }
          CHECK(ok && nc >= MNT[m] - 24); }
        free(cl); }
      u8 *pl = cull_build(SH_PLANE); CHECK(pl == NULL); free(pl); }
    /* 0.17.0: easing theo từng key (Constant, Ease In/Out, Bezier), lưu/đọc, tương thích tệp cũ */
    mode2d = 0; default_scene(); fpsv = 30; dur = 4; sc.sel = 2; sc.nk = 0; interp_smooth = 1;
    sc.k[0] = (Key){2, 0, {0, 0, 0, 0, 0, 0, 1, 1, 1}}; sc.k[1] = (Key){2, 2, {4, 0, 0, 0, 0, 0, 1, 1, 1}}; sc.k[2] = (Key){2, 4, {4, 0, 0, 0, 0, 0, 1, 1, 1}}; sc.nk = 3;
    { float v[9]; sc.k[0].ip = 2; anim_eval(2, 1.f, v); CHECK(fabsf(v[0]) < 1e-5f); anim_eval(2, 2.f, v); CHECK(fabsf(v[0] - 4) < 1e-5f);
      sc.k[0].ip = 4; anim_eval(2, 1.f, v); CHECK(fabsf(v[0] - 4 * .125f) < 1e-4f);   /* Ease In: f^3 */
      sc.k[0].ip = 5; anim_eval(2, 1.f, v); CHECK(fabsf(v[0] - 4 * .875f) < 1e-4f);
      sc.k[0].ip = 9; sc.k[0].c[0] = 0; sc.k[0].c[1] = 0; sc.k[0].c[2] = 1; sc.k[0].c[3] = 1; anim_eval(2, 1.f, v); CHECK(fabsf(v[0] - 2.f) < 0.02f);   /* Bezier (0,0,1,1) = tuyến tính */
      sc.k[0].c[0] = .8f; sc.k[0].c[1] = 0; sc.k[0].c[2] = 1; sc.k[0].c[3] = 1; anim_eval(2, 1.f, v); CHECK(v[0] < 1.f);   /* tay cầm kéo lệch -> vào chậm */
      float prev = -1; int mono = 1; for (int i = 0; i <= 20; i++) { anim_eval(2, 2.f * i / 20, v); if (v[0] < prev - 1e-4f) mono = 0; prev = v[0]; } CHECK(mono);
      sc.k[0].ip = 6; sc.k[1].ip = 7; scene_to_ext(); memset(&sc, 0, sizeof sc); scene_from_ext(); mode2d = 0;
      CHECK(sc.nk == 3 && sc.k[0].ip == 6 && sc.k[1].ip == 7 && sc.k[2].ip == 0); anim_eval(2, 1.f, v); CHECK(fabsf(v[0] - 2.f) < 1e-3f);
      const char *old = "SCEN-less"; (void)old; }
    interp_smooth = 1; mode2d = 0; default_scene();
    /* nội suy keyframe cong: đúng ở các key, đơn điệu (không vọt lố), vận tốc liên tục; chế độ Linear vẫn tuyến tính; cờ lưu được */
    mode2d = 0; default_scene(); fpsv = 30; dur = 6; sc.sel = 2; sc.nk = 0;
    { float tk[4] = {0, 1, 2, 5}, vk[4] = {0, 1, 1, 4}; for (int i = 0; i < 4; i++) { ptime = tk[i]; sc.o[2].p[0] = vk[i]; key_set(2); } CHECK(sc.nk == 4);
      float v[9], prev = -1, mx_ = 0, lastd = 0; int mono = 1, cont = 1; interp_smooth = 1;
      for (int i = 0; i <= 500; i++) { float t = i * 0.01f; anim_eval(2, t, v); if (v[0] < prev - 1e-5f) mono = 0; if (v[0] > 4.0001f || v[0] < -1e-4f) mono = 0; if (i > 0) { float d = (v[0] - prev) / .01f; if (i > 1 && fabsf(d - lastd) > 1.2f) cont = 0; lastd = d; } prev = v[0]; if (v[0] > mx_) mx_ = v[0]; }
      CHECK(mono); CHECK(cont);
      anim_eval(2, 1.0f, v); CHECK(fabsf(v[0] - 1) < 1e-4f); anim_eval(2, 1.5f, v); CHECK(fabsf(v[0] - 1) < 1e-3f); anim_eval(2, 5.0f, v); CHECK(fabsf(v[0] - 4) < 1e-4f); anim_eval(2, 9, v); CHECK(fabsf(v[0] - 4) < 1e-4f);
      anim_eval(2, 0.25f, v); CHECK(v[0] > 0 && v[0] < 0.25f);   /* êm lúc vào: chậm hơn tuyến tính */
      interp_smooth = 0; anim_eval(2, 0.25f, v); CHECK(fabsf(v[0] - 0.25f) < 1e-4f); anim_eval(2, 3.5f, v); CHECK(fabsf(v[0] - 2.5f) < 1e-4f);
      interp_smooth = 0; scene_to_ext(); interp_smooth = 1; scene_from_ext(); mode2d = 0; CHECK(interp_smooth == 0); interp_smooth = 1; }
    t_yaw = 2.f; t_dist = 5.f; cam_commit(); CHECK(fabsf(cyaw - 2.f) < 1e-6f && fabsf(cdist - 5.f) < 1e-6f); view_reset(); CHECK(fabsf(cyaw - .7f) < 1e-6f && fabsf(cdist - 9.f) < 1e-6f);
    { float a_ = 0; g_gui = 0; tween(&a_, 1.f, 10.f); CHECK(a_ == 1.f); g_gui = 1; g_dt = 1.f / 60; a_ = 0; tween(&a_, 1.f, 10.f); CHECK(a_ > 0.1f && a_ < 0.2f); for (int i = 0; i < 600; i++) tween(&a_, 1.f, 10.f); CHECK(a_ == 1.f); g_gui = 0; }
    /* gizmo: vòng xoay, tâm, mặt phẳng */
    mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); sc.sel = 2; ui_draw(); CHECK(gz.valid);
    { gizmo_mode = 1; float px, py, iv; ring_pt(1, 0.7f, &px, &py, &iv); CHECK(gizmo_hit(px, py) == 1);
      float r0 = sc.o[2].r[1]; on_press((int)px, (int)py, 1); CHECK(giz_axis == 1); float qx, qy; ring_pt(1, 0.9f, &qx, &qy, &iv); on_motion((int)qx, (int)qy); on_release((int)qx, (int)qy); CHECK(fabsf(sc.o[2].r[1] - r0) > 1.f);
      gizmo_mode = 0; ui_draw(); CHECK(gizmo_hit(gz.ox, gz.oy) == 3); float p0[3] = {sc.o[2].p[0], sc.o[2].p[1], sc.o[2].p[2]}; on_press((int)gz.ox, (int)gz.oy, 1); on_motion((int)gz.ox + 20, (int)gz.oy); on_release(0, 0);
      CHECK(fabsf(sc.o[2].p[0] - p0[0]) + fabsf(sc.o[2].p[1] - p0[1]) + fabsf(sc.o[2].p[2] - p0[2]) > .05f);
      gizmo_mode = 2; ui_draw(); float s0 = sc.o[2].s[0]; on_press((int)gz.ox, (int)gz.oy, 1); on_motion((int)gz.ox + 30, (int)gz.oy); on_release(0, 0); CHECK(sc.o[2].s[0] > s0 * 1.1f && fabsf(sc.o[2].s[0] / s0 - sc.o[2].s[1] / sc.o[2].s[1] * sc.o[2].s[2] / sc.o[2].s[2]) > 0); gizmo_mode = 0; }
    /* kéo keyframe trên timeline + snap */
    mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); fpsv = 30; dur = 5; sc.sel = 2; sc.nk = 0; btab = 1; ptime = 0; key_set(2); ptime = 2; sc.o[2].p[0] = 3; key_set(2); ui_draw(); ui_draw();
    { int r = -1; for (int i = 0; i < tl_nr; i++) if (tl_rows[i] == 2) r = i; CHECK(r >= 0);
      int kx = tl_x0 + (int)(2.f / dur * (tl_x1 - tl_x0)), ky = tl_ry + 10 * S + r * 10 * S + 5 * S; CHECK(tl_key_at(kx, ky) >= 0);
      on_press(kx, ky, 1); CHECK(key_drag >= 0); on_motion(tl_x0 + (int)(3.f / dur * (tl_x1 - tl_x0)), ky); on_release(0, 0);
      int moved = 0; for (int k = 0; k < sc.nk; k++) if (fabsf(sc.k[k].t - 3.f) < 0.05f) moved = 1; CHECK(moved && sc.nk == 2); CHECK(sc_undo(0)); CHECK(sc.k[0].t < 2.5f && sc.k[1].t < 2.5f); }
    { g_ctrl = 1; CHECK(fabsf(snapv(0.37f, .25f) - .25f) < 1e-6f && fabsf(snapv(31.f, 15.f) - 30.f) < 1e-6f); g_ctrl = 0; CHECK(fabsf(snapv(0.37f, .25f) - .37f) < 1e-6f); CHECK(tip_text(B_UNDO) != NULL && tip_text(B_SEL) == NULL); }
    /* Auto key */
    mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); sc.sel = 2; sc.nk = 0; ptime = 1; autokey = 1; on_key(0, 0, 129); CHECK(sc.nk == 1 && fabsf(sc.k[0].t - 1) < 1e-4f); on_key(0, 0, 129); CHECK(sc.nk == 1); autokey = 0; on_key(0, 0, 129); CHECK(sc.nk == 1);
    /* ---- 0.16.0: mo hinh hoa, modifier, edit mode, xuong, camera ---- */
    ext_del("TMPL"); mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); autokey = 0;
    { int ci = convert_obj_to_mesh(2); CHECK(ci >= 0 && sc.o[2].shape == SH_MESH); int m = MESH0 + ci; MB b = mb_of(m); CHECK(mb_volume(&b) > 0.9f && mb_volume(&b) < 1.1f); mb_free(&b); }
    { MB b = prim_build(1); CHECK(mb_volume(&b) > 0); int nt0 = b.nt; CHECK(mb_subdiv(&b) && b.nt == nt0 * 4); CHECK(mb_volume(&b) > 0); mb_free(&b); }
    { MB b = prim_build(0); CHECK(mb_volume(&b) > 0); float v0 = mb_volume(&b); int nt0 = b.nt; CHECK(mb_mirror(&b, 0) && b.nt == nt0 * 2); CHECK(mb_volume(&b) > v0 * 0.9f); CHECK(mb_array(&b, 3, (float[3]){2, 0, 0}) && b.nt == nt0 * 6); mb_free(&b); }
    { int ci = convert_obj_to_mesh(3); int m = MESH0 + ci; MB b = mb_of(m); mb_weld(&b); u8 *sel = calloc(b.nv + 1, 1);
      for (int i = 0; i < b.nv; i++) if (b.v[3 * i + 1] > .4f) sel[i] = 1;
      int nv0 = b.nv, nt0 = b.nt; CHECK(mb_extrude(&b, &sel, .3f, 0)); CHECK(b.nv > nv0 && b.nt > nt0); CHECK(mb_volume(&b) > 0); free(sel); mb_free(&b); }
    { MB b = prim_build(1); u8 *sel = calloc(b.nv + 1, 1); sel[0] = 1; int nt0 = b.nt; int n = mb_bevel(&b, &sel, .05f); CHECK(n == 1 && b.nt > nt0); free(sel); mb_free(&b); }
    { sc.sel = 2; sc_push(); sc.o[2].sub = 1; sc.o[2].mir = 1; sc.o[2].arr = 2; sc.o[2].aoff[0] = 2; world_all(); CHECK(dvalid[2] && MNT[mesh_of(&sc.o[2])] > MNT[MESH0 + sc.o[2].mesh]);
      scene_to_ext(); CHECK(doc_save("/tmp/t16.gkproj", NULL)); doc_new(8, 8); CHECK(doc_load("/tmp/t16.gkproj", NULL) == 0); scene_from_ext(); world_all(); CHECK(sc.o[2].sub == 1 && sc.o[2].mir == 1 && sc.o[2].arr == 2 && dvalid[2]);
      CHECK(bake_mods(2) && sc.o[2].sub == 0 && !dvalid[2]); }
    { sc.sel = 2; CHECK(em_enter() && g_edit_obj == 2); em_mode = 0; em_sel[0] = 1; em_begin(EO_GRAB, 100, 100); CHECK(em_op); em_apply(140, 90); em_confirm(); CHECK(!em_op && em_nh == 1); CHECK(em_hist(0)); em_delete(); em_exit(); CHECK(g_edit_obj < 0); }
    { int bn = add_obj(SH_BONE); CHECK(bn >= 0 && sc.o[bn].shape == SH_BONE); sc.o[bn].p[1] = 0; world_all(); sc.sel = 4; CHECK(skin_bind(4) >= 1); world_all();
      float y0[3]; MB b0 = mb_of(mesh_of(&sc.o[4])); memcpy(y0, b0.v, 12); mb_free(&b0); sc.o[bn].r[2] = 60; world_all(); CHECK(dvalid[4]); MB b1 = mb_of(mesh_of(&sc.o[4])); CHECK(fabsf(b1.v[0] - y0[0]) + fabsf(b1.v[1] - y0[1]) > 1e-3f); mb_free(&b1);
      scene_to_ext(); CHECK(doc_save("/tmp/t16b.gkproj", NULL)); doc_new(8, 8); CHECK(doc_load("/tmp/t16b.gkproj", NULL) == 0); scene_from_ext(); CHECK(sc.o[4].bind > 0 && SK[sc.o[4].bind - 1].used); }
    { default_scene(); int cm = add_obj(SH_CAMERA); sc.sel = cm; g_camview = cm; world_all(); cam_setup(0, 0, 640, 360); float tgt[3] = {0, 0, 0}, vv[3]; to_view(tgt, vv); CHECK(vv[2] > 3.f && fabsf(vv[0]) < 1.f); g_camview = -1; }
    { g_shade = SHD_WIRE; fb_resize(640, 360); fit(); ui_draw(); g_shade = SHD_SOLID; ui_draw(); g_shade = SHD_MAT; g_split = 1; g_splitv = 0; ui_draw(); g_split = 0; btab = 5; ui_draw(); btab = 6; sc.sel = 2; key_set(2); ptime = 1; sc.o[2].p[0] = 3; key_set(2); ui_draw(); btab = 3; }
    {   /* vật lý: bóng rơi lên sàn tĩnh nằm yên đúng độ cao; hộp rơi lên hộp tĩnh xếp chồng đúng */
        default_scene(); sc.n = 1; obj_init(&sc.o[1], "Ground", 0, SH_PLANE, 0, 0, 0, 14, 1, 14, 0xff5a6b52); obj_init(&sc.o[2], "Ball", 0, SH_SPHERE, 0, 3, 0, 1, 1, 1, 0xffffffff);
        obj_init(&sc.o[3], "Base", 0, SH_CUBE, 3, .5f, 0, 1, 1, 1, 0xffffffff); obj_init(&sc.o[4], "Top", 0, SH_CUBE, 3, 4, 0, 1, 1, 1, 0xffffffff); sc.n = 5;
        sc.o[1].phys = 2; sc.o[2].phys = 1; sc.o[3].phys = 2; sc.o[4].phys = 1; sc.o[2].bounce = sc.o[4].bounce = .3f;
        world_all(); for (int k = 0; k < 60 * 6; k++) phys_tick(1.f / 60);
        CHECK(fabsf(sc.o[2].p[1] - .5f) < .03f && fabsf(sc.o[2].p[0]) < .01f); CHECK(fabsf(sc.o[4].p[1] - 1.5f) < .04f && fabsf(sc.o[4].p[0] - 3) < .01f);
        phys_end(); CHECK(sc.o[2].p[1] == 3 && sc.o[4].p[1] == 4);
        sc.o[2].phys = 1; sc.o[2].bounce = .65f; sc.o[2].mass = 2.5f; sc.o[2].water = 3; scene_to_ext(); { Obj keep = sc.o[2]; sc.o[2].phys = 0; sc.o[2].bounce = 0; sc.o[2].mass = 0; sc.o[2].water = 0; scene_from_ext(); CHECK(sc.o[2].water == 3 && sc.o[2].phys == 1 && fabsf(sc.o[2].bounce - .65f) < 1e-4f && fabsf(sc.o[2].mass - 2.5f) < 1e-4f); (void)keep; }
        default_scene(); sc.n = 1; mesh_ready = 0; { int k = add_terrain_obj(); CHECK(k >= 0 && sc.o[k].shape == SH_MESH && MNV[MESH0 + sc.o[k].mesh] == TERR_N * TERR_N && MNS[MESH0 + sc.o[k].mesh] == 16 && MTs[MESH0 + sc.o[k].mesh]);
          const float *V = MVp[MESH0 + sc.o[k].mesh]; float ymin = 1e30f, ymax = -1e30f; for (int q = 0; q < TERR_N * TERR_N; q++) { if (V[3 * q + 1] < ymin) ymin = V[3 * q + 1]; if (V[3 * q + 1] > ymax) ymax = V[3 * q + 1]; } CHECK(ymin >= 0 && ymax <= 1.0001f && ymax > .9f);
          int up = 1; for (int t = 0; t < MNT[MESH0 + sc.o[k].mesh] && up; t += 97) { const int *T = &MTp[MESH0 + sc.o[k].mesh][3 * t]; const float *a0 = V + 3 * T[0], *a1 = V + 3 * T[1], *a2 = V + 3 * T[2]; if ((a1[2] - a0[2]) * (a2[0] - a0[0]) - (a1[0] - a0[0]) * (a2[2] - a0[2]) < 0) up = 0; } CHECK(up);
          sc.o[k].phys = 2; int bi = add_obj(SH_SPHERE); sc.o[bi].p[0] = .46f * sc.o[k].s[0]; sc.o[bi].p[2] = .46f * sc.o[k].s[2]; sc.o[bi].p[1] = 6; sc.o[bi].s[0] = sc.o[bi].s[1] = sc.o[bi].s[2] = 1; sc.o[bi].parent = -1; sc.o[bi].phys = 1; world_all();
          for (int q = 0; q < 60 * 5; q++) phys_tick(1.f / 60); float gx, gz; float H = ph_hf_h(0, sc.o[bi].p[0], sc.o[bi].p[2], &gx, &gz); float nl = sqrtf(1 + gx * gx + gz * gz);
          CHECK(fabsf(sc.o[bi].p[1] - (H + .5f * nl)) < .06f); phys_end();
          int tr = add_scatter_obj(0), gr = add_scatter_obj(1); CHECK(tr >= 0 && gr >= 0 && sc.o[tr].water == 2 && MNT[MESH0 + sc.o[tr].mesh] > 500 && MUV[MESH0 + sc.o[tr].mesh] && MNS[MESH0 + sc.o[tr].mesh] == 16 && MNT[MESH0 + sc.o[gr].mesh] > 500);
          int rk = add_rocks_obj(); CHECK(rk >= 0 && sc.o[rk].water == 5 && MNT[MESH0 + sc.o[rk].mesh] > 300 && MNS[MESH0 + sc.o[rk].mesh] == 1);
          sc.o[rk].water = 5; scene_to_ext(); sc.o[rk].water = 0; scene_from_ext(); CHECK(sc.o[rk].water == 5); }
        default_scene(); CHECK(add_scatter_obj(0) == -2);
    }
    printf(fails ? "SELFTEST FAILED\n" : "SELFTEST OK\n"); return fails != 0;
}
/* --plugin-test DIR: nạp plugin từ DIR, vào Play, mô phỏng WASD / Space / kéo-thả chuột và kiểm tra kết quả (không cần cửa sổ) */
static int plg_selftest(const char *dir) {
    int fails = 0;
#define PCHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
    mode2d = 0; default_scene(); fb_resize(1280, 720); fit(); ui_draw();
    setenv("GK_PLUGINS", dir, 1); int n = plg_load_all(); printf("loaded %d plugin(s)\n", n);
    for (int i = 0; i < nplg; i++) printf("  - %s v%s  (%s)\n", plg[i].pl.name, plg[i].pl.version ? plg[i].pl.version : "?", plg[i].file);
    PCHECK(n >= 3);
    int n0 = sc.n; float cube0[3]; memcpy(cube0, sc.o[2].p, 12);
    plg_play(1); PCHECK(g_play); PCHECK(sc.n > n0);   /* nhân vật được dựng */
    int pl = h_obj_find("Player"); PCHECK(pl >= 0); PCHECK(h_obj_find("Player HipL") > pl);
    float a[3], b[3]; h_obj_get(pl, GK_WPOS, a);
    plg_key_event('d', 1); for (int i = 0; i < 60; i++) plg_update(1.f / 60); plg_key_event('d', 0);
    h_obj_get(pl, GK_WPOS, b); float moved = hypotf(b[0] - a[0], b[2] - a[2]); printf("walk 1s: moved %.2f units\n", moved); PCHECK(moved > 1.5f && moved < 4.f);
    PCHECK(fabsf(b[1]) < 1e-3f);   /* vẫn đứng trên sàn */
    for (int i = 0; i < 30; i++) plg_update(1.f / 60);
    plg_key_event(' ', 1); plg_key_event(' ', 0); float ymax = 0; for (int i = 0; i < 60; i++) { plg_update(1.f / 60); h_obj_get(pl, GK_WPOS, b); if (b[1] > ymax) ymax = b[1]; }
    printf("jump: peak height %.2f\n", ymax); PCHECK(ymax > 0.8f); h_obj_get(pl, GK_WPOS, b); PCHECK(fabsf(b[1]) < 1e-3f);
    /* va chạm: đi thẳng về phía Pillar không được xuyên qua */
    { float pp[3] = {-3.f, 0, -.4f}, q[3]; h_obj_set(pl, GK_POS, pp); plg_update(1.f / 60); plg_update(1.f / 60);   /* đứng cùng z với Pillar (-2.2, -0.4) */
      float yaw, pit, dist, tg[3]; h_cam_get(&yaw, &pit, &dist, tg); h_cam_set(0, pit, dist, tg);   /* yaw 0: "phải" của camera = +X, thẳng vào cột */
      plg_key_event('d', 1); for (int i = 0; i < 120; i++) plg_update(1.f / 60); plg_key_event('d', 0); h_obj_get(pl, GK_WPOS, q);
      printf("collision test: stopped at x=%.2f (pillar left edge -2.55 minus radius 0.3 = -2.85)\n", q[0]); PCHECK(q[0] > -2.95f && q[0] < -2.75f); PCHECK(fabsf(q[2] + .4f) < .05f);
      h_cam_set(yaw, pit, dist, tg); }
    /* kéo thả: nhấn chuột trái vào khối Cube, kéo sang phải, thả */
    { float p2[3] = {-3.f, 0, 3.f}; h_obj_set(pl, GK_POS, p2); for (int i = 0; i < 40; i++) plg_update(1.f / 60); }   /* nhân vật rời khỏi chỗ kéo */
    ui_draw(); int cube = h_obj_find("Cube"); PCHECK(cube >= 0); float cw[3], sx_, sy_, iv_; h_obj_get(cube, GK_WPOS, cw); PCHECK(project(cw, &sx_, &sy_, &iv_));
    int x0 = (int)sx_, y0 = (int)sy_; float before[3]; memcpy(before, sc.o[cube].p, 12);
    PCHECK(plg_mouse_event(GK_EV_DOWN, x0, y0, GK_BTN_LEFT, 0, 0, 0));   /* plugin Drag & Drop nhận */
    for (int i = 1; i <= 8; i++) { plg_mouse_event(GK_EV_MOVE, x0 + i * 12, y0, 0, 0, 0, 0); plg_update(1.f / 60); }
    float mid[3]; h_obj_get(cube, GK_WPOS, mid); printf("dragging: cube at (%.2f, %.2f, %.2f)\n", mid[0], mid[1], mid[2]);
    PCHECK(hypotf(mid[0] - before[0], mid[2] - before[2]) > 0.5f); PCHECK(mid[1] > 0.5f + 0.1f);   /* đã nhấc lên */
    if (getenv("GK_PLUGIN_SNAP")) { ui_draw(); FILE *f = fopen(getenv("GK_PLUGIN_SNAP"), "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", W, H); for (size_t i = 0; i < (size_t)W * H; i++) { u8 c[3] = {(u8)(fb[i] >> 16), (u8)(fb[i] >> 8), (u8)fb[i]}; fwrite(c, 1, 3, f); } fclose(f); } }
    PCHECK(plg_mouse_event(GK_EV_UP, x0 + 96, y0, GK_BTN_LEFT, 0, 0, 0)); for (int i = 0; i < 90; i++) plg_update(1.f / 60);
    h_obj_get(cube, GK_WPOS, mid); printf("dropped: cube at (%.2f, %.2f, %.2f)\n", mid[0], mid[1], mid[2]); PCHECK(fabsf(mid[1] - 0.5f) < 0.02f);
    /* thả chồng lên khối khác: kéo Sphere lên rồi thả đúng chỗ Cube mới */
    { int sp = h_obj_find("Sphere"); float cw2[3], s2x, s2y, i2; h_obj_get(sp, GK_WPOS, cw2); project(cw2, &s2x, &s2y, &i2); ui_draw(); h_obj_get(cube, GK_WPOS, cw); float tx, ty, tiv; project(cw, &tx, &ty, &tiv);
      h_obj_get(sp, GK_WPOS, cw2); project(cw2, &s2x, &s2y, &i2); int sx0 = (int)s2x, sy0 = (int)s2y;
      PCHECK(plg_mouse_event(GK_EV_DOWN, sx0, sy0, GK_BTN_LEFT, 0, 0, 0)); plg_update(1.f / 60);
      plg_mouse_event(GK_EV_MOVE, (sx0 + (int)tx) / 2, (sy0 + (int)ty) / 2, 0, 0, 0, 0); plg_mouse_event(GK_EV_MOVE, (int)tx, (int)ty, 0, 0, 0, 0); for (int i = 0; i < 20; i++) plg_update(1.f / 60);
      /* Shift: nâng lên trên đỉnh Cube (1.0) rồi thả */
      for (int i = 0; i < 30; i++) plg_mouse_event(GK_EV_MOVE, (int)tx, (int)ty - i * 4, 0, 0, 1, 0);
      for (int i = 0; i < 20; i++) plg_update(1.f / 60);
      plg_mouse_event(GK_EV_UP, (int)tx, (int)ty - 116, GK_BTN_LEFT, 0, 0, 0); for (int i = 0; i < 120; i++) plg_update(1.f / 60);
      float sw[3]; h_obj_get(sp, GK_WPOS, sw); h_obj_get(cube, GK_WPOS, cw); printf("stack test: sphere (%.2f, %.2f, %.2f) over cube (%.2f, %.2f, %.2f)\n", sw[0], sw[1], sw[2], cw[0], cw[1], cw[2]);
      PCHECK(sw[1] > 0.9f); }   /* nằm trên đỉnh cube: y = 1.0 + bán kính 0.5 = 1.5 */
    plg_play(0); PCHECK(!g_play && sc.n == n0 && h_obj_find("Player") < 0);
    PCHECK(fabsf(sc.o[2].p[0] - cube0[0]) < 1e-6f && fabsf(sc.o[2].p[1] - cube0[1]) < 1e-6f && fabsf(sc.o[2].p[2] - cube0[2]) < 1e-6f);   /* cảnh được hoàn lại */
    plg_unload_all(); PCHECK(nplg == 0);
    printf(fails ? "PLUGIN TEST FAILED (%d)\n" : "PLUGIN TEST OK\n", fails); return fails ? 1 : 0;
}
int main(int argc, char **argv) {
    const char *plugin_test_dir = NULL;
    int demo16 = 0, sky_opt = -1, cloud_opt = 0; float cloud_pct = 0; float pit_opt = 99; font_init();
    const char *dn = getenv("GK_DENOISE"); if (dn) g_denoise = atoi(dn) != 0;
    const char *e = getenv("GK_4KEY"); if (e) snprintf(key4, sizeof key4, "%.4s", e);
    g_nocull = getenv("GK_NOCULL") != NULL; const char *rmode = getenv("GK_RENDER"); int bench = 0, heavy = 0; const char *snap = NULL; int sw = 1280, sh = 720, havepath = 0, newdlg = 0, snap_menu = -1, opt2d = 0, snap_tab = -1, snap_sun = 0; float sun_yaw = 0, sun_pit = 0; char import_path[512] = "", anim_prefix[512] = "", video_path[512] = ""; int aw = 1280, ah = 720;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--plugin-test") && i + 1 < argc) plugin_test_dir = argv[++i];
        else if (!strcmp(argv[i], "--2d")) opt2d = 1;
        else if (!strcmp(argv[i], "--newdlg")) newdlg = 1;
        else if (!strcmp(argv[i], "--newdlg2d")) newdlg = 2;
        else if (!strcmp(argv[i], "--menu") && i + 1 < argc) { snap_menu = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--tab") && i + 1 < argc) { snap_tab = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--whats")) { whats_open = 1; }
        else if (!strcmp(argv[i], "--shade") && i + 1 < argc) { g_shade = atoi(argv[++i]) % 3; }
        else if (!strcmp(argv[i], "--split")) { g_split = 1; }
        else if (!strcmp(argv[i], "--pit") && i + 1 < argc) { pit_opt = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--clouds") && i + 1 < argc) { cloud_pct = (float)atof(argv[++i]) / 100.f; cloud_opt = 1; }
        else if (!strcmp(argv[i], "--sky") && i + 1 < argc) { sky_opt = atoi(argv[++i]) & 3; }
        else if (!strcmp(argv[i], "--camview")) { demo16 |= 1; }
        else if (!strcmp(argv[i], "--edit")) { demo16 |= 2; }
        else if (!strcmp(argv[i], "--demo16")) { demo16 |= 4; }
        else if (!strcmp(argv[i], "--gizmo") && i + 1 < argc) { gizmo_mode = atoi(argv[++i]) % 3; }
        else if (!strcmp(argv[i], "--import") && i + 1 < argc) snprintf(import_path, sizeof import_path, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--anim") && i + 1 < argc) { snprintf(anim_prefix, sizeof anim_prefix, "%s", argv[++i]); if (i + 2 < argc && atoi(argv[i + 1]) > 0) { aw = atoi(argv[++i]); ah = atoi(argv[++i]); } }
        else if (!strcmp(argv[i], "--video") && i + 1 < argc) { snprintf(video_path, sizeof video_path, "%s", argv[++i]); if (i + 2 < argc && atoi(argv[i + 1]) > 0) { aw = atoi(argv[++i]); ah = atoi(argv[++i]); } }
        else if (!strcmp(argv[i], "--sun") && i + 2 < argc) { snap_sun = 1; sun_yaw = (float)atof(argv[++i]) * 0.0174533f; sun_pit = (float)atof(argv[++i]) * 0.0174533f; }
        else if (!strcmp(argv[i], "--version")) { puts("GK KeyFL Editor " GK_VERSION); return 0; }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) snprintf(key4, sizeof key4, "%.4s", argv[++i]);
        else if (!strcmp(argv[i], "--bench")) bench = 1;
        else if (!strcmp(argv[i], "--heavy") && i + 1 < argc) heavy = atoi(argv[++i]);   /* thêm N torus Subdivision 2 để thử tải */
        else if (!strcmp(argv[i], "--render") && i + 1 < argc) rmode = argv[++i];
        else if (!strcmp(argv[i], "--fx") && i + 1 < argc) cli_fx = atoi(argv[++i]) != 0;
        else if (!strcmp(argv[i], "--dof") && i + 1 < argc) cli_dof = atoi(argv[++i]) != 0;
        else if (!strcmp(argv[i], "--mat") && i + 3 < argc) { snap_mi = atoi(argv[++i]); snap_ms = (float)atof(argv[++i]); snap_mm = (float)atof(argv[++i]); }   /* thử vật liệu: chỉ số vật, Spec, Metal */
        else if (!strcmp(argv[i], "--phys-demo") && i + 1 < argc) snap_phys = (float)atof(argv[++i]);   /* thử vật lý: Ground tĩnh, các khối còn lại động, thả từ trên cao rồi mô phỏng s giây */
        else if (!strcmp(argv[i], "--terrain") && i + 1 < argc) snap_terrain = atoi(argv[++i]);   /* thử địa hình + nước: 1 = thêm, ẩn Ground, lùi camera */
        else if (!strcmp(argv[i], "--sel") && i + 1 < argc) snap_sel = atoi(argv[++i]);   /* chọn vật theo chỉ số trước khi chụp */
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) snap_time = (float)atof(argv[++i]);   /* đặt giờ timeline trước khi chụp (thử sóng nước / gió) */
        else if (!strcmp(argv[i], "--look") && i + 1 < argc) cli_look = atoi(argv[++i]) & 3;
        else if (!strcmp(argv[i], "--snap") && i + 1 < argc) { snap = argv[++i]; if (i + 2 < argc && atoi(argv[i + 1]) > 0) { sw = atoi(argv[++i]); sh = atoi(argv[++i]); } }
        else if (!strcmp(argv[i], "--embed") && i + 4 < argc) {   /* --embed in.gkproj TYPE file out.gkproj : nhúng nguyên tệp vào một chunk */
            if (strlen(argv[i + 2]) != 4) { fprintf(stderr, "TYPE phai dung 4 ky tu\n"); return 1; }
            if (doc_load(argv[i + 1], key4)) { fprintf(stderr, "khong mo duoc %s\n", argv[i + 1]); return 1; }
            FILE *f = fopen(argv[i + 3], "rb"); if (!f) { fprintf(stderr, "khong doc duoc %s\n", argv[i + 3]); return 1; }
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); u8 *d = malloc(n ? n : 1); if (fread(d, 1, n, f) != (size_t)n) return 1; fclose(f);
            D.ext = realloc(D.ext, sizeof(Chunk) * (D.next + 1)); memcpy(D.ext[D.next].type, argv[i + 2], 4); D.ext[D.next].len = (u32)n; D.ext[D.next].data = d; D.next++;
            if (!doc_save(argv[i + 4], key4)) return 1; printf("da nhung %ld byte vao chunk %s\n", n, argv[i + 2]); return 0;
        } else if (argv[i][0] != '-') { snprintf(cur_path, sizeof cur_path, "%s", argv[i]); havepath = 1; }
    }
    if (rmode) g_render = !strcmp(rmode, "pt") ? R_PT : !strcmp(rmode, "gpu") ? R_GPU : R_CPU; else g_render = -1;
    if (g_render < 0 && (anim_prefix[0] || video_path[0] || bench || snap)) g_render = R_CPU;   /* dòng lệnh: mặc định CPU, cửa sổ: tự chọn */
    doc_new(1, 1); mode2d = opt2d; default_scene(); set_msg("GK KEYFL EDITOR " GK_VERSION " READY");
    if (plugin_test_dir) return plg_selftest(plugin_test_dir);
    if (havepath) { int r = load_project(cur_path); if (r == 1) set_msg("NEW FILE"); else if (r == 3) set_msg("NEED 4KEY"); else if (r) set_msg("BAD FILE"); }
    if (havepath) {   /* 0.17.0: báo nếu bản autosave mới hơn tệp dự án */
        char ap[560]; snprintf(ap, sizeof ap, "%.500s", cur_path); char *dd = strrchr(ap, '.'), *ss = strrchr(ap, '/');
        if (dd && (!ss || dd > ss)) *dd = 0; strncat(ap, ".autosave.gkproj", sizeof ap - strlen(ap) - 1);
        struct stat a, m; if (!stat(ap, &a) && (stat(cur_path, &m) || a.st_mtime > m.st_mtime)) set_msg("NEWER AUTOSAVE EXISTS (ASSET TAB)");
    }
    if (import_path[0]) import_any(import_path);
    if (anim_prefix[0]) { fb_resize(aw, ah); fit(); int n = export_anim(anim_prefix, 0, 0, aw, ah); printf("da xuat %d khung hinh (%s_NNNN.png)\n", n, anim_prefix); return n ? 0 : 1; }
    if (video_path[0]) { fb_resize(aw, ah); fit(); int n = export_video(video_path, 0, 0, aw, ah); if (!n) { fprintf(stderr, "khong xuat duoc video (can ffmpeg)\n"); return 1; } printf("da xuat %d khung hinh -> %s\n", n, video_path); return 0; }
    for (int i = 0; i < heavy; i++) { int t = add_prim_obj(1); if (t < 0) break; sc.o[t].p[0] = (i % 8) * 1.6f - 6; sc.o[t].p[2] = (i / 8) * 1.6f - 6; sc.o[t].p[1] = .6f; sc.o[t].s[0] = sc.o[t].s[1] = sc.o[t].s[2] = .6f; sc.o[t].sub = 2; }
    if (bench) {   /* đo thời gian dựng khung hình: camera xoay (bóng giữ nguyên) và camera đứng yên */
        fb_resize(sw, sh); fit(); ui_draw(); struct timespec t0, t1; double ms;
        clock_gettime(CLOCK_MONOTONIC, &t0); for (int i = 0; i < 10; i++) { cyaw += .05f; ui_draw(); } clock_gettime(CLOCK_MONOTONIC, &t1);
        ms = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 10; printf("[%s] %dx%d, %d tam giac, %d luong: %.1f ms/khung (%.1f fps)\n", RNAME[g_render], sw, sh, stat_tris, gk_nthreads(), ms, 1000 / ms); return 0;
    }
    if (sky_opt >= 0) lt.sky = sky_opt;
    if (cloud_opt) lt.cloud = cloud_pct < 0 ? 0 : cloud_pct > 1 ? 1 : cloud_pct;
    if (demo16 && !mode2d) {   /* chụp ảnh thử tính năng 0.16 */
        sc.o[2].shape = SH_MESH; fb_resize(sw, sh); fit();
        if (demo16 & 4) { int t = add_prim_obj(1); sc.o[t].p[0] = 2.2f; sc.o[t].p[1] = .6f; sc.o[t].p[2] = 1.8f; sc.o[t].sub = 1; int c = add_prim_obj(0); sc.o[c].p[0] = -2.6f; sc.o[c].p[1] = .5f; sc.o[c].p[2] = 1.6f; sc.o[c].arr = 3; sc.o[c].aoff[0] = 0; sc.o[c].aoff[2] = 1.2f; sc.o[c].mir = 1; sc.o[c].p[0] = -2.2f; sc.o[c].s[0] = .7f;
            int cm = add_obj(SH_CAMERA); sc.o[cm].p[0] = 5; sc.o[cm].p[2] = 6; sc.o[cm].r[1] = 150; int bn = add_obj(SH_BONE); sc.o[bn].p[0] = -1; sc.o[bn].p[1] = 0; sc.o[bn].p[2] = -2; sc.o[bn].range = 2; sc.sel = t; ptime = 0; key_set(t); sc.o[t].p[0] = 4.5f; sc.o[t].p[1] = 2; ptime = 1.5f; key_set(t); sc.o[t].p[0] = 1; sc.o[t].p[1] = .3f; ptime = 3.5f; key_set(t); ptime = 2; anim_apply(); }
        if (demo16 & 1) { int cm = add_obj(SH_CAMERA); sc.sel = cm; g_camview = cm; }
        if (demo16 & 2) { sc.sel = 2; sc.o[2].shape = SH_CUBE; if (em_enter()) { MB b = mb_of(em_m); (void)b; mb_free(&b); for (int v = 0; v < MNV[em_m]; v++) if (MVp[em_m][3 * v + 1] > 0) em_sel[v] = 1; em_mode = 0; em_begin(EO_EXTRUDE, 600, 300); em_apply(640, 260); em_confirm(); } }
    }
    if (snap && snap_menu >= 0) plg_load_all();   /* để chụp được menu Plugin có danh sách */
    if (snap) {
        fb_resize(sw, sh); fit(); if (pit_opt < 90) { t_pit = cpit = pit_opt; if (pit_opt < 0) { t_ty = cty_ = 9; } cam_commit(); } if (getenv("GK_TY")) { t_ty = cty_ = (float)atof(getenv("GK_TY")); cam_commit(); }   /* thử độ cao camera */ ui_draw(); demo_draw(); if (newdlg) { dlg_open(); dlg.tpl = newdlg - 1; } if (snap_menu >= 0) { menu_open = snap_menu; btab = 0; if (snap_menu == 7) menu_open = 7; } if (snap_tab >= 0) btab = snap_tab; if (snap_terrain == 2 && !mode2d) { for (int i = 0; i < sc.n; i++) if (sc.o[i].shape == SH_PLANE) sc.o[i].active = 0; int wk = add_water_obj(); sc.o[wk].p[1] = .15f; sc.o[wk].s[0] = sc.o[wk].s[2] = 30; world_all(); }
    if ((snap_terrain == 1 || snap_terrain == 3) && !mode2d) { for (int i = 0; i < sc.n; i++) if (sc.o[i].shape == SH_PLANE) sc.o[i].active = 0; add_terrain_obj(); add_water_obj(); if (snap_terrain == 3) { world_all(); add_scatter_obj(0); add_scatter_obj(1); add_rocks_obj(); } cdist = t_dist = snap_terrain == 3 ? 25 : 34; if (getenv("GK_SNAPDIST")) cdist = t_dist = (float)atof(getenv("GK_SNAPDIST")); if (getenv("GK_SNAPPIT")) cpit = t_pit = (float)atof(getenv("GK_SNAPPIT")); if (getenv("GK_SNAPTY")) cty_ = t_ty = (float)atof(getenv("GK_SNAPTY")); cty_ = t_ty = 1.5f; cpit = t_pit = .42f; world_all(); }
    if (getenv("GK_2DDEMO") && mode2d) { static const int sh[5] = {SH_STAR, SH_HEX, SH_RING, SH_HEART, SH_ARROW}; for (int k = 0; k < 5; k++) { int j = add_obj(sh[k]); if (j < 0) break; sc.o[j].p[0] = -3.2f + k * 1.6f; sc.o[j].p[1] = -1.8f; sc.o[j].col = PAL[(k * 3 + 4) % 16]; sc.o[j].grad = k & 1 ? .8f : 0; } sc.o[1].alpha = .6f; sc.o[1].grad = .9f; sc.o[1].p[0] = -1.1f; sc.o[2].p[0] = -.2f; world_all(); }
    if (snap_phys > 0 && !mode2d) { for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; if (o->shape == SH_PLANE || (o->shape == SH_MESH && !strncmp(o->name, "Terrain", 7))) o->phys = 2; else if (o->shape == SH_CUBE || o->shape == SH_SPHERE || o->shape == SH_CYL) { o->phys = 1; o->p[1] += 2.5f + i * .9f; } } if (sc.n > 3) { sc.o[3].p[0] = sc.o[2].p[0] + .2f; sc.o[3].p[2] = sc.o[2].p[2] + .1f; } world_all(); for (float t = 0, tp = 0; t < snap_phys; t += 1.f / 60) { phys_tick(1.f / 60); if (getenv("GK_PHTRACE") && t >= tp) { tp += .1f; fprintf(stderr, "T %.1f cube=(%.2f %.2f) sph=(%.2f %.2f)\n", t, sc.o[2].p[0], sc.o[2].p[1], sc.o[3].p[0], sc.o[3].p[1]); } } world_all(); if (getenv("GK_PHDBG")) for (int i = 0; i < sc.n; i++) fprintf(stderr, "PH %s p=(%.2f %.2f %.2f) phys=%d\n", sc.o[i].name, sc.o[i].p[0], sc.o[i].p[1], sc.o[i].p[2], sc.o[i].phys); }
    if (snap_time >= 0) { ptime = snap_time; anim_apply(); } if (snap_sel >= 0 && snap_sel < sc.n) sc.sel = snap_sel; if (cli_fx >= 0) fxc.on = cli_fx; if (cli_dof >= 0) fxc.dof = cli_dof; if (cli_look >= 0) fxc.look = cli_look; if (snap_sun) { lt.yaw = sun_yaw; lt.pit = sun_pit; } if (snap_mi >= 0 && snap_mi < sc.n) { sc.o[snap_mi].spec = snap_ms; sc.o[snap_mi].metal = snap_mm; } ui_draw();
        if (getenv("GK_SKYROT")) { cyaw = t_yaw = cyaw + (float)atof(getenv("GK_SKYROT")) * 0.0174533f; cam_commit(); setenv("GK_SKYMOVE", "1", 1); ui_draw(); }   /* thử: xoay camera ở khung "đang xoay" (kiểm tra chiếu lại mây) */
        if (getenv("GK_IDSTAT")) { static int cnt[MAXO + 2]; memset(cnt, 0, sizeof cnt); for (size_t q = 0; q < (size_t)W * H; q++) if (ib[q] >= 0 && ib[q] < MAXO) cnt[ib[q]]++; for (int i = 0; i < sc.n; i++) if (cnt[i]) fprintf(stderr, "ID %s: %d px\n", sc.o[i].name, cnt[i]); }
        FILE *f = fopen(snap, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (size_t i = 0; i < (size_t)W * H; i++) { u8 c[3] = {(u8)(fb[i] >> 16), (u8)(fb[i] >> 8), (u8)fb[i]}; fwrite(c, 1, 3, f); } fclose(f); return 0;
    }
#ifdef GK_SDL3
    { int np = plg_load_all(); if (np) set_msg("%d PLUGIN(S) LOADED - RUN > PLAY (F5)", np); }
    if (!havepath) dlg_open();   /* mở lên là hiện hộp thoại tạo project */
    return run_sdl();
#else
    fprintf(stderr, "Ban build nay khong co cua so. Build voi SDL3: make (xem README).\n"); return 1;
#endif
}
