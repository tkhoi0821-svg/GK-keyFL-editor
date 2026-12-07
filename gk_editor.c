/* GK KeyFL Editor 0.2 - editor cảnh 2D-3D bằng C thuần: đối tượng 2D/3D, camera, bảng lớp/thuộc tính, gizmo, timeline keyframe.
 * Bộ vẽ 3D là rasterizer phần mềm (z-buffer, đổ bóng phẳng). Cửa sổ dùng SDL3 khi build với -DGK_SDL3. Giấy phép MIT. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#ifdef GK_SDL3
#include <SDL3/SDL.h>
#endif
#define GK_VERSION "0.3.0"
typedef uint32_t u32; typedef uint8_t u8;

/* ================= toán 3D ================= */
typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vmul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static V3 vnorm(V3 a) { float l = sqrtf(vdot(a, a)); return l > 1e-8f ? vmul(a, 1 / l) : v3(0, 0, 0); }
static V3 rotate(V3 p, V3 r) {   /* góc độ, thứ tự Rx rồi Ry rồi Rz */
    float d = 0.0174533f, cx = cosf(r.x * d), sx = sinf(r.x * d), cy = cosf(r.y * d), sy = sinf(r.y * d), cz = cosf(r.z * d), sz = sinf(r.z * d);
    float y = p.y * cx - p.z * sx, z = p.y * sx + p.z * cx; p.y = y; p.z = z;
    float x = p.x * cy + p.z * sy; z = -p.x * sy + p.z * cy; p.x = x; p.z = z;
    x = p.x * cz - p.y * sz; y = p.x * sz + p.y * cz; p.x = x; p.y = y; return p;
}
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ================= cảnh ================= */
enum { K_CUBE, K_SPHERE, K_PLANE, K_QUAD, K_DISC, K_N };
static const char *KN[K_N] = {"Cube", "Sphere", "Plane", "Quad", "Disc"};
static const int TWO[K_N] = {0, 0, 1, 1, 1};   /* mặt hai phía */
typedef struct { float t; V3 p, r, s; } Key;
#define MAXO 64
#define MAXK 16
typedef struct { char name[24]; int kind, vis; u32 col; V3 p, r, s; Key k[MAXK]; int nk; } Obj;
typedef struct { Obj o[MAXO]; int n, sel; } Scene;
static Scene SC; static float tnow, tlen = 5; static int playing;
#define O SC.o
#define NO SC.n
#define SEL SC.sel
typedef struct { V3 a, b, c, na, nb, nc; } Tri;
static Tri *MT[K_N]; static int MC[K_N];
static const int SMOOTH[K_N] = {0, 1, 0, 0, 0}; static const float SPEC[K_N] = {0.35f, 0.9f, 0.08f, 0.15f, 0.15f};
static void mesh_addn(int k, V3 a, V3 b, V3 c, V3 na, V3 nb, V3 nc) { MT[k] = realloc(MT[k], sizeof(Tri) * (MC[k] + 1)); MT[k][MC[k]++] = (Tri){a, b, c, na, nb, nc}; }
static void mesh_add(int k, V3 a, V3 b, V3 c) { V3 n = vnorm(vcross(vsub(b, a), vsub(c, a))); mesh_addn(k, a, b, c, n, n, n); }
static void build_meshes(void) {
    if (MC[K_CUBE]) return;
    static const float F[6][4][3] = {
        {{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{.5f,.5f,.5f},{.5f,-.5f,.5f}}, {{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{-.5f,.5f,-.5f},{-.5f,-.5f,-.5f}},
        {{-.5f,.5f,-.5f},{-.5f,.5f,.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f}}, {{-.5f,-.5f,.5f},{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f}},
        {{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}}, {{.5f,-.5f,-.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{.5f,.5f,-.5f}}};
    for (int f = 0; f < 6; f++) { V3 q[4]; for (int i = 0; i < 4; i++) q[i] = v3(F[f][i][0], F[f][i][1], F[f][i][2]); mesh_add(K_CUBE, q[0], q[1], q[2]); mesh_add(K_CUBE, q[0], q[2], q[3]); }
    const int LA = 20, LO = 32;
    for (int i = 0; i < LA; i++) for (int j = 0; j < LO; j++) {
        V3 p[4]; int di[4] = {0, 0, 1, 1}, dj[4] = {0, 1, 1, 0};
        for (int k = 0; k < 4; k++) { float th = 3.14159265f * (i + di[k]) / LA, ph = 6.2831853f * (j + dj[k]) / LO; p[k] = v3(.5f * sinf(th) * cosf(ph), .5f * cosf(th), .5f * sinf(th) * sinf(ph)); }
        int T[2][3] = {{0, 1, 2}, {0, 2, 3}};
        for (int t = 0; t < 2; t++) { V3 a = p[T[t][0]], b = p[T[t][1]], c = p[T[t][2]], n = vcross(vsub(b, a), vsub(c, a));
            if (vdot(n, n) < 1e-10f) continue; if (vdot(n, vadd(vadd(a, b), c)) < 0) { V3 tmp = b; b = c; c = tmp; } mesh_addn(K_SPHERE, a, b, c, vnorm(a), vnorm(b), vnorm(c)); }
    }
    mesh_add(K_PLANE, v3(-.5f, 0, -.5f), v3(-.5f, 0, .5f), v3(.5f, 0, .5f)); mesh_add(K_PLANE, v3(-.5f, 0, -.5f), v3(.5f, 0, .5f), v3(.5f, 0, -.5f));
    mesh_add(K_QUAD, v3(-.5f, -.5f, 0), v3(.5f, -.5f, 0), v3(.5f, .5f, 0)); mesh_add(K_QUAD, v3(-.5f, -.5f, 0), v3(.5f, .5f, 0), v3(-.5f, .5f, 0));
    for (int i = 0; i < 48; i++) { float a0 = 6.2831853f * i / 48, a1 = 6.2831853f * (i + 1) / 48; mesh_add(K_DISC, v3(0, 0, 0), v3(.5f * cosf(a0), .5f * sinf(a0), 0), v3(.5f * cosf(a1), .5f * sinf(a1), 0)); }
}
static const u32 PAL[8] = {0xffe5e7eb, 0xff7c3aed, 0xff3b82f6, 0xff10b981, 0xfff59e0b, 0xffef4444, 0xffec4899, 0xff64748b};
static const u32 DEFCOL[K_N] = {0xff7c3aed, 0xff3b82f6, 0xff4b5263, 0xff10b981, 0xfff59e0b};

/* hoàn tác theo ảnh chụp cả cảnh */
#define UNDOMAX 32
static Scene *us[UNDOMAX], *rs[UNDOMAX]; static int un, rn;
static void stack_clear(Scene **s, int *n) { for (int i = 0; i < *n; i++) free(s[i]); *n = 0; }
static void stack_push(Scene **s, int *n) { if (*n == UNDOMAX) { free(s[0]); memmove(&s[0], &s[1], sizeof(Scene *) * (UNDOMAX - 1)); (*n)--; } Scene *c = malloc(sizeof(Scene)); if (c) { *c = SC; s[(*n)++] = c; } }
static void push_undo(void) { stack_clear(rs, &rn); stack_push(us, &un); }
static int do_undo(int redo) {
    Scene **from = redo ? rs : us, **to = redo ? us : rs; int *nf = redo ? &rn : &un, *nt = redo ? &un : &rn; if (!*nf) return 0;
    stack_push(to, nt); Scene *s = from[--*nf]; SC = *s; free(s); return 1;
}
static int add_obj(int kind) {
    if (NO >= MAXO) return -1; push_undo(); Obj *o = &O[NO]; memset(o, 0, sizeof *o);
    int cnt = 1; for (int i = 0; i < NO; i++) if (O[i].kind == kind) cnt++;
    snprintf(o->name, sizeof o->name, "%s %d", KN[kind], cnt); o->kind = kind; o->vis = 1; o->col = DEFCOL[kind]; o->s = v3(1, 1, 1);
    if (kind == K_CUBE || kind == K_SPHERE) o->p = v3(0, .5f, 0);
    if (kind == K_PLANE) o->s = v3(8, 1, 8);
    if (kind == K_QUAD || kind == K_DISC) { o->p = v3(0, 1, 0); o->s = v3(2, 1.2f, 1); }
    SEL = NO++; return SEL;
}
static void del_obj(void) { if (SEL < 0) return; push_undo(); memmove(&O[SEL], &O[SEL + 1], sizeof(Obj) * (NO - SEL - 1)); NO--; SEL = -1; }
static void dup_obj(void) { if (SEL < 0 || NO >= MAXO) return; push_undo(); O[NO] = O[SEL]; O[NO].p.x += .5f; SEL = NO++; }
static void scene_new(void) { memset(&SC, 0, sizeof SC); SEL = -1; tnow = 0; playing = 0; stack_clear(us, &un); stack_clear(rs, &rn); }

/* ---- animation ---- */
static void lerp3(V3 *o, V3 a, V3 b, float t) { *o = vadd(a, vmul(vsub(b, a), t)); }
static void apply_anim(void) {
    for (int i = 0; i < NO; i++) { Obj *o = &O[i]; if (!o->nk) continue; Key *k = o->k;
        if (tnow <= k[0].t) { o->p = k[0].p; o->r = k[0].r; o->s = k[0].s; }
        else if (tnow >= k[o->nk - 1].t) { Key *l = &k[o->nk - 1]; o->p = l->p; o->r = l->r; o->s = l->s; }
        else for (int j = 0; j + 1 < o->nk; j++) if (tnow >= k[j].t && tnow <= k[j + 1].t) {
            float u = (tnow - k[j].t) / (k[j + 1].t - k[j].t); lerp3(&o->p, k[j].p, k[j + 1].p, u); lerp3(&o->r, k[j].r, k[j + 1].r, u); lerp3(&o->s, k[j].s, k[j + 1].s, u); break; }
    }
}
static int key_set(void) {   /* ghi keyframe tại thời điểm hiện tại cho đối tượng đang chọn */
    if (SEL < 0) return 0; push_undo(); Obj *o = &O[SEL]; int at = -1;
    for (int j = 0; j < o->nk; j++) if (fabsf(o->k[j].t - tnow) < 0.02f) at = j;
    if (at < 0) { if (o->nk >= MAXK) return 0; at = o->nk++; while (at > 0 && o->k[at - 1].t > tnow) { o->k[at] = o->k[at - 1]; at--; } }
    o->k[at] = (Key){tnow, o->p, o->r, o->s}; return 1;
}
static int key_del(void) {
    if (SEL < 0) return 0; Obj *o = &O[SEL]; int best = -1; float bd = 0.15f;
    for (int j = 0; j < o->nk; j++) if (fabsf(o->k[j].t - tnow) < bd) { bd = fabsf(o->k[j].t - tnow); best = j; }
    if (best < 0) return 0; push_undo(); memmove(&o->k[best], &o->k[best + 1], sizeof(Key) * (o->nk - best - 1)); o->nk--; return 1;
}

/* ================= camera + bộ vẽ 3D phần mềm (khử răng cưa SSAA, bóng đổ, tô mượt) ================= */
static u32 *fb; static int *idb; static int W = 1280, H = 720, S = 2;
static u32 *rfb; static float *rzb, *rb0, *rb1; static int *rid; static int RW, RH, SS = 1;   /* bộ đệm vẽ độ phân giải cao */
static int mode3d = 1; static float cyaw = 35, cpitch = 25, cdist = 9, zoom2 = 60, cx2, cy2; static V3 ctarget = {0, .5f, 0};
static int VX0, VY0, VX1, VY1, vdirty = 1;
typedef struct { V3 pos, right, up, fwd; float f, cx, cy; int ortho; } Cam;
static Cam cam_get(int render) {   /* render=1: toạ độ trong bộ đệm cao (nhân SS); 0: toạ độ màn hình */
    Cam c; float k = render ? (float)SS : 1.f; if (mode3d) {
        float yw = cyaw * 0.0174533f, pt = cpitch * 0.0174533f; c.pos = vadd(ctarget, vmul(v3(cosf(pt) * sinf(yw), sinf(pt), cosf(pt) * cosf(yw)), cdist));
        c.fwd = vnorm(vsub(ctarget, c.pos)); c.right = vnorm(vcross(c.fwd, v3(0, 1, 0))); c.up = vcross(c.right, c.fwd); c.f = (VY1 - VY0) * 0.5f / 0.4663f * k; c.ortho = 0;
    } else { c.pos = v3(cx2, cy2, 50); c.fwd = v3(0, 0, -1); c.right = v3(1, 0, 0); c.up = v3(0, 1, 0); c.f = zoom2 * k; c.ortho = 1; }
    if (render) { c.cx = RW * .5f; c.cy = RH * .5f; } else { c.cx = (VX0 + VX1) * .5f; c.cy = (VY0 + VY1) * .5f; }
    return c;
}
static int proj(const Cam *c, V3 w, float *sx, float *sy, float *cl, float *vz) {
    V3 d = vsub(w, c->pos); float x = vdot(d, c->right), y = vdot(d, c->up), z = vdot(d, c->fwd);
    if (c->ortho) { *sx = c->cx + x * c->f; *sy = c->cy - y * c->f; *cl = -z; }
    else { if (z < 0.1f) return 0; *sx = c->cx + x / z * c->f; *sy = c->cy - y / z * c->f; *cl = 1 / z; }
    if (vz) *vz = z; return 1;
}
static u32 mixc(u32 a, u32 b, int al) { int r = ((a >> 16 & 255) * (255 - al) + (b >> 16 & 255) * al) / 255, g = ((a >> 8 & 255) * (255 - al) + (b >> 8 & 255) * al) / 255, bl = ((a & 255) * (255 - al) + (b & 255) * al) / 255; return 0xff000000u | (r << 16) | (g << 8) | bl; }
static u32 shade(u32 c, float s) { s = clampf(s, 0, 1.2f); int r = (int)((c >> 16 & 255) * s), g = (int)((c >> 8 & 255) * s), b = (int)((c & 255) * s); if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; return 0xff000000u | (r << 16) | (g << 8) | b; }
static void xf_tri(const Obj *o, const Tri *t, V3 *w) {
    const V3 *v[3] = {&t->a, &t->b, &t->c};
    for (int i = 0; i < 3; i++) { V3 p = v3(v[i]->x * o->s.x, v[i]->y * o->s.y, v[i]->z * o->s.z); w[i] = vadd(rotate(p, o->r), o->p); }
}
static const V3 AX[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; static const u32 AXC[3] = {0xffef4444, 0xff22c55e, 0xff3b82f6};
static V3 LDIR = {0.5f, 0.9f, 0.7f};

/* danh sách tam giác trong khung hình (thế giới + chiếu) */
typedef struct { V3 w[3], n[3]; float sx[3], sy[3], cl[3]; int obj, flip, vis; float spec; u32 col; } TD;
static TD *td; static int ntd, captd;
static void build_td(const Cam *c) {
    ntd = 0;
    for (int oi = 0; oi < NO; oi++) {
        Obj *o = &O[oi]; if (!o->vis) continue; int k = o->kind;
        V3 is = v3(1 / fmaxf(fabsf(o->s.x), 1e-4f), 1 / fmaxf(fabsf(o->s.y), 1e-4f), 1 / fmaxf(fabsf(o->s.z), 1e-4f));
        for (int t = 0; t < MC[k]; t++) {
            if (ntd == captd) { captd = captd ? captd * 2 : 4096; td = realloc(td, sizeof(TD) * captd); }
            TD *d = &td[ntd]; const Tri *tr = &MT[k][t]; xf_tri(o, tr, d->w);
            V3 gn = vnorm(vcross(vsub(d->w[1], d->w[0]), vsub(d->w[2], d->w[0]))); V3 nn[3] = {tr->na, tr->nb, tr->nc};
            for (int i = 0; i < 3; i++) d->n[i] = SMOOTH[k] ? vnorm(rotate(v3(nn[i].x * is.x, nn[i].y * is.y, nn[i].z * is.z), o->r)) : gn;
            V3 view = c->ortho ? vmul(c->fwd, -1) : vnorm(vsub(c->pos, d->w[0])); d->flip = vdot(gn, view) < 0; d->vis = !d->flip || TWO[k];
            int ok = 1; for (int i = 0; i < 3; i++) ok &= proj(c, d->w[i], &d->sx[i], &d->sy[i], &d->cl[i], NULL); if (!ok) d->vis = 0;
            d->obj = oi; d->col = o->col; d->spec = SPEC[k]; ntd++;
        }
    }
}
static void raster_vis(int ti) {
    const TD *d = &td[ti]; const float *sx = d->sx, *sy = d->sy, *cl = d->cl;
    int x0 = (int)fmaxf(fminf(fminf(sx[0], sx[1]), sx[2]), 0), x1 = (int)fminf(fmaxf(fmaxf(sx[0], sx[1]), sx[2]) + 1, RW - 1);
    int y0 = (int)fmaxf(fminf(fminf(sy[0], sy[1]), sy[2]), 0), y1 = (int)fminf(fmaxf(fmaxf(sy[0], sy[1]), sy[2]) + 1, RH - 1);
    float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]); if (fabsf(area) < 1e-6f) return; float ia = 1 / area;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float px = x + .5f, py = y + .5f;
        float w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) * ia, w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) * ia, w2 = 1 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        float c = w0 * cl[0] + w1 * cl[1] + w2 * cl[2]; size_t i = (size_t)y * RW + x; if (c > rzb[i]) { rzb[i] = c; rid[i] = ti + 1; rb0[i] = w0; rb1[i] = w1; }
    }
}
/* bóng đổ: bản đồ độ sâu từ phía đèn (chiếu trực giao) */
#define SMN 1024
static float *smap; static V3 Lc, Lr, Lu, Lf; static float LR = 1;
static void shadow_build(void) {
    if (!smap) smap = malloc(sizeof(float) * SMN * SMN); if (!smap || !ntd) return;
    for (int i = 0; i < SMN * SMN; i++) smap[i] = 1e30f;
    V3 mn = td[0].w[0], mx = mn; for (int t = 0; t < ntd; t++) for (int i = 0; i < 3; i++) { V3 p = td[t].w[i]; mn = v3(fminf(mn.x, p.x), fminf(mn.y, p.y), fminf(mn.z, p.z)); mx = v3(fmaxf(mx.x, p.x), fmaxf(mx.y, p.y), fmaxf(mx.z, p.z)); }
    Lc = vmul(vadd(mn, mx), .5f); LR = fmaxf(sqrtf(vdot(vsub(mx, mn), vsub(mx, mn))) * .5f, 1.f) * 1.02f;
    Lf = vmul(vnorm(LDIR), -1); Lr = vnorm(vcross(Lf, v3(0, 1, 0))); Lu = vcross(Lr, Lf);
    for (int t = 0; t < ntd; t++) {
        float sx[3], sy[3], dp[3];
        for (int i = 0; i < 3; i++) { V3 d = vsub(td[t].w[i], Lc); sx[i] = (vdot(d, Lr) / LR * .5f + .5f) * SMN; sy[i] = (vdot(d, Lu) / LR * .5f + .5f) * SMN; dp[i] = vdot(d, Lf); }
        float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]); if (fabsf(area) < 1e-9f) continue; float ia = 1 / area;
        int x0 = (int)fmaxf(fminf(fminf(sx[0], sx[1]), sx[2]), 0), x1 = (int)fminf(fmaxf(fmaxf(sx[0], sx[1]), sx[2]) + 1, SMN - 1), y0 = (int)fmaxf(fminf(fminf(sy[0], sy[1]), sy[2]), 0), y1 = (int)fminf(fmaxf(fmaxf(sy[0], sy[1]), sy[2]) + 1, SMN - 1);
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            float px = x + .5f, py = y + .5f, w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) * ia, w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) * ia, w2 = 1 - w0 - w1;
            if (w0 < -0.002f || w1 < -0.002f || w2 < -0.002f) continue; float z = w0 * dp[0] + w1 * dp[1] + w2 * dp[2]; if (z < smap[y * SMN + x]) smap[y * SMN + x] = z;
        }
    }
}
static float shadow_at(V3 P, V3 n) {
    if (!smap) return 1; P = vadd(P, vmul(n, LR * 0.006f)); V3 d = vsub(P, Lc);
    float u = (vdot(d, Lr) / LR * .5f + .5f) * SMN, v = (vdot(d, Lu) / LR * .5f + .5f) * SMN, dep = vdot(d, Lf) - LR * 0.008f; int iu = (int)u, iv = (int)v;
    if (iu < 1 || iv < 1 || iu >= SMN - 1 || iv >= SMN - 1) return 1; float lit = 0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) lit += dep <= smap[(iv + dy) * SMN + iu + dx];
    return lit * (1.f / 9);
}
static void shade_pass(const Cam *c) {
    V3 L = vnorm(LDIR), Lf2 = vnorm(v3(-.6f, .3f, -.5f)); size_t N = (size_t)RW * RH;
    for (size_t i = 0; i < N; i++) {
        int r = rid[i]; if (r <= 0) continue; const TD *d = &td[r - 1]; float w0 = rb0[i], w1 = rb1[i], w2 = 1 - w0 - w1;
        if (!c->ortho) { w0 *= d->cl[0]; w1 *= d->cl[1]; w2 *= d->cl[2]; float s = w0 + w1 + w2; if (s > 1e-12f) { s = 1 / s; w0 *= s; w1 *= s; w2 *= s; } }
        V3 n = vnorm(vadd(vadd(vmul(d->n[0], w0), vmul(d->n[1], w1)), vmul(d->n[2], w2))); if (d->flip) n = vmul(n, -1);
        float ar = (d->col >> 16 & 255) / 255.f, ag = (d->col >> 8 & 255) / 255.f, ab = (d->col & 255) / 255.f; ar *= ar; ag *= ag; ab *= ab; float rr, gg, bb;
        if (!mode3d) { float k = 0.92f + 0.08f * fmaxf(0, vdot(n, L)); k *= k; rr = ar * k; gg = ag * k; bb = ab * k; }
        else {
            V3 P = vadd(vadd(vmul(d->w[0], w0), vmul(d->w[1], w1)), vmul(d->w[2], w2)), V = c->ortho ? vmul(c->fwd, -1) : vnorm(vsub(c->pos, P));
            float ndl = fmaxf(0, vdot(n, L)), sh = ndl > 0 ? shadow_at(P, n) : 1, hemi = 0.17f + 0.20f * (n.y * .5f + .5f), fill = 0.16f * fmaxf(0, vdot(n, Lf2)), diff = 0.95f * ndl * sh;
            float nh = ndl > 0 ? fmaxf(0, vdot(n, vnorm(vadd(L, V)))) : 0, n2 = nh * nh, n4 = n2 * n2, n8 = n4 * n4, n16 = n8 * n8, n32 = n16 * n16, sp = d->spec * n32 * n8 * sh;
            float rm = 1 - fmaxf(0, vdot(n, V)); rm = 0.14f * rm * rm * rm; float lt = hemi + fill + diff;
            rr = ar * lt + sp + rm * 0.55f; gg = ag * lt + sp + rm * 0.6f; bb = ab * lt + sp + rm * 0.9f;
        }
        int R = (int)(sqrtf(clampf(rr, 0, 1)) * 255.f + .5f), G = (int)(sqrtf(clampf(gg, 0, 1)) * 255.f + .5f), B = (int)(sqrtf(clampf(bb, 0, 1)) * 255.f + .5f); rfb[i] = 0xff000000u | (R << 16) | (G << 8) | B;
    }
}
static void outline_pass(void) {   /* viền cam quanh vật đang chọn, tìm từ bộ đệm id */
    if (SEL < 0 || SEL >= NO) return; int st = SS * 3 / 2; if (st < 1) st = 1;
    for (int y = st; y < RH - st; y++) for (int x = st; x < RW - st; x++) {
        size_t i = (size_t)y * RW + x; int r = rid[i]; if (r <= 0 || td[r - 1].obj != SEL) continue;
        int q0 = rid[i - st], q1 = rid[i + st], q2 = rid[i - (size_t)st * RW], q3 = rid[i + (size_t)st * RW];
        if (q0 <= 0 || td[q0 - 1].obj != SEL || q1 <= 0 || td[q1 - 1].obj != SEL || q2 <= 0 || td[q2 - 1].obj != SEL || q3 <= 0 || td[q3 - 1].obj != SEL) rfb[i] = 0xfff5a524;
    }
}
static void line_d(const Cam *c, V3 a, V3 b, u32 col, int alpha, int depth, int width) {
    if (!c->ortho) {
        float za = vdot(vsub(a, c->pos), c->fwd), zb2 = vdot(vsub(b, c->pos), c->fwd);
        if (za < 0.1f && zb2 < 0.1f) return;
        if (za < 0.1f) a = vadd(a, vmul(vsub(b, a), (0.1f - za) / (zb2 - za))); else if (zb2 < 0.1f) b = vadd(b, vmul(vsub(a, b), (0.1f - zb2) / (za - zb2)));
    }
    float x0, y0, c0, x1, y1, c1; if (!proj(c, a, &x0, &y0, &c0, NULL) || !proj(c, b, &x1, &y1, &c1, NULL)) return;
    float dx = x1 - x0, dy = y1 - y0; int n = (int)fmaxf(fabsf(dx), fabsf(dy)); if (n > 30000) return; if (!n) n = 1;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n, cl = c0 + (c1 - c0) * t; int x = (int)(x0 + dx * t), y = (int)(y0 + dy * t);
        for (int j = 0; j < width; j++) for (int k = 0; k < width; k++) {
            int px = x + k - width / 2, py = y + j - width / 2; if (px < 0 || px >= RW || py < 0 || py >= RH) continue; size_t q = (size_t)py * RW + px;
            if (depth) { float eps = c->ortho ? 0.02f : fabsf(cl) * 0.004f + 1e-5f; if (cl < rzb[q] - eps) continue; }
            rfb[q] = alpha >= 255 ? col : mixc(rfb[q], col, alpha);
        }
    }
}
static void tri_aa(u32 *buf, int bw, int bh, float x0, float y0, float x1, float y1, float x2, float y2, u32 col) {   /* tam giác khử răng cưa theo khoảng cách tới cạnh */
    float px[3] = {x0, x1, x2}, py[3] = {y0, y1, y2}, area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (fabsf(area) < 1e-4f) return; float sg = area > 0 ? 1.f : -1.f;
    int bx0 = (int)fmaxf(floorf(fminf(fminf(x0, x1), x2)) - 1, 0), bx1 = (int)fminf(ceilf(fmaxf(fmaxf(x0, x1), x2)) + 1, bw - 1), by0 = (int)fmaxf(floorf(fminf(fminf(y0, y1), y2)) - 1, 0), by1 = (int)fminf(ceilf(fmaxf(fmaxf(y0, y1), y2)) + 1, bh - 1);
    float len[3]; for (int i = 0; i < 3; i++) { int j = (i + 1) % 3; len[i] = hypotf(px[j] - px[i], py[j] - py[i]); if (len[i] < 1e-6f) return; }
    for (int y = by0; y <= by1; y++) for (int x = bx0; x <= bx1; x++) {
        float cx = x + .5f, cy = y + .5f, m = 1e9f;
        for (int i = 0; i < 3; i++) { int j = (i + 1) % 3; float d = sg * ((px[j] - px[i]) * (cy - py[i]) - (py[j] - py[i]) * (cx - px[i])) / len[i]; if (d < m) m = d; }
        float cov = clampf(m + 0.5f, 0, 1); if (cov <= 0) continue; size_t q = (size_t)y * bw + x; buf[q] = cov >= 0.999f ? col : mixc(buf[q], col, (int)(cov * 255));
    }
}
static float gizmo_len(void) { Cam c = cam_get(0); if (c.ortho) return 48.f / c.f; float z = SEL >= 0 ? vdot(vsub(O[SEL].p, c.pos), c.fwd) : cdist; return fmaxf(z, 0.5f) * 0.16f; }
static int gizmo_handle(const Cam *c, int a, float *hx, float *hy, float *dxn, float *dyn) {   /* tâm mũi tên của trục a, theo toạ độ của camera c */
    if (SEL < 0 || SEL >= NO) return 0; float L = gizmo_len(), sx, sy, cl, tx, ty; V3 p = O[SEL].p;
    if (!proj(c, p, &sx, &sy, &cl, NULL) || !proj(c, vadd(p, vmul(AX[a], L)), &tx, &ty, &cl, NULL)) return 0;
    float dx = tx - sx, dy = ty - sy, l = hypotf(dx, dy); if (l < 1e-3f) return 0; dx /= l; dy /= l;
    *hx = tx; *hy = ty; *dxn = dx; *dyn = dy; return 1;
}
static int gz_hover = -1;
static int gizmo_pick(int x, int y) {
    if (SEL < 0 || SEL >= NO) return -1; Cam c = cam_get(0); float best = 11.f * S; int ba = -1;
    for (int a = 0; a < (mode3d ? 3 : 2); a++) { float hx, hy, dx, dy; if (gizmo_handle(&c, a, &hx, &hy, &dx, &dy)) { float d = hypotf(hx - 5 * S * dx - x, hy - 5 * S * dy - y); if (d < best) { best = d; ba = a; } } }
    return ba;
}
static void render_gizmo(void) {
    if (SEL < 0 || SEL >= NO) return; Cam c = cam_get(1); Obj *o = &O[SEL];
    for (int a = 0; a < (mode3d ? 3 : 2); a++) {
        float hx, hy, dx, dy; if (!gizmo_handle(&c, a, &hx, &hy, &dx, &dy)) continue; u32 col = (a == gz_hover) ? 0xfffacc15u : AXC[a];
        float hl = 11.f * S * SS, hw = 4.5f * S * SS;
        float ox, oy, cl; proj(&c, o->p, &ox, &oy, &cl, NULL); float bx = hx - dx * hl, by = hy - dy * hl;
        /* thân mũi tên: dải đường 2D dày */
        int n = (int)hypotf(bx - ox, by - oy); for (int i = 0; i <= n; i++) { float t = n ? (float)i / n : 0; int x = (int)(ox + (bx - ox) * t), y = (int)(oy + (by - oy) * t);
            for (int j = -SS; j <= SS; j++) for (int k = -SS; k <= SS; k++) { int px = x + k, py = y + j; if (px >= 0 && px < RW && py >= 0 && py < RH) rfb[(size_t)py * RW + px] = col; } }
        tri_aa(rfb, RW, RH, hx, hy, bx - dy * hw, by + dx * hw, bx + dy * hw, by - dx * hw, col);
    }
   }
