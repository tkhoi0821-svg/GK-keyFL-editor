/* gk_edit.h - Edit Mode (dinh / canh / mat), che do hien thi (Wireframe / Solid / Material), Camera + Bone, chia khung nhin.
 * Chen vao gk_editor.c ngay sau #include "gk_gpu.h" (can project, dline, zb, ib, cam, wm, set_msg...). */

/* ================= che do hien thi + wireframe ================= */
enum { SHD_WIRE, SHD_SOLID, SHD_MAT }; static int g_shade = SHD_MAT;
static int g_split, g_splitv, g_sec;   /* g_sec = 1 khi dang ve khung phu: khong ve gizmo / overlay sua */
static void wire_px(int x, int y, u32 c, int id) {
    if (x < vp[0] || x >= vp[2] || y < vp[1] || y >= vp[3]) return;
    fb[(size_t)y * W + x] = c;
    if (id >= 0) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int xx = x + dx, yy = y + dy; if (xx >= vp[0] && xx < vp[2] && yy >= vp[1] && yy < vp[3] && (ib[(size_t)yy * W + xx] < 0 || !dx == !dy)) ib[(size_t)yy * W + xx] = id; }
}
static void wire_seg(float fx0, float fy0, float fx1, float fy1, u32 c, int id) {
    if (fabsf(fx0) > 1e5f || fabsf(fy0) > 1e5f || fabsf(fx1) > 1e5f || fabsf(fy1) > 1e5f) return;
    int x0 = (int)fx0, y0 = (int)fy0, x1 = (int)fx1, y1 = (int)fy1, dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) { wire_px(x0, y0, c, id); if (x0 == x1 && y0 == y1) break; int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; } }
}
static void wire_line3(const float *a, const float *b, u32 c, int id) {
    float va[3], vb[3], sx0, sy0, sx1, sy1; to_view(a, va); to_view(b, vb);
    if (va[2] < NEAR_Z && vb[2] < NEAR_Z) return;
    if (va[2] < NEAR_Z) { float k = (NEAR_Z - va[2]) / (vb[2] - va[2]); for (int i = 0; i < 3; i++) va[i] += (vb[i] - va[i]) * k; va[2] = NEAR_Z; }
    if (vb[2] < NEAR_Z) { float k = (NEAR_Z - vb[2]) / (va[2] - vb[2]); for (int i = 0; i < 3; i++) vb[i] += (va[i] - vb[i]) * k; vb[2] = NEAR_Z; }
    proj_view(va, &sx0, &sy0); proj_view(vb, &sx1, &sy1); wire_seg(sx0, sy0, sx1, sy1, c, id);
}
static void wire_obj(int i) {   /* Wireframe: ve canh cua moi tam giac (nhin xuyen), ghi id de bam chon */
    Obj *o = &sc.o[i]; int mh = mesh_of(o), nt = MNT[mh]; if (nt < 1 || obj_offscreen(i, mh)) return;
    static float *sx, *sy; static u8 *ok; static size_t cap; size_t nv = (size_t)MNV[mh]; if (nv > cap) { cap = nv + nv / 4 + 64; sx = realloc(sx, cap * 4); sy = realloc(sy, cap * 4); ok = realloc(ok, cap); } if (!sx || !sy || !ok) { cap = 0; return; }
    for (size_t v = 0; v < nv; v++) { float w[3], vv[3]; m4_pt(&wm[i], MVp[mh] + 3 * v, w); to_view(w, vv); if (vv[2] < NEAR_Z) { ok[v] = 0; continue; } ok[v] = 1; proj_view(vv, &sx[v], &sy[v]); }
    u32 c = i == sc.sel ? 0xff00e5ff : mixc(o->col | 0xff000000u, 0xffb0b8c8, .45f); int stride = nt / 200000 + 1;
    for (int t = 0; t < nt; t += stride) for (int k = 0; k < 3; k++) { int a = MTp[mh][3 * t + k], b = MTp[mh][3 * t + (k + 1) % 3]; if (ok[a] && ok[b]) wire_seg(sx[a], sy[a], sx[b], sy[b], c, i); }
    stat_tris += nt;
}
static void wire_marker(int i) {   /* Camera: hinh chop khung nhin; Bone: hinh thoi tu goc den dau xuong; ghi id de bam chon */
    Obj *o = &sc.o[i]; u32 c = i == sc.sel ? 0xff00e5ff : (o->col | 0xff000000u); float L[12][3], P[12][3]; int n = 0;
    if (o->shape == SH_CAMERA) {
        static const float F[8][3] = {{0, 0, 0}, {-.8f, .45f, 1.2f}, {.8f, .45f, 1.2f}, {.8f, -.45f, 1.2f}, {-.8f, -.45f, 1.2f}, {-.4f, .5f, 1.2f}, {.4f, .5f, 1.2f}, {0, .78f, 1.2f}};
        for (int k = 0; k < 8; k++) m4_pt(&wm[i], F[k], P[k]); (void)L; (void)n;
        static const int E[12][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {2, 3}, {3, 4}, {4, 1}, {5, 6}, {6, 7}, {7, 5}, {0, 0}};
        for (int k = 0; k < 11; k++) wire_line3(P[E[k][0]], P[E[k][1]], c, i);
    } else {
        float len = o->range < .05f ? .05f : o->range, r = len * .12f, y1 = len * .15f; float Q[6][3] = {{0, 0, 0}, {0, len, 0}, {r, y1, 0}, {0, y1, r}, {-r, y1, 0}, {0, y1, -r}};
        for (int k = 0; k < 6; k++) m4_pt(&wm[i], Q[k], P[k]);
        for (int k = 2; k < 6; k++) { wire_line3(P[0], P[k], c, i); wire_line3(P[1], P[k], c, i); wire_line3(P[k], P[k == 5 ? 2 : k + 1], c, i); }
    }
}