static void render_view(int ss) {
    SS = ss; RW = (VX1 - VX0) * ss; RH = (VY1 - VY0) * ss; if (RW <= 0 || RH <= 0) return; size_t N = (size_t)RW * RH; static size_t cap;
    if (N > cap) { cap = N; free(rfb); free(rzb); free(rb0); free(rb1); free(rid); rfb = malloc(N * 4); rzb = malloc(N * 4); rb0 = malloc(N * 4); rb1 = malloc(N * 4); rid = malloc(N * 4); }
    for (int y = 0; y < RH; y++) { float t = (float)y / RH; u32 bg = mode3d ? shade(0xff323846, 1.0f - 0.45f * t) : 0xff1d2027; size_t r = (size_t)y * RW; for (int x = 0; x < RW; x++) { rfb[r + x] = bg; rzb[r + x] = -1e30f; rid[r + x] = 0; } }
    Cam c = cam_get(1); build_td(&c); if (mode3d) shadow_build();
    for (int t = 0; t < ntd; t++) if (td[t].vis) raster_vis(t);
    shade_pass(&c); outline_pass();
    if (mode3d) {
        for (int i = -12; i <= 12; i++) { int major = i % 5 == 0; float fa = 1.f - fabsf((float)i) / 14.f; int al = (int)((major ? 120 : 55) * fa); u32 gc = 0xff9aa3b8;
            line_d(&c, v3(i, 0, -12), v3(i, 0, 12), i == 0 ? AXC[2] : gc, i == 0 ? 150 : al, 1, SS); line_d(&c, v3(-12, 0, i), v3(12, 0, i), i == 0 ? AXC[0] : gc, i == 0 ? 150 : al, 1, SS); }
    } else {
        float hw = (VX1 - VX0) * .5f / zoom2, hh = (VY1 - VY0) * .5f / zoom2, st = zoom2 >= 20 ? 1.f : 5.f;
        for (float x = floorf((cx2 - hw) / st) * st; x <= cx2 + hw; x += st) line_d(&c, v3(x, cy2 - hh, 0), v3(x, cy2 + hh, 0), x == 0 ? AXC[1] : 0xff9aa3b8, x == 0 ? 150 : (fmodf(fabsf(x), 5) < 0.01f ? 60 : 30), 0, SS);
        for (float y = floorf((cy2 - hh) / st) * st; y <= cy2 + hh; y += st) line_d(&c, v3(cx2 - hw, y, 0), v3(cx2 + hw, y, 0), y == 0 ? AXC[0] : 0xff9aa3b8, y == 0 ? 150 : (fmodf(fabsf(y), 5) < 0.01f ? 60 : 30), 0, SS);
    }
    render_gizmo();
    /* thu nhỏ về màn hình (lấy trung bình SSxSS) + bộ đệm id để chọn vật */
    int div = ss * ss;
    for (int y = 0; y < VY1 - VY0; y++) for (int x = 0; x < VX1 - VX0; x++) {
        unsigned r = 0, g = 0, b = 0; for (int j = 0; j < ss; j++) for (int k = 0; k < ss; k++) { u32 p = rfb[(size_t)(y * ss + j) * RW + x * ss + k]; r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; }
        size_t o = (size_t)(VY0 + y) * W + VX0 + x; fb[o] = 0xff000000u | ((r / div) << 16) | ((g / div) << 8) | (b / div);
        int q = rid[(size_t)(y * ss + ss / 2) * RW + x * ss + ss / 2]; idb[o] = q > 0 ? td[q - 1].obj + 1 : 0;
    }
}

/* ================= tệp .gkproj v2 (chunk SCEN) ================= */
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

static void bf(Buf *b, float f) { u32 v; memcpy(&v, &f, 4); b32(b, v); }
static void bv(Buf *b, V3 v) { bf(b, v.x); bf(b, v.y); bf(b, v.z); }
static void scene_pack(Buf *b) {
    u8 m = (u8)mode3d; bput(b, &m, 1); bf(b, cyaw); bf(b, cpitch); bf(b, cdist); bf(b, zoom2); bf(b, cx2); bf(b, cy2); bv(b, ctarget); bf(b, tlen); b32(b, (u32)NO);
    for (int i = 0; i < NO; i++) { Obj *o = &O[i]; bput(b, o->name, 24); u8 h[4] = {(u8)o->kind, (u8)o->vis, (u8)o->nk, 0}; bput(b, h, 4); b32(b, o->col); bv(b, o->p); bv(b, o->r); bv(b, o->s);
        for (int k = 0; k < o->nk; k++) { bf(b, o->k[k].t); bv(b, o->k[k].p); bv(b, o->k[k].r); bv(b, o->k[k].s); } }
}
typedef struct { const u8 *p; size_t n, pos; int err; } Rd;
static const u8 *rd(Rd *r, size_t k) { if (r->err || r->pos + k > r->n) { r->err = 1; return NULL; } const u8 *q = r->p + r->pos; r->pos += k; return q; }
static u32 rdu(Rd *r) { const u8 *q = rd(r, 4); return q ? r32(q) : 0; }
static float rdf(Rd *r) { u32 v = rdu(r); float f; memcpy(&f, &v, 4); return isfinite(f) ? f : 0; }
static V3 rdv(Rd *r) { V3 v; v.x = rdf(r); v.y = rdf(r); v.z = rdf(r); return v; }
static int scene_unpack(const u8 *p, size_t n) {
    Rd r = {p, n, 0, 0}; Scene *T = calloc(1, sizeof(Scene)); if (!T) return 0;
    const u8 *m = rd(&r, 1); int md = m ? m[0] & 1 : 1; float a = rdf(&r), b = rdf(&r), c = rdf(&r), d = rdf(&r), e = rdf(&r), f = rdf(&r); V3 tg = rdv(&r); float tl = rdf(&r); u32 cnt = rdu(&r);
    if (r.err || cnt > MAXO) { free(T); return 0; }
    for (u32 i = 0; i < cnt && !r.err; i++) { Obj *o = &T->o[i]; const u8 *nm = rd(&r, 24), *h = rd(&r, 4); if (!nm || !h) break;
        memcpy(o->name, nm, 24); o->name[23] = 0; o->kind = h[0]; o->vis = h[1] & 1; o->nk = h[2]; if (o->kind >= K_N || o->nk > MAXK) { r.err = 1; break; }
        o->col = rdu(&r) | 0xff000000u; o->p = rdv(&r); o->r = rdv(&r); o->s = rdv(&r);
        for (int k = 0; k < o->nk; k++) { o->k[k].t = rdf(&r); o->k[k].p = rdv(&r); o->k[k].r = rdv(&r); o->k[k].s = rdv(&r); } }
    if (r.err) { free(T); return 0; }
    T->n = (int)cnt; T->sel = -1; SC = *T; free(T); mode3d = md; cyaw = a; cpitch = clampf(b, -89, 89); cdist = clampf(c, 0.5f, 500); zoom2 = clampf(d, 2, 800); cx2 = e; cy2 = f; ctarget = tg; tlen = tl > 0.5f ? tl : 5; return 1;
}
typedef struct { char type[4]; u32 len; u8 *data; } Chunk;
static Chunk *ext; static int next;
static void ext_free(void) { for (int i = 0; i < next; i++) free(ext[i].data); free(ext); ext = NULL; next = 0; }
static int doc_save(const char *path, const char *key) {
    int enc = key && *key; u32 salt = 0, st = 0; if (enc) { rand_bytes(&salt, 4); st = fnv(key, salt) | 1; }
    Buf o = {0}; bput(&o, "GKPJ", 4); u8 hd[4] = {2, (u8)enc, 0, 0}; bput(&o, hd, 4); b32(&o, 0); b32(&o, 0);
    if (enc) { b32(&o, salt); b32(&o, fnv(key, salt ^ 0x5bd1e995u)); }
    const char *meta = "GK KeyFL Editor " GK_VERSION; put_chunk(&o, "META", (const u8 *)meta, (u32)strlen(meta), &st);
    Buf sb = {0}; scene_pack(&sb); put_chunk(&o, "SCEN", sb.p, (u32)sb.n, &st); free(sb.p);
    for (int i = 0; i < next; i++) put_chunk(&o, ext[i].type, ext[i].data, ext[i].len, &st);
    FILE *f = fopen(path, "wb"); int ok = f && fwrite(o.p, 1, o.n, f) == o.n; if (f) fclose(f); free(o.p); return ok;
}
/* 0 ok, 1 lỗi đọc, 2 sai định dạng, 3 cần/sai khoá, 4 tệp .gkproj v1 (bản vẽ cũ) */
static int doc_load(const char *path, const char *key) {
    FILE *f = fopen(path, "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n < 20 || n > (1L << 30)) { fclose(f); return 2; }
    u8 *b = malloc(n); if (!b || fread(b, 1, n, f) != (size_t)n) { fclose(f); free(b); return 1; } fclose(f);
    int rc = 2, got = 0; Chunk *tx = NULL; int tn = 0; u8 *scen = NULL; size_t scen_n = 0;
    if (memcmp(b, "GKPJ", 4)) goto done; if (b[4] == 1) { rc = 4; goto done; } if (b[4] != 2) goto done;
    int enc = b[5] & 1; size_t pos = 16; u32 st = 0;
    if (enc) {
        if (!key || !*key) { rc = 3; goto done; } if (pos + 8 > (size_t)n) goto done;
        u32 salt = r32(b + pos), chk = r32(b + pos + 4); pos += 8; if (fnv(key, salt ^ 0x5bd1e995u) != chk) { rc = 3; goto done; } st = fnv(key, salt) | 1;
    }
    while (pos + 8 <= (size_t)n) {
        u32 len = r32(b + pos + 4); if (len > (size_t)n - pos - 8) goto done;
        u8 *pl = malloc(len ? len : 1); memcpy(pl, b + pos + 8, len); if (st) ks_xor(&st, pl, len); const char *t = (const char *)b + pos; pos += 8 + len;
        if (!memcmp(t, "META", 4)) free(pl);
        else if (!memcmp(t, "SCEN", 4)) { free(scen); scen = pl; scen_n = len; got = 1; }
        else { tx = realloc(tx, sizeof(Chunk) * (tn + 1)); memcpy(tx[tn].type, t, 4); tx[tn].len = len; tx[tn].data = pl; tn++; }
    }
    if (!got || !scene_unpack(scen, scen_n)) goto done;
    ext_free(); ext = tx; next = tn; tx = NULL; tn = 0; stack_clear(us, &un); stack_clear(rs, &rn); tnow = 0; playing = 0; rc = 0;
done:
    for (int i = 0; i < tn; i++) free(tx[i].data); free(tx); free(scen); free(b); return rc;
}
/* ================= xuất PNG (không nén, tự viết) ================= */
static u32 crc_tab[256];
static u32 crc32u(u32 c, const u8 *p, size_t n) {
    if (!crc_tab[1]) for (u32 i = 0; i < 256; i++) { u32 x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xedb88320u ^ (x >> 1) : x >> 1; crc_tab[i] = x; }
    c = ~c; while (n--) c = crc_tab[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}
static void be32(Buf *b, u32 v) { u8 t[4] = {(u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v}; bput(b, t, 4); }
static void png_chunk(Buf *o, const char *t, const u8 *d, size_t n) { be32(o, (u32)n); size_t at = o->n; bput(o, t, 4); if (n) bput(o, d, n); be32(o, crc32u(0, o->p + at, n + 4)); }

static int export_png(const char *path) {
    render_view(2); int w = VX1 - VX0, h = VY1 - VY0; if (w <= 0 || h <= 0) return 0;
    size_t rl = (size_t)w * 4 + 1, rawn = rl * h; u8 *raw = malloc(rawn); if (!raw) return 0;
    for (int y = 0; y < h; y++) { u8 *r = raw + rl * y; *r++ = 0; for (int x = 0; x < w; x++) { u32 c = fb[(size_t)(VY0 + y) * W + VX0 + x]; *r++ = c >> 16; *r++ = c >> 8; *r++ = c; *r++ = 255; } }
    Buf z = {0}; u8 zh[2] = {0x78, 0x01}; bput(&z, zh, 2); u32 a = 1, bb = 0;
    for (size_t i = 0; i < rawn; i++) { a = (a + raw[i]) % 65521; bb = (bb + a) % 65521; }
    for (size_t i = 0; i < rawn;) { size_t n = rawn - i > 65535 ? 65535 : rawn - i; u8 hh[5] = {(u8)(i + n >= rawn), (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8)}; bput(&z, hh, 5); bput(&z, raw + i, n); i += n; }
    be32(&z, (bb << 16) | a); free(raw);
    Buf o = {0}; static const u8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; bput(&o, sig, 8);
    Buf ih = {0}; be32(&ih, w); be32(&ih, h); u8 t[5] = {8, 6, 0, 0, 0}; bput(&ih, t, 5);
    png_chunk(&o, "IHDR", ih.p, ih.n); png_chunk(&o, "IDAT", z.p, z.n); png_chunk(&o, "IEND", NULL, 0);
    FILE *f = fopen(path, "wb"); int ok = f && fwrite(o.p, 1, o.n, f) == o.n; if (f) fclose(f); free(ih.p); free(z.p); free(o.p); return ok;
}

/* ================= giao diện ================= */
typedef struct { float r, g, b; } C3;
static void blend(int x, int y, C3 c, float a) {
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return; u32 *p = &fb[(size_t)y * W + x], d = *p; float ia = 1 - a;
    int r = (int)((d >> 16 & 255) * ia + c.r * 255.f * a + .5f), g = (int)((d >> 8 & 255) * ia + c.g * 255.f * a + .5f), b = (int)((d & 255) * ia + c.b * 255.f * a + .5f); *p = 0xff000000u | (r << 16) | (g << 8) | b;
}
#include "gk_fonts.h"
#include "gk_font.h"
static C3 c3(u32 c) { C3 r = {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f}; return r; }
static void sys_font_init(void) {   /* font hệ thống có đủ dấu tiếng Việt, dùng làm dự phòng cho chữ có dấu */
    static const char *fbk[] = {"/usr/share/fonts/google-noto/NotoSans-Regular.ttf", "/usr/share/fonts/google-noto-vf/NotoSans[wdth,wght].ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/system/fonts/Roboto-Regular.ttf", "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf", NULL};
    for (int i = 0; fbk[i]; i++) if (font_load(fbk[i])) { FS[0] = F; return; }
}
static int ascii_only(const char *s) { for (; *s; s++) if ((unsigned char)*s >= 0x80) return 0; return 1; }
static int fpick(const char *s, int bold) { if (!ascii_only(s) && FS[0].ok) { fsel(0); return bold; } fsel(bold ? 2 : 1); return 0; }
static float txt_w(const char *s, float px, int bold) { int syn = fpick(s, bold); return fnt_w(s, px, syn); }
static float txt(float x, float base, float px, const char *s, u32 col, int bold) { int syn = fpick(s, bold); return fnt_draw(x, base, px, s, c3(col), 1.f, syn); }
static void fbrect(int x, int y, int w, int h, u32 c) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > W) w = W - x; if (y + h > H) h = H - y;
    for (int j = 0; j < h; j++) { u32 *p = fb + (size_t)(y + j) * W + x; for (int i = 0; i < w; i++) p[i] = c; }
}
static void fbrra(float x, float y, float w, float h, float r, u32 col, float alpha) {   /* hình chữ nhật bo góc, mép mịn (SDF) */
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h); float mx2 = x + w * .5f, my2 = y + h * .5f, bx = w * .5f - r, by = h * .5f - r; C3 cc = c3(col);
    if (r > w * .5f) r = w * .5f; if (r > h * .5f) r = h * .5f; bx = w * .5f - r; by = h * .5f - r;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
        float qx = fabsf(px + .5f - mx2) - bx, qy = fabsf(py + .5f - my2) - by, ox = fmaxf(qx, 0), oy = fmaxf(qy, 0), d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
        float cov = clampf(.5f - d, 0, 1) * alpha; if (cov > 0) blend(px, py, cc, cov);
    }
}
#define fbrr(x, y, w, h, r, c) fbrra((x), (y), (w), (h), (r), (c), 1.f)
static void fb_resize(int w, int h) {
    free(fb); free(idb); W = w; H = h; fb = calloc((size_t)w * h, 4); idb = calloc((size_t)w * h, sizeof(int));
    S = h / 360; if (S < 1) S = 1; if (S > 4) S = 4; vdirty = 1;
}
enum { B_NEW = 1, B_OPEN, B_SAVE, B_PNG, B_UNDO, B_REDO, B_2D, B_3D, B_FIT, B_PLAY, B_KEY, B_DKEY, B_DUP, B_DEL, B_ADD = 20, B_PAL = 40, B_SEL = 100, B_EYE = 200, B_FLD = 300 };
typedef struct { int x, y, w, h, id; } Btn; static Btn btns[256]; static int nb;
enum { D_NONE, D_ORBIT, D_PAN, D_MOVE, D_AXIS, D_FIELD, D_TIME };
static int dmode, lastx, lasty, dx0, dfield, daxis; static float dval0;
static char cur_path[512] = "untitled.gkproj", key4[8]; static char msg[96]; static int msg_ttl; static int mx, my;
static void set_msg(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(msg, sizeof msg, f, a); va_end(a); msg_ttl = 240; }
#define ACC 0xff7c3aedu
#define PANEL 0xff14171du
#define EDGE 0xff262a33u
#define DIM 0xff8a93a6u
#define TXT 0xffe8eaf0u
#define PXB (5.9f * S)
#define PXS (5.0f * S)
#define TOP (26 * S)
#define LB (90 * S)
#define RB (118 * S)
#define ST (14 * S)
#define TL (42 * S)
static void ui_btn(int id, int x, int y, int w, int h, const char *label, int active) {
    if (nb < 256) btns[nb++] = (Btn){x, y, w, h, id};
    int hov = mx >= x && mx < x + w && my >= y && my < y + h; fbrr(x, y, w, h, 3.5f * S, active ? ACC : hov ? 0xff363c4a : 0xff262b36);
    if (label) txt(x + (w - txt_w(label, PXB, 0)) * .5f, y + h * .5f + PXB * .36f, PXB, label, active ? 0xffffffff : TXT, 0);
}
static int tl_x0, tl_x1, tl_y0, tl_y1;
static float *fld(int i) { return (float *)&O[SEL].p + i; }
static void fit(void) { cyaw = 35; cpitch = 25; cdist = 9; ctarget = v3(0, .5f, 0); zoom2 = 60; cx2 = cy2 = 0; }
static const char *base_name(const char *p) { const char *s = strrchr(p, '/'); const char *t = strrchr(p, '\\'); if (t > s) s = t; return s ? s + 1 : p; }
static void ui_draw(void) {
    nb = 0; VX0 = LB; VY0 = TOP; VX1 = W - RB; VY1 = H - ST - TL; char b[96];
    if (vdirty) {
        render_view((dmode != D_NONE || playing) ? 1 : 2); vdirty = 0;
        const char *chip = mode3d ? "3D  Perspective" : "2D  Orthographic"; float cw = txt_w(chip, PXS, 0) + 14 * S;
        fbrra(VX0 + 8 * S, VY0 + 8 * S, cw, 14 * S, 7 * S, 0xff0c0e12, 0.55f); txt(VX0 + 15 * S, VY0 + 8 * S + 9.6f * S, PXS, chip, 0xffc4cad8, 0);
    }
    /* thanh trên */
    fbrect(0, 0, W, TOP, 0xff101218); fbrect(0, TOP - 1, W, 1, EDGE);
    float tx = txt(9 * S, 17 * S, 8.2f * S, "GK KeyFL", 0xffffffff, 1); tx = txt(tx + 4 * S, 17 * S, 6.2f * S, "Editor", DIM, 0); int x = (int)tx + 18 * S, y = 5 * S, h = 16 * S;
    static const struct { int id; const char *l; } top[] = {{B_NEW,"New"},{B_OPEN,"Open"},{B_SAVE,"Save"},{B_PNG,"Export PNG"},{0,0},{B_UNDO,"Undo"},{B_REDO,"Redo"},{0,0},{B_2D,"2D"},{B_3D,"3D"},{B_FIT,"Fit"}};
    for (unsigned i = 0; i < sizeof top / sizeof *top; i++) {
        if (!top[i].id) { x += 8 * S; continue; }
        int w = (int)txt_w(top[i].l, PXB, 0) + 14 * S, act = (top[i].id == B_2D && !mode3d) || (top[i].id == B_3D && mode3d); ui_btn(top[i].id, x, y, w, h, top[i].l, act); x += w + 3 * S;
    }
    { const char *fn = base_name(cur_path); txt(W - txt_w(fn, PXS, 0) - 10 * S, 16.5f * S, PXS, fn, DIM, 0); }
    /* hierarchy */
    fbrect(0, TOP, LB, H - TOP - ST, PANEL); fbrect(LB - 1, TOP, 1, H - TOP - ST, EDGE); txt(9 * S, TOP + 14 * S, 4.8f * S, "HIERARCHY", DIM, 1);
    static const char *ab[K_N] = {"Cube", "Sphere", "Plane", "Quad", "Disc"};
    for (int i = 0; i < K_N; i++) { int bx = 5 * S + (i % 2) * 41 * S, by = TOP + 20 * S + (i / 2) * 15 * S; ui_btn(B_ADD + i, bx, by, 39 * S, 13 * S, NULL, 0); fbrr(bx + 5 * S, by + 4.5f * S, 4 * S, 4 * S, 2 * S, DEFCOL[i]); txt(bx + 12 * S, by + 9.4f * S, PXS, ab[i], TXT, 0); }
    int ry = TOP + 71 * S; fbrect(5 * S, ry - 4 * S, LB - 11 * S, 1, EDGE);
    for (int i = 0; i < NO && ry + 14 * S < H - ST; i++, ry += 16 * S) {
        ui_btn(B_SEL + i, 5 * S, ry, LB - 31 * S, 14 * S, NULL, SEL == i); txt(10 * S, ry + 10 * S, PXS, O[i].name, O[i].vis ? TXT : 0xff6b7385, 0);
        int ex = LB - 23 * S; ui_btn(B_EYE + i, ex, ry, 17 * S, 14 * S, NULL, 0); fbrra(ex + 3 * S, ry + 4 * S, 11 * S, 6 * S, 3 * S, O[i].vis ? 0xff9aa3b8 : 0xff3a4150, 1.f);
        if (O[i].vis) fbrr(ex + 6.5f * S, ry + 5.2f * S, 4 * S, 3.6f * S, 1.8f * S, 0xff14171d);
    }
    if (!NO) txt(9 * S, ry + 8 * S, PXS, "Add an object above", 0xff6b7385, 0);
    /* inspector */
    int rx = W - RB; fbrect(rx, TOP, RB, H - TOP - ST, PANEL); fbrect(rx, TOP, 1, H - TOP - ST, EDGE); txt(rx + 9 * S, TOP + 14 * S, 4.8f * S, "INSPECTOR", DIM, 1);
    if (SEL < 0 || SEL >= NO) txt(rx + 9 * S, TOP + 30 * S, PXS, "Select an object", 0xff6b7385, 0);
    else {
        Obj *o = &O[SEL]; txt(rx + 9 * S, TOP + 31 * S, 6.6f * S, o->name, 0xffffffff, 1); snprintf(b, sizeof b, "%s", KN[o->kind]); txt(rx + 9 * S, TOP + 41 * S, PXS * .95f, b, DIM, 0);
        static const char *rows[3] = {"Position", "Rotation", "Scale"}; static const char *ax[3] = {"X", "Y", "Z"};
        for (int r = 0; r < 3; r++) { int ry2 = TOP + 56 * S + r * 29 * S; txt(rx + 9 * S, ry2, PXS, rows[r], DIM, 0);
            for (int a = 0; a < 3; a++) { int fx = rx + 7 * S + a * 37 * S, id = B_FLD + r * 3 + a; ui_btn(id, fx, ry2 + 4 * S, 35 * S, 14 * S, NULL, dmode == D_FIELD && dfield == r * 3 + a);
                txt(fx + 4 * S, ry2 + 4 * S + 10 * S, PXS, ax[a], AXC[a], 1); snprintf(b, sizeof b, "%.1f", *fld(r * 3 + a)); txt(fx + 35 * S - txt_w(b, PXS, 0) - 4 * S, ry2 + 4 * S + 10 * S, PXS, b, TXT, 0); } }
        txt(rx + 9 * S, TOP + 146 * S, PXS, "Color", DIM, 0);
        for (int i = 0; i < 8; i++) { int px = rx + 7 * S + i * 13 * S; ui_btn(B_PAL + i, px, TOP + 150 * S, 12 * S, 12 * S, NULL, o->col == PAL[i]); fbrr(px + 1.5f * S, TOP + 151.5f * S, 9 * S, 9 * S, 4.5f * S, PAL[i]); }
        ui_btn(B_DUP, rx + 7 * S, TOP + 172 * S, 52 * S, 15 * S, "Duplicate", 0); ui_btn(B_DEL, rx + 62 * S, TOP + 172 * S, 48 * S, 15 * S, "Delete", 0);
        snprintf(b, sizeof b, "Keyframes: %d", o->nk); txt(rx + 9 * S, TOP + 201 * S, PXS, b, DIM, 0);
    }
    /* timeline */
    int ty = VY1; fbrect(LB, ty, VX1 - LB, TL, 0xff12141a); fbrect(LB, ty, VX1 - LB, 1, EDGE); int bx = LB + 7 * S;
    ui_btn(B_PLAY, bx, ty + 6 * S, 22 * S, 15 * S, NULL, playing);
    if (playing) { fbrr(bx + 7.5f * S, ty + 10 * S, 7 * S, 7 * S, S, 0xffffffff); } else tri_aa(fb, W, H, bx + 8.5f * S, ty + 9.5f * S, bx + 8.5f * S, ty + 17.5f * S, bx + 15.5f * S, ty + 13.5f * S, 0xffe8eaf0);
    ui_btn(B_KEY, bx + 26 * S, ty + 6 * S, 26 * S, 15 * S, "Key", 0); ui_btn(B_DKEY, bx + 55 * S, ty + 6 * S, 38 * S, 15 * S, "Del key", 0);
    snprintf(b, sizeof b, "%.2f / %.1f s", tnow, tlen); txt(bx + 1 * S, ty + 33 * S, PXS, b, DIM, 0);
    tl_x0 = LB + 112 * S; tl_x1 = VX1 - 12 * S; tl_y0 = ty + 8 * S; tl_y1 = ty + 32 * S; fbrr(tl_x0, tl_y0, tl_x1 - tl_x0, tl_y1 - tl_y0, 3 * S, 0xff1b1f27);
    for (float t = 0; t <= tlen + 0.001f; t += 0.5f) { int tx2 = tl_x0 + (int)((tl_x1 - tl_x0) * t / tlen), major = fmodf(t, 1) < 0.01f; fbrect(tx2, tl_y1 - (major ? 6 : 3) * S, S > 1 ? S / 2 + 1 : 1, (major ? 6 : 3) * S, 0xff3e4556);
        if (major) { snprintf(b, sizeof b, "%d", (int)(t + .5f)); txt(tx2 + 3 * S, tl_y0 + 8 * S, PXS * .9f, b, 0xff6b7385, 0); } }
    if (SEL >= 0 && SEL < NO) for (int k = 0; k < O[SEL].nk; k++) { float kx = tl_x0 + (tl_x1 - tl_x0) * O[SEL].k[k].t / tlen, ky = (tl_y0 + tl_y1) / 2 + 3 * S, r = 4.5f * S;
        tri_aa(fb, W, H, kx - r, ky, kx, ky - r, kx + r, ky, 0xfff5a524); tri_aa(fb, W, H, kx - r, ky, kx + r, ky, kx, ky + r, 0xfff5a524); }
    { float px = tl_x0 + (tl_x1 - tl_x0) * clampf(tnow / tlen, 0, 1); fbrect((int)px, tl_y0, S > 1 ? S / 2 + 1 : 1, tl_y1 - tl_y0, 0xffffffff); tri_aa(fb, W, H, px - 4 * S, tl_y0 - 4 * S, px + 4 * S + S / 2, tl_y0 - 4 * S, px + S / 4, tl_y0 + S, ACC); }
    /* trạng thái */
    fbrect(0, H - ST, W, ST, 0xff101218); fbrect(0, H - ST, W, 1, EDGE);
    snprintf(b, sizeof b, "%s   %d objects   t = %.1f s", mode3d ? "3D" : "2D", NO, tnow); txt(W - txt_w(b, PXS, 0) - 9 * S, H - ST + 10 * S, PXS, b, 0xff9aa3b5, 0);
    if (msg_ttl > 0) { txt(9 * S, H - ST + 10 * S, PXS, msg, 0xffffd54f, 0); msg_ttl--; }
}