/* ================= Edit Mode ================= */
enum { EO_NONE, EO_GRAB, EO_SCALE, EO_ROT, EO_EXTRUDE, EO_INSET, EO_BEVEL };
static int em_mode, em_m = -1, em_axis = -1;   /* em_mode: 0 dinh, 1 canh, 2 mat; em_axis: -1 tu do, 0..2 truc the gioi, 3 phap tuyen */
static u8 *em_sel;
typedef struct { MB mb; u8 *sel; } EmSnap;
#define EMH 24
static EmSnap em_h[EMH], em_r[EMH], em_ts; static int em_nh, em_nr, em_ts_ok;
static float em_m0x, em_m0y, em_s0x, em_s0y, em_cen[3], em_ndir[3], em_nsc = 1, em_rad = 1;
static float *e_sx, *e_sy, *e_iv; static u8 *e_vis; static size_t e_cap;
static void em_snapfree(EmSnap *s) { mb_free(&s->mb); free(s->sel); s->sel = NULL; }
static EmSnap em_capture(void) { EmSnap s; s.mb = mb_of(em_m); s.sel = malloc((size_t)MNV[em_m] + 1); memcpy(s.sel, em_sel, (size_t)MNV[em_m]); return s; }
static void em_restore(EmSnap *s) { MB c = mb_clone(&s->mb); mb_install(em_m, &c); free(em_sel); em_sel = malloc((size_t)s->mb.nv + 1); memcpy(em_sel, s->sel, (size_t)s->mb.nv); }
static void em_push(EmSnap *arr, int *n, EmSnap s) { if (*n == EMH) { em_snapfree(&arr[0]); memmove(arr, arr + 1, sizeof(EmSnap) * (EMH - 1)); (*n)--; } arr[(*n)++] = s; }
static void em_hist_clear(void) { for (int i = 0; i < em_nh; i++) em_snapfree(&em_h[i]); for (int i = 0; i < em_nr; i++) em_snapfree(&em_r[i]); em_nh = em_nr = 0; if (em_ts_ok) { em_snapfree(&em_ts); em_ts_ok = 0; } }
static int em_hist(int redo) {   /* Ctrl+Z / Ctrl+Y trong Edit Mode */
    EmSnap *from = redo ? em_r : em_h, *to = redo ? em_h : em_r; int *nf = redo ? &em_nr : &em_nh, *nt = redo ? &em_nh : &em_nr; if (!*nf) return 0;
    em_push(to, nt, em_capture()); EmSnap s = from[--*nf]; em_restore(&s); em_snapfree(&s); vp_force = 1; return 1;
}
static void em_exit(void) {
    if (g_edit_obj < 0) return; em_hist_clear(); em_op = 0; free(em_sel); em_sel = NULL; g_edit_obj = -1; em_m = -1; vp_force = 1; mesh_gen++;
}
static int em_enter(void) {
    if (mode2d || sc.sel < 0 || sc.sel >= sc.n) { set_msg("EDIT MODE NEEDS A 3D OBJECT"); return 0; } Obj *o = &sc.o[sc.sel];
    if (o->shape == SH_EMPTY || o->shape == SH_LIGHT || o->shape == SH_CAMERA || o->shape == SH_BONE) { set_msg("SELECT A MESH OBJECT FIRST"); return 0; }
    sc_push(); int conv = 0;
    if (o->shape != SH_MESH) { if (convert_obj_to_mesh(sc.sel) < 0) { set_msg("CANNOT EDIT THIS SHAPE"); return 0; } conv = 1; }
    int m = MESH0 + o->mesh; MB b = mb_of(m); mb_weld(&b); if (b.nt < 1) { mb_free(&b); set_msg("EMPTY MESH"); return 0; } mb_install(m, &b);
    em_hist_clear(); free(em_sel); em_m = m; g_edit_obj = sc.sel; em_sel = calloc((size_t)MNV[m] + 1, 1); em_op = 0; em_axis = -1; vp_force = 1;
    set_msg(conv ? "EDIT MODE (CONVERTED TO MESH)  TAB: EXIT" : "EDIT MODE  TAB: EXIT"); return 1;
}
static int em_count(void) { int n = 0; for (int v = 0; v < MNV[em_m]; v++) n += em_sel[v]; return n; }
static int em_face_count(void) { int n = 0; for (int t = 0; t < MNT[em_m]; t++) { int *q = MTp[em_m] + 3 * t; n += em_sel[q[0]] && em_sel[q[1]] && em_sel[q[2]]; } return n; }
static void em_project(void) {
    if (g_edit_obj < 0 || em_m < 0) return; size_t nv = (size_t)MNV[em_m];
    if (nv > e_cap) { e_cap = nv + nv / 4 + 64; e_sx = realloc(e_sx, e_cap * 4); e_sy = realloc(e_sy, e_cap * 4); e_iv = realloc(e_iv, e_cap * 4); e_vis = realloc(e_vis, e_cap); }
    if (!e_sx || !e_sy || !e_iv || !e_vis) { e_cap = 0; return; }
    for (size_t v = 0; v < nv; v++) {
        float w[3], vv[3]; m4_pt(&wm[g_edit_obj], MVp[em_m] + 3 * v, w); to_view(w, vv);
        if (vv[2] < NEAR_Z) { e_vis[v] = 0; continue; } proj_view(vv, &e_sx[v], &e_sy[v]); e_iv[v] = 1.f / vv[2]; e_vis[v] = 1;
        int px = (int)e_sx[v], py = (int)e_sy[v];
        if (px < vp[0] || px >= vp[2] || py < vp[1] || py >= vp[3]) { e_vis[v] = 3; continue; }   /* ngoai khung nhin */
        float z = zb[(size_t)py * W + px]; if (z > e_iv[v] * 1.06f + 1e-5f) e_vis[v] = 2;   /* bi che boi be mat gan hon */
    }
}
static void em_overlay(void) {
    if (g_edit_obj < 0 || em_m < 0 || !em_sel || g_sec) return; em_project(); if (!e_cap) return; int nv = MNV[em_m], nt = MNT[em_m];
    if (nt <= 90000) for (int t = 0; t < nt; t++) for (int k = 0; k < 3; k++) {
        int a = MTp[em_m][3 * t + k], b = MTp[em_m][3 * t + (k + 1) % 3]; if (!e_vis[a] || !e_vis[b]) continue; if (a > b) continue;   /* a > b: canh chung ve mot lan */
        int hid = e_vis[a] == 2 && e_vis[b] == 2; u32 c = em_sel[a] && em_sel[b] ? (hid ? 0xff7a4f10 : 0xffffa726) : (hid ? 0xff2a303c : 0xff8e9ab0);
        dline(e_sx[a], e_sy[a], e_sx[b], e_sy[b], c, 1);
    }
    if (em_mode == 2) for (int t = 0; t < nt; t++) { int *q = MTp[em_m] + 3 * t; if (!(em_sel[q[0]] && em_sel[q[1]] && em_sel[q[2]]) || !e_vis[q[0]] || !e_vis[q[1]] || !e_vis[q[2]]) continue;
        float cx = (e_sx[q[0]] + e_sx[q[1]] + e_sx[q[2]]) / 3, cy = (e_sy[q[0]] + e_sy[q[1]] + e_sy[q[2]]) / 3; for (int dy = -S; dy <= S; dy++) for (int dx = -S; dx <= S; dx++) vpix((int)cx + dx, (int)cy + dy, 0xffffa726); }
    if (nv <= 40000) for (int v = 0; v < nv; v++) {
        if (e_vis[v] != 1 && !(e_vis[v] == 2 && em_sel[v])) continue; int r = em_sel[v] ? 2 * S + S / 2 : 1 + S; u32 c = em_sel[v] ? 0xffffa726 : 0xffe8ecf4;
        for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) vpix((int)e_sx[v] + dx, (int)e_sy[v] + dy, (abs(dx) == r || abs(dy) == r) ? 0xff0b0d11 : c);
    }
}
static int em_pick(int x, int y, int add) {
    em_project(); if (!e_cap) return 0; int nv = MNV[em_m], nt = MNT[em_m]; float fx = (float)x, fy = (float)y;
    if (em_mode == 0) {
        float best = 10.f * S; int bv = -1; for (int v = 0; v < nv; v++) if (e_vis[v] == 1) { float d = hypotf(e_sx[v] - fx, e_sy[v] - fy); if (d < best) { best = d; bv = v; } }
        if (!add) memset(em_sel, 0, (size_t)nv); if (bv >= 0) em_sel[bv] = add ? !em_sel[bv] : 1; return bv >= 0;
    }
    if (em_mode == 1) {
        float best = 7.f * S; int ba = -1, bb = -1;
        for (int t = 0; t < nt; t++) for (int k = 0; k < 3; k++) {
            int a = MTp[em_m][3 * t + k], b = MTp[em_m][3 * t + (k + 1) % 3]; if (e_vis[a] != 1 || e_vis[b] != 1) continue;
            float dx = e_sx[b] - e_sx[a], dy = e_sy[b] - e_sy[a], l2 = dx * dx + dy * dy, u = l2 > 1e-6f ? ((fx - e_sx[a]) * dx + (fy - e_sy[a]) * dy) / l2 : 0; u = u < 0 ? 0 : u > 1 ? 1 : u;
            float d = hypotf(e_sx[a] + dx * u - fx, e_sy[a] + dy * u - fy); if (d < best) { best = d; ba = a; bb = b; }
        }
        if (!add) memset(em_sel, 0, (size_t)nv); if (ba >= 0) { int on = add && em_sel[ba] && em_sel[bb]; em_sel[ba] = em_sel[bb] = !on; } return ba >= 0;
    }
    float bz = -1; int bt = -1;
    for (int t = 0; t < nt; t++) {
        int *q = MTp[em_m] + 3 * t; if (e_vis[q[0]] == 0 || e_vis[q[1]] == 0 || e_vis[q[2]] == 0) continue;
        float ax = e_sx[q[0]], ay = e_sy[q[0]], bx = e_sx[q[1]], by = e_sy[q[1]], cx = e_sx[q[2]], cy = e_sy[q[2]], d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy); if (fabsf(d) < 1e-6f) continue;
        float l1 = ((by - cy) * (fx - cx) + (cx - bx) * (fy - cy)) / d, l2 = ((cy - ay) * (fx - cx) + (ax - cx) * (fy - cy)) / d, l3 = 1 - l1 - l2; if (l1 < 0 || l2 < 0 || l3 < 0) continue;
        float iv = l1 * e_iv[q[0]] + l2 * e_iv[q[1]] + l3 * e_iv[q[2]], z = zb[(size_t)(int)fy * W + (int)fx]; if (z > iv * 1.06f + 1e-5f) continue; if (iv > bz) { bz = iv; bt = t; }
    }
    if (!add) memset(em_sel, 0, (size_t)nv);
    if (bt >= 0) { int *q = MTp[em_m] + 3 * bt, on = add && em_sel[q[0]] && em_sel[q[1]] && em_sel[q[2]]; for (int k = 0; k < 3; k++) em_sel[q[k]] = !on; } return bt >= 0;
}
static void em_select_all(void) { int n = MNV[em_m]; if (em_count()) memset(em_sel, 0, (size_t)n); else memset(em_sel, 1, (size_t)n); }
/* ---- thao tac modal: bat dau -> cap nhat theo chuot (khoi phuc anh chup roi ap dung lai) -> xac nhan / huy ---- */
static void em_axis_dir(int ax, float *d) { if (ax == 3) { memcpy(d, em_ndir, 12); return; } d[0] = ax == 0; d[1] = ax == 1; d[2] = ax == 2; }
static float em_along(float dmx, float dmy, const float *d) {   /* do dich theo huong the gioi d (don vi the gioi) suy ra tu chuyen dong chuot tren man hinh */
    float p1[3] = {em_cen[0] + d[0], em_cen[1] + d[1], em_cen[2] + d[2]}, s1x, s1y, iv; if (!project(p1, &s1x, &s1y, &iv)) return 0;
    float ex = s1x - em_s0x, ey = s1y - em_s0y, l2 = ex * ex + ey * ey; return l2 < 1e-3f ? 0 : (dmx * ex + dmy * ey) / l2;
}
static void em_begin(int op, int x, int y) {
    if (em_count() == 0) { set_msg("SELECT SOMETHING FIRST"); return; }
    if ((op == EO_EXTRUDE || op == EO_INSET) && em_face_count() == 0) { set_msg("SELECT A FACE (ALL 3 VERTICES OF A TRIANGLE)"); return; }
    if (em_ts_ok) em_snapfree(&em_ts); em_ts = em_capture(); em_ts_ok = 1; em_op = op; em_axis = op == EO_EXTRUDE ? 3 : -1; em_m0x = (float)x; em_m0y = (float)y;
    float c[3] = {0, 0, 0}, nl[3] = {0, 0, 0}; int n = 0; const float *V = MVp[em_m]; int *T = MTp[em_m];
    for (int v = 0; v < MNV[em_m]; v++) if (em_sel[v]) { c[0] += V[3 * v]; c[1] += V[3 * v + 1]; c[2] += V[3 * v + 2]; n++; }
    for (int k = 0; k < 3; k++) c[k] /= n; m4_pt(&wm[g_edit_obj], c, em_cen);
    for (int t = 0; t < MNT[em_m]; t++) { int *q = T + 3 * t; if (!(em_sel[q[0]] && em_sel[q[1]] && em_sel[q[2]])) continue; const float *a = V + 3 * q[0], *b = V + 3 * q[1], *d = V + 3 * q[2];
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], wx = d[0] - a[0], wy = d[1] - a[1], wz = d[2] - a[2]; nl[0] += uy * wz - uz * wy; nl[1] += uz * wx - ux * wz; nl[2] += ux * wy - uy * wx; }
    float l = sqrtf(nl[0] * nl[0] + nl[1] * nl[1] + nl[2] * nl[2]); if (l < 1e-12f) { nl[0] = 0; nl[1] = 1; nl[2] = 0; l = 1; } for (int k = 0; k < 3; k++) nl[k] /= l;
    const float *M = wm[g_edit_obj].m; float w3[3] = {M[0] * nl[0] + M[1] * nl[1] + M[2] * nl[2], M[4] * nl[0] + M[5] * nl[1] + M[6] * nl[2], M[8] * nl[0] + M[9] * nl[1] + M[10] * nl[2]};
    em_nsc = sqrtf(w3[0] * w3[0] + w3[1] * w3[1] + w3[2] * w3[2]); if (em_nsc < 1e-6f) em_nsc = 1; for (int k = 0; k < 3; k++) em_ndir[k] = w3[k] / em_nsc;
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx2[3] = {-1e9f, -1e9f, -1e9f}; for (int v = 0; v < MNV[em_m]; v++) for (int k = 0; k < 3; k++) { if (V[3 * v + k] < mn[k]) mn[k] = V[3 * v + k]; if (V[3 * v + k] > mx2[k]) mx2[k] = V[3 * v + k]; }
    em_rad = fmaxf(mx2[0] - mn[0], fmaxf(mx2[1] - mn[1], mx2[2] - mn[2])) * .5f; if (em_rad < 1e-3f) em_rad = 1;
    float iv; if (!project(em_cen, &em_s0x, &em_s0y, &iv)) { em_s0x = (float)((vp[0] + vp[2]) / 2); em_s0y = (float)((vp[1] + vp[3]) / 2); }
}
static void em_apply(int x, int y) {
    if (!em_op || !em_ts_ok) return; MB c = mb_clone(&em_ts.mb); u8 *sel = malloc((size_t)c.nv + 1); memcpy(sel, em_ts.sel, (size_t)c.nv);
    float dmx = x - em_m0x, dmy = y - em_m0y; M4 Mw = wm[g_edit_obj], Mi = m4_inv_aff(&Mw);
    if (em_op == EO_GRAB || em_op == EO_SCALE || em_op == EO_ROT) {
        float dw[3] = {0, 0, 0}, fs = 1, ang = 0, ax[3] = {cam.fx, cam.fy, cam.fz};
        if (em_op == EO_GRAB) {
            if (em_axis < 0) { float vv[3]; to_view(em_cen, vv); float k = (vv[2] > NEAR_Z ? vv[2] : 1) / cam.fpx; for (int i = 0; i < 3; i++) dw[i] = ((i == 0 ? cam.rx : i == 1 ? cam.ry : cam.rz) * dmx - (i == 0 ? cam.ux : i == 1 ? cam.uy : cam.uz) * dmy) * k; if (g_ctrl) for (int i = 0; i < 3; i++) dw[i] = roundf(dw[i] / .25f) * .25f; }
            else { float d[3]; em_axis_dir(em_axis, d); float t = em_along(dmx, dmy, d); if (g_ctrl) t = roundf(t / .25f) * .25f; for (int i = 0; i < 3; i++) dw[i] = d[i] * t; }
        } else if (em_op == EO_SCALE) {
            float d0 = hypotf(em_m0x - em_s0x, em_m0y - em_s0y), d1 = hypotf(x - em_s0x, y - em_s0y); if (d0 < 8) d0 = 8; fs = d1 / d0; if (g_ctrl) fs = roundf(fs / .1f) * .1f; if (fs < .01f) fs = .01f;
        } else {
            ang = atan2f(y - em_s0y, x - em_s0x) - atan2f(em_m0y - em_s0y, em_m0x - em_s0x); if (g_ctrl) ang = roundf(ang / .2617994f) * .2617994f; if (em_axis >= 0 && em_axis < 3) { ax[0] = ax[1] = ax[2] = 0; ax[em_axis] = 1; } else ang = -ang;
        }
        float ca = cosf(ang), sa = sinf(ang);
        for (int v = 0; v < c.nv; v++) if (sel[v]) {
            float w[3], r[3]; m4_pt(&Mw, c.v + 3 * v, w); float p[3] = {w[0] - em_cen[0], w[1] - em_cen[1], w[2] - em_cen[2]};
            if (em_op == EO_SCALE) { if (em_axis >= 0 && em_axis < 3) { float d[3]; em_axis_dir(em_axis, d); float dd = p[0] * d[0] + p[1] * d[1] + p[2] * d[2]; for (int i = 0; i < 3; i++) p[i] += d[i] * dd * (fs - 1); } else for (int i = 0; i < 3; i++) p[i] *= fs; }
            else if (em_op == EO_ROT) { float dot = p[0] * ax[0] + p[1] * ax[1] + p[2] * ax[2], cr[3] = {ax[1] * p[2] - ax[2] * p[1], ax[2] * p[0] - ax[0] * p[2], ax[0] * p[1] - ax[1] * p[0]}; for (int i = 0; i < 3; i++) p[i] = p[i] * ca + cr[i] * sa + ax[i] * dot * (1 - ca); }
            for (int i = 0; i < 3; i++) w[i] = em_cen[i] + p[i] + dw[i]; m4_pt(&Mi, w, r); memcpy(c.v + 3 * v, r, 12);
        }
    } else if (em_op == EO_EXTRUDE) {
        float t = em_along(dmx, dmy, em_ndir); if (g_ctrl) t = roundf(t / .25f) * .25f; if (!mb_extrude(&c, &sel, t / em_nsc, 0)) { mb_free(&c); free(sel); return; }
    } else if (em_op == EO_INSET) {
        float f = fabsf(dmx) / (200.f * S); if (f > .95f) f = .95f; if (!mb_extrude(&c, &sel, 0, f)) { mb_free(&c); free(sel); return; }
    } else if (em_op == EO_BEVEL) {
        float wd = (dmx > 0 ? dmx : 0) / (150.f * S) * em_rad; if (!mb_bevel(&c, &sel, wd)) { mb_free(&c); free(sel); return; }
    }
    mb_install(em_m, &c); free(em_sel); em_sel = sel; vp_force = 1;
}
static void em_confirm(void) { if (!em_op) return; em_push(em_h, &em_nh, em_ts); em_ts_ok = 0; for (int i = 0; i < em_nr; i++) em_snapfree(&em_r[i]); em_nr = 0; em_op = 0; vp_force = 1; set_msg("%d VERTS  %d TRIS", MNV[em_m], MNT[em_m]); }
static void em_cancel(void) { if (!em_op) return; if (em_ts_ok) { em_restore(&em_ts); em_snapfree(&em_ts); em_ts_ok = 0; } em_op = 0; vp_force = 1; set_msg("CANCELLED"); }
static void em_delete(void) {
    if (em_count() == 0) { set_msg("SELECT SOMETHING FIRST"); return; } EmSnap s = em_capture(); MB c = mb_clone(&s.mb); u8 *sel = malloc((size_t)c.nv + 1); memcpy(sel, em_sel, (size_t)c.nv);
    int n = mb_delete(&c, &sel, em_mode != 2); if (n <= 0) { mb_free(&c); free(sel); em_snapfree(&s); set_msg("NOTHING TO DELETE"); return; }
    mb_install(em_m, &c); free(em_sel); em_sel = sel; em_push(em_h, &em_nh, s); for (int i = 0; i < em_nr; i++) em_snapfree(&em_r[i]); em_nr = 0; vp_force = 1; set_msg("DELETED %d FACES", n);
}
static int em_key(int ctrl, int shift, int c) {   /* tra ve 1 neu phim da duoc Edit Mode xu ly */
    (void)shift;
    if (em_op) {
        if (c == 10) { em_confirm(); return 1; } if (c == 27) { em_cancel(); return 1; }
        if (em_op == EO_GRAB || em_op == EO_SCALE || em_op == EO_ROT) { int ax = c == 'x' ? 0 : c == 'y' ? 1 : c == 'z' ? 2 : -1; if (ax >= 0) { em_axis = em_axis == ax ? -1 : ax; em_apply((int)mx, (int)my); return 1; } }
        return 1;
    }
    if (ctrl) { if (c == 'z') { if (!em_hist(shift)) set_msg("NOTHING TO UNDO"); return 1; } if (c == 'y') { if (!em_hist(1)) set_msg("NOTHING TO REDO"); return 1; } return 0; }
    switch (c) {
        case 9: em_exit(); set_msg("OBJECT MODE"); return 1;
        case '1': em_mode = 0; set_msg("VERTEX SELECT"); return 1; case '2': em_mode = 1; set_msg("EDGE SELECT"); return 1; case '3': em_mode = 2; set_msg("FACE SELECT"); return 1;
        case 'a': em_select_all(); return 1;
        case 'g': em_begin(EO_GRAB, (int)mx, (int)my); return 1; case 's': em_begin(EO_SCALE, (int)mx, (int)my); return 1; case 'r': em_begin(EO_ROT, (int)mx, (int)my); return 1;
        case 'e': em_begin(EO_EXTRUDE, (int)mx, (int)my); if (em_op) em_apply((int)mx, (int)my); return 1;
        case 'i': em_begin(EO_INSET, (int)mx, (int)my); if (em_op) em_apply((int)mx, (int)my); return 1;
        case 'b': em_begin(EO_BEVEL, (int)mx, (int)my); if (em_op) em_apply((int)mx, (int)my); return 1;
        case 'x': case 127: em_delete(); return 1;
    }
    return 0;
}