/* ================= xử lý nhập ================= */
static void png_path(char *o, size_t n) { snprintf(o, n, "%s", cur_path); char *d = strrchr(o, '.'); if (d && !strchr(d, '/')) *d = 0; strncat(o, ".png", n - strlen(o) - 1); }
static void act(int id) {
    char p[560]; vdirty = 1;
    if (id == B_NEW) { scene_new(); fit(); add_obj(K_PLANE); add_obj(K_CUBE); SEL = -1; stack_clear(us, &un); set_msg("New scene"); }
    else if (id == B_OPEN) { int r = doc_load(cur_path, key4); if (!r) set_msg("Opened"); else set_msg(r == 3 ? "Needs 4key (GK_4KEY)" : r == 1 ? "Cannot read file" : r == 4 ? "Old paint file (v1)" : "Bad file"); }
    else if (id == B_SAVE) set_msg(doc_save(cur_path, key4) ? "Saved" : "Save failed");
    else if (id == B_PNG) { png_path(p, sizeof p); set_msg(export_png(p) ? "PNG exported" : "Export failed"); }
    else if (id == B_UNDO) { if (!do_undo(0)) set_msg("Nothing to undo"); } else if (id == B_REDO) { if (!do_undo(1)) set_msg("Nothing to redo"); }
    else if (id == B_2D) mode3d = 0; else if (id == B_3D) mode3d = 1; else if (id == B_FIT) fit();
    else if (id == B_PLAY) { playing = !playing; if (playing && tnow >= tlen) tnow = 0; }
    else if (id == B_KEY) set_msg(key_set() ? "Keyframe set" : "Select an object first"); else if (id == B_DKEY) set_msg(key_del() ? "Keyframe deleted" : "No key near this time");
    else if (id == B_DUP) dup_obj(); else if (id == B_DEL) del_obj();
    else if (id >= B_ADD && id < B_ADD + K_N) { if (add_obj(id - B_ADD) < 0) set_msg("Too many objects"); }
    else if (id >= B_PAL && id < B_PAL + 8) { if (SEL >= 0) { push_undo(); O[SEL].col = PAL[id - B_PAL]; } }
    else if (id >= B_SEL && id < B_SEL + MAXO) { if (id - B_SEL < NO) SEL = id - B_SEL; }
    else if (id >= B_EYE && id < B_EYE + MAXO) { if (id - B_EYE < NO) { push_undo(); O[id - B_EYE].vis ^= 1; } }
}
static void set_time_from_x(int x) { tnow = clampf((float)(x - tl_x0) / (tl_x1 - tl_x0), 0, 1) * tlen; apply_anim(); }
static void on_press(int x, int y, int b) {
    mx = x; my = y; lastx = x; lasty = y; vdirty = 1;
    int inv = x >= VX0 && x < VX1 && y >= VY0 && y < VY1;
    if (b == 2 && inv) { dmode = mode3d ? D_ORBIT : D_PAN; return; } if (b == 3 && inv) { dmode = D_PAN; return; } if (b != 1) return;
    for (int i = 0; i < nb; i++) if (x >= btns[i].x && x < btns[i].x + btns[i].w && y >= btns[i].y && y < btns[i].y + btns[i].h) {
        int id = btns[i].id; if (id >= B_FLD && id < B_FLD + 9) { if (SEL < 0) return; push_undo(); dmode = D_FIELD; dfield = id - B_FLD; dval0 = *fld(dfield); dx0 = x; return; }
        act(id); return; }
    if (x >= tl_x0 && x <= tl_x1 && y >= tl_y0 - 6 * S && y <= tl_y1) { dmode = D_TIME; playing = 0; set_time_from_x(x); return; }
    if (!inv) return;
    int ga = gizmo_pick(x, y); if (ga >= 0) { push_undo(); dmode = D_AXIS; daxis = ga; return; }
    int id = idb[(size_t)y * W + x]; if (id > 0) { SEL = id - 1; push_undo(); dmode = D_MOVE; } else SEL = -1;
}
static void on_motion(int x, int y) {
    int dx = x - lastx, dy = y - lasty; mx = x; my = y; lastx = x; lasty = y; Cam c = cam_get(0);
    if (dmode == D_NONE) { int inv = x >= VX0 && x < VX1 && y >= VY0 && y < VY1, hv = inv ? gizmo_pick(x, y) : -1; if (hv != gz_hover) { gz_hover = hv; vdirty = 1; } return; }
    vdirty = 1;
    if (dmode == D_ORBIT) { cyaw -= dx * 0.4f; cpitch = clampf(cpitch + dy * 0.4f, -85, 85); }
    else if (dmode == D_PAN) { if (mode3d) { float k = cdist * 2 * 0.4663f / (VY1 - VY0); ctarget = vadd(ctarget, vadd(vmul(c.right, -dx * k), vmul(c.up, dy * k))); } else { cx2 -= dx / zoom2; cy2 += dy / zoom2; } }
    else if (dmode == D_MOVE && SEL >= 0) { float z = 1, k, a1, a2, a3; if (mode3d) { proj(&c, O[SEL].p, &a1, &a2, &a3, &z); k = z * 2 * 0.4663f / (VY1 - VY0); } else k = 1 / zoom2;
        O[SEL].p = vadd(O[SEL].p, vadd(vmul(c.right, dx * k), vmul(c.up, -dy * k))); }
    else if (dmode == D_AXIS && SEL >= 0) { float L = gizmo_len(), s0x, s0y, s1x, s1y, cl; V3 p = O[SEL].p;
        if (proj(&c, p, &s0x, &s0y, &cl, NULL) && proj(&c, vadd(p, vmul(AX[daxis], L)), &s1x, &s1y, &cl, NULL)) { float vx = s1x - s0x, vy = s1y - s0y, l2 = vx * vx + vy * vy; if (l2 > 1) O[SEL].p = vadd(p, vmul(AX[daxis], (dx * vx + dy * vy) / l2 * L)); } }
    else if (dmode == D_FIELD && SEL >= 0) { float step = dfield < 3 ? 0.05f : dfield < 6 ? 1.f : 0.02f, v = dval0 + (x - dx0) / (float)S * step; if (dfield >= 6 && v < 0.05f) v = 0.05f; *fld(dfield) = v; }
    else if (dmode == D_TIME) set_time_from_x(x);
}
static void on_release(void) { dmode = D_NONE; vdirty = 1; }
static void on_wheel(float d) {
    if (mx < VX0 || mx >= VX1 || my < VY0 || my >= VY1) return; vdirty = 1;
    if (mode3d) cdist = clampf(cdist * (d > 0 ? 0.88f : 1.14f), 1, 100);
    else { float wx = cx2 + (mx - (VX0 + VX1) * .5f) / zoom2, wy = cy2 - (my - (VY0 + VY1) * .5f) / zoom2; zoom2 = clampf(zoom2 * (d > 0 ? 1.15f : 1 / 1.15f), 4, 400); cx2 = wx - (mx - (VX0 + VX1) * .5f) / zoom2; cy2 = wy + (my - (VY0 + VY1) * .5f) / zoom2; }
}
static void on_key(int ctrl, int shift, int c) {   /* c = ký tự thường ASCII; 127 = Delete */
    vdirty = 1;
    if (ctrl) { if (c == 'z') act(shift ? B_REDO : B_UNDO); else if (c == 'y') act(B_REDO); else if (c == 's') act(B_SAVE); else if (c == 'o') act(B_OPEN); else if (c == 'n') act(B_NEW); else if (c == 'e') act(B_PNG); else if (c == 'd') dup_obj(); return; }
    switch (c) { case 127: del_obj(); break; case ' ': act(B_PLAY); break; case 'k': act(B_KEY); break; case 'f': fit(); break; case '2': mode3d = 0; break; case '3': mode3d = 1; break; case '1': add_obj(K_CUBE); break; }
}
static void tick(float dt) { if (playing) { tnow += dt; if (tnow > tlen) tnow = 0; apply_anim(); vdirty = 1; } }

/* ================= SDL3 ================= */
#ifdef GK_SDL3
static int run_sdl(void) {
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("GK KeyFL Editor", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, NULL) : NULL; if (!ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetRenderVSync(ren, 1); SDL_Texture *tex = NULL; int tw = 0, th = 0, run = 1; float sx = 1, sy = 1; Uint64 last = SDL_GetTicks();
    fb_resize(1280, 720);
    while (run) {
        int pw = 0, ph = 0, ww = 0, wh = 0; SDL_GetWindowSizeInPixels(win, &pw, &ph); SDL_GetWindowSize(win, &ww, &wh);
        if (pw > 0 && ph > 0 && (pw != W || ph != H)) fb_resize(pw, ph);
        sx = ww > 0 ? (float)pw / ww : 1; sy = wh > 0 ? (float)ph / wh : 1;
        SDL_Event e;
        while (SDL_PollEvent(&e)) switch (e.type) {
            case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: run = 0; break;
            case SDL_EVENT_MOUSE_MOTION: on_motion((int)(e.motion.x * sx), (int)(e.motion.y * sy)); break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: on_press((int)(e.button.x * sx), (int)(e.button.y * sy), e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 : 3); break;
            case SDL_EVENT_MOUSE_BUTTON_UP: on_release(); break;
            case SDL_EVENT_MOUSE_WHEEL: on_wheel(e.wheel.y); break;
            case SDL_EVENT_KEY_DOWN: { SDL_Keycode k = e.key.key; int c = (k > 31 && k < 127) ? (int)k : (k == SDLK_DELETE || k == SDLK_BACKSPACE) ? 127 : 0; if (c) on_key((e.key.mod & SDL_KMOD_CTRL) != 0, (e.key.mod & SDL_KMOD_SHIFT) != 0, c); break; }
            default: break;
        }
        Uint64 now = SDL_GetTicks(); tick((now - last) / 1000.f); last = now;
        vdirty = 1; ui_draw();
        if (!tex || tw != W || th != H) { if (tex) SDL_DestroyTexture(tex); tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, W, H); tw = W; th = H; }
        if (tex) { SDL_UpdateTexture(tex, NULL, fb, W * 4); SDL_RenderClear(ren); SDL_RenderTexture(ren, tex, NULL, NULL); SDL_RenderPresent(ren); }
    }
    if (tex) SDL_DestroyTexture(tex); SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit(); return 0;
}
#endif