/* ================= camera trong cuoc (camera view) + chia khung nhin ================= */
static int camview_target(void) {   /* doi tuong camera dung de nhin qua: camera dang chon, neu khong thi camera dau tien */
    if (sc.sel >= 0 && sc.sel < sc.n && sc.o[sc.sel].shape == SH_CAMERA) return sc.sel; for (int i = 0; i < sc.n; i++) if (sc.o[i].shape == SH_CAMERA) return i; return -1;
}
static void camview_toggle(void) {
    if (mode2d) { set_msg("CAMERA VIEW NEEDS 3D"); return; } if (g_camview >= 0) { g_camview = -1; set_msg("CAMERA VIEW OFF"); vp_force = 1; return; }
    int c = camview_target(); if (c < 0) { set_msg("NO CAMERA IN SCENE (ADD > CAMERA)"); return; } g_camview = c; vp_force = 1; set_msg("CAMERA VIEW: %s", sc.o[c].name);
}
static void draw_viewport(int x0, int y0, int x1, int y1) {   /* khung 3D: mot khung, hoac chia doi (trai: nhin chinh, phai: Top / Front / Right / Camera chi de xem) */
    if (!g_split || mode2d) { draw_scene_cached(x0, y0, x1, y1); return; }
    int mid = (x0 + x1) / 2; float yw = cyaw, pt = cpit; int scv = g_camview, sr = g_render; static const float VY[3] = {0, 0, 1.5707963f}, VP[3] = {1.5707f, 0, 0};
    g_sec = 1; g_render = R_CPU; g_camview = -1;
    if (g_splitv == 3) { int c = camview_target(); if (c >= 0) g_camview = c; else { cyaw = VY[0]; cpit = VP[0]; } } else { cyaw = VY[g_splitv]; cpit = VP[g_splitv]; }
    g_half = g_slow; draw_scene(mid + S, y0, x1, y1); g_half = 0;
    cyaw = yw; cpit = pt; g_camview = scv; g_render = sr; g_sec = 0; g_pt_pending = 0;
    draw_scene_cached(x0, y0, mid, y1);
}