/* ================= chế độ không màn hình ================= */
static u32 scene_hash(void) { Buf b = {0}; scene_pack(&b); u32 h = 2166136261u; for (size_t i = 0; i < b.n; i++) { h ^= b.p[i]; h *= 16777619u; } free(b.p); return h; }
static void demo_scene(void) {
    scene_new(); int f = add_obj(K_PLANE); O[f].col = DEFCOL[K_PLANE]; int c = add_obj(K_CUBE); O[c].p = v3(-1.5f, .5f, 0); O[c].r = v3(0, 30, 0);
    int s = add_obj(K_SPHERE); O[s].p = v3(1.2f, .5f, .5f); O[s].col = PAL[2]; int q = add_obj(K_QUAD); O[q].p = v3(0, 1.4f, -2.5f); O[q].col = PAL[3];
    int d = add_obj(K_DISC); O[d].p = v3(3, 1.2f, -1.5f); O[d].col = PAL[4]; SEL = c; tnow = 0; key_set(); tnow = 2; O[c].p = v3(2.5f, .5f, 0); key_set(); tnow = 1; apply_anim(); stack_clear(us, &un); stack_clear(rs, &rn);
}
static int selftest(void) {
    int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
    build_meshes(); CHECK(MC[K_CUBE] == 12 && MC[K_PLANE] == 2 && MC[K_DISC] == 48 && MC[K_SPHERE] > 1000);
    fb_resize(1280, 720); demo_scene(); fit(); CHECK(NO == 5);
    CHECK(fabsf(O[1].p.x - 0.5f) < 1e-3f);                       /* nội suy keyframe: -1.5 -> 2.5, t=1 => 0.5 */
    tnow = 0; apply_anim(); CHECK(fabsf(O[1].p.x + 1.5f) < 1e-3f); tnow = 5; apply_anim(); CHECK(fabsf(O[1].p.x - 2.5f) < 1e-3f); tnow = 1; apply_anim();
    vdirty = 1; ui_draw(); int cx = (VX0 + VX1) / 2, cy = (VY0 + VY1) / 2; CHECK(idb[(size_t)cy * W + cx] > 0);   /* có vật ở giữa */
    int hit = -1; for (int y = VY0; y < VY1 && hit < 0; y++) for (int x = VX0; x < VX1; x++) if (idb[(size_t)y * W + x] == 2) { hit = y * W + x; break; }
    CHECK(hit >= 0); SEL = -1; if (hit >= 0) { on_press(hit % W, hit / W, 1); on_release(); CHECK(SEL == 1); }
    int n0 = NO; add_obj(K_SPHERE); CHECK(NO == n0 + 1); CHECK(do_undo(0) && NO == n0); CHECK(do_undo(1) && NO == n0 + 1); del_obj(); CHECK(NO == n0);
    u32 h1 = scene_hash(); CHECK(doc_save("/tmp/t1.gkproj", NULL)); scene_new(); CHECK(doc_load("/tmp/t1.gkproj", NULL) == 0); CHECK(scene_hash() == h1 && NO == n0);
    ext = malloc(sizeof(Chunk)); memcpy(ext[0].type, "KEYF", 4); ext[0].len = 5; ext[0].data = malloc(5); memcpy(ext[0].data, "hello", 5); next = 1;
    CHECK(doc_save("/tmp/t2.gkproj", "ab12")); CHECK(doc_load("/tmp/t2.gkproj", NULL) == 3); CHECK(doc_load("/tmp/t2.gkproj", "zzzz") == 3);
    scene_new(); ext_free(); CHECK(doc_load("/tmp/t2.gkproj", "ab12") == 0); CHECK(scene_hash() == h1 && next == 1 && !memcmp(ext[0].data, "hello", 5));
    CHECK(doc_load("/tmp/nonexistent.gkproj", NULL) == 1); vdirty = 1; ui_draw(); CHECK(export_png("/tmp/t1.png"));
    FILE *f = fopen("/tmp/bad.gkproj", "wb"); fputs("GKPJ garbage garbage garbage", f); fclose(f); CHECK(doc_load("/tmp/bad.gkproj", NULL) == 2);
    printf(fails ? "SELFTEST FAILED\n" : "SELFTEST OK\n"); return fails != 0;
}
int main(int argc, char **argv) {
    font_setup(A_Poppins_Regular, A_Poppins_Regular_len, A_Poppins_Bold, A_Poppins_Bold_len); sys_font_init();
    const char *e = getenv("GK_4KEY"); if (e) snprintf(key4, sizeof key4, "%.4s", e);
    const char *snap = NULL; int sw = 1280, sh = 720, havepath = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--version")) { puts("GK KeyFL Editor " GK_VERSION); return 0; }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) snprintf(key4, sizeof key4, "%.4s", argv[++i]);
        else if (!strcmp(argv[i], "--snap") && i + 1 < argc) { snap = argv[++i]; if (i + 2 < argc && atoi(argv[i + 1]) > 0) { sw = atoi(argv[++i]); sh = atoi(argv[++i]); } }
        else if (!strcmp(argv[i], "--embed") && i + 4 < argc) {   /* --embed in.gkproj TYPE file out.gkproj */
            build_meshes(); if (strlen(argv[i + 2]) != 4) { fprintf(stderr, "TYPE phai dung 4 ky tu\n"); return 1; }
            if (doc_load(argv[i + 1], key4)) { fprintf(stderr, "khong mo duoc %s\n", argv[i + 1]); return 1; }
            FILE *f = fopen(argv[i + 3], "rb"); if (!f) { fprintf(stderr, "khong doc duoc %s\n", argv[i + 3]); return 1; }
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); u8 *d = malloc(n ? n : 1); if (fread(d, 1, n, f) != (size_t)n) return 1; fclose(f);
            ext = realloc(ext, sizeof(Chunk) * (next + 1)); memcpy(ext[next].type, argv[i + 2], 4); ext[next].len = (u32)n; ext[next].data = d; next++;
            if (!doc_save(argv[i + 4], key4)) return 1; printf("da nhung %ld byte vao chunk %s\n", n, argv[i + 2]); return 0;
        } else if (argv[i][0] != '-') { snprintf(cur_path, sizeof cur_path, "%s", argv[i]); havepath = 1; }
    }
    build_meshes(); fb_resize(sw, sh); scene_new(); add_obj(K_PLANE); add_obj(K_CUBE); SEL = -1; stack_clear(us, &un);
    if (havepath) { int r = doc_load(cur_path, key4); if (r == 1) set_msg("NEW FILE"); else if (r == 3) set_msg("NEED 4KEY"); else if (r == 4) set_msg("OLD PAINT FILE (V1)"); else if (r) set_msg("BAD FILE"); }
    if (snap) {
        demo_scene(); mode3d = getenv("SNAP_2D") ? 0 : 1; if (!mode3d) { O[1].p.z = 0; } vdirty = 1; ui_draw();
        FILE *f = fopen(snap, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (size_t i = 0; i < (size_t)W * H; i++) { u8 c[3] = {(u8)(fb[i] >> 16), (u8)(fb[i] >> 8), (u8)fb[i]}; fwrite(c, 1, 3, f); } fclose(f); return 0;
    }
#ifdef GK_SDL3
    return run_sdl();
#else
    fprintf(stderr, "Ban build nay khong co cua so. Build voi SDL3: make (xem README).\n"); return 1;
#endif
}
