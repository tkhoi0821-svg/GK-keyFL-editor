/* GK KeyFL Editor - vật lý thân cứng gọn: cầu / hộp trục chính / mặt phẳng vô hạn. Chạy khi bấm Play, Stop trả cảnh về như cũ.
 * Mỗi vật có chế độ Off / Static / Dynamic (Inspector > PHYSICS), độ nảy (Bounce) và khối lượng (Mass).
 * Giải bằng xung lực tuần tự trên nhiều bước con (dt/180 s), có ma sát Coulomb, ngưỡng nảy (nghỉ thì không rung) và ngủ khi gần đứng yên. */
#define PH_G 9.81f
static struct {
    int n, id[MAXO], type[MAXO], hf_m[MAXO], hf_n[MAXO];   /* type: 0 hộp, 1 cầu, 2 mặt phẳng, 3 địa hình (heightfield) */
    float hf_o[MAXO][3], hf_s[MAXO][3];
    float c[MAXO][3], c0[MAXO][3], v[MAXO][3], h[MAXO][3], pn[MAXO][3], inv[MAXO], e[MAXO], p0[MAXO][3], rest[MAXO]; unsigned char touch[MAXO];
} PH;
static void phys_swap(int to_initial) {   /* lưu dự án lúc đang mô phỏng thì ghi vị trí ban đầu, không ghi vị trí đã rơi */
    static float keep[MAXO][3];
    for (int b = 0; b < PH.n; b++) { if (PH.inv[b] == 0) continue; float *p = sc.o[PH.id[b]].p; if (to_initial) { memcpy(keep[b], p, 12); memcpy(p, PH.p0[b], 12); } else memcpy(p, keep[b], 12); }
}
static void phys_begin(void) {
    world_all(); PH.n = 0; memset(PH.touch, 0, sizeof PH.touch); memset(PH.rest, 0, sizeof PH.rest);
    for (int i = 0; i < sc.n && PH.n < MAXO; i++) {
        Obj *o = &sc.o[i]; if (!o->phys || !o->active || !vis[i] || mode2d) continue;
        int sh = o->shape; if (sh != SH_CUBE && sh != SH_SPHERE && sh != SH_PLANE && sh != SH_CYL && sh != SH_MESH) continue;
        int b = PH.n; const M4 *w = &wm[i]; PH.id[b] = i; PH.e[b] = o->bounce; memcpy(PH.p0[b], o->p, 12); memset(PH.v[b], 0, 12);
        if (sh == SH_PLANE) {
            float nx = w->m[1], ny = w->m[5], nz = w->m[9], l = sqrtf(nx * nx + ny * ny + nz * nz); if (l < 1e-6f) continue;
            PH.type[b] = 2; PH.c[b][0] = w->m[3]; PH.c[b][1] = w->m[7]; PH.c[b][2] = w->m[11]; PH.pn[b][0] = nx / l; PH.pn[b][1] = ny / l; PH.pn[b][2] = nz / l; PH.inv[b] = 0;
        } else if (sh == SH_MESH && o->mesh >= 0 && o->mesh < nmesh && !strncmp(MNAME[o->mesh], "Terrain", 7) && MNV[MESH0 + o->mesh] > 4 && (int)sqrtf((float)MNV[MESH0 + o->mesh] + .5f) * (int)sqrtf((float)MNV[MESH0 + o->mesh] + .5f) == MNV[MESH0 + o->mesh]
                   && fabsf(w->m[1]) + fabsf(w->m[2]) + fabsf(w->m[4]) + fabsf(w->m[6]) + fabsf(w->m[8]) + fabsf(w->m[9]) < 1e-3f * (fabsf(w->m[0]) + fabsf(w->m[5]) + fabsf(w->m[10]))) {   /* địa hình không xoay: va chạm theo bề mặt thật */
            PH.type[b] = 3; PH.hf_m[b] = o->mesh; PH.hf_n[b] = (int)sqrtf((float)MNV[MESH0 + o->mesh] + .5f); PH.inv[b] = 0;
            PH.hf_o[b][0] = w->m[3]; PH.hf_o[b][1] = w->m[7]; PH.hf_o[b][2] = w->m[11]; PH.hf_s[b][0] = w->m[0]; PH.hf_s[b][1] = w->m[5]; PH.hf_s[b][2] = w->m[10];
            if (PH.hf_s[b][0] <= 0 || PH.hf_s[b][1] <= 0 || PH.hf_s[b][2] <= 0) continue;
        } else {
            int mh = mesh_of(o); if (!MNT[mh]) continue; const float *bb = mesh_bb(mh); float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
            for (int q = 0; q < 8; q++) { float p[3] = {q & 1 ? bb[3] : bb[0], q & 2 ? bb[4] : bb[1], q & 4 ? bb[5] : bb[2]}, v[3]; m4_pt(w, p, v); for (int k = 0; k < 3; k++) { if (v[k] < mn[k]) mn[k] = v[k]; if (v[k] > mx[k]) mx[k] = v[k]; } }
            for (int k = 0; k < 3; k++) { PH.c[b][k] = (mn[k] + mx[k]) / 2; PH.h[b][k] = (mx[k] - mn[k]) / 2; }
            PH.type[b] = sh == SH_SPHERE ? 1 : 0; if (PH.type[b] == 1) { float r = fminf(PH.h[b][0], fminf(PH.h[b][1], PH.h[b][2])); PH.h[b][0] = PH.h[b][1] = PH.h[b][2] = r; }
            PH.inv[b] = o->phys == 1 ? 1.f / fmaxf(o->mass, .05f) : 0;
        }
        memcpy(PH.c0[b], PH.c[b], 12); PH.n++;
    }
    if (getenv("GK_PHDBG")) for (int b = 0; b < PH.n; b++) fprintf(stderr, "PHB %s type=%d c=(%.2f %.2f %.2f) h=(%.2f %.2f %.2f) inv=%.2f\n", sc.o[PH.id[b]].name, PH.type[b], PH.c[b][0], PH.c[b][1], PH.c[b][2], PH.h[b][0], PH.h[b][1], PH.h[b][2], PH.inv[b]);
    ph_on = 1;
}
static void phys_end(void) {   /* Stop: trả vị trí ban đầu của các vật động */
    if (ph_on) for (int b = 0; b < PH.n; b++) if (PH.inv[b] > 0 && PH.id[b] < sc.n) memcpy(sc.o[PH.id[b]].p, PH.p0[b], 12);
    ph_on = 0; PH.n = 0;
}
/* độ cao địa hình tại (x, z) thế giới, đúng theo tam giác của lưới (đường chéo b-c), kèm độ dốc */
static float ph_hf_h(int b, float x, float z, float *gx, float *gz) { return hf_height(MVp[MESH0 + PH.hf_m[b]], PH.hf_n[b], PH.hf_o[b], PH.hf_s[b], x, z, gx, gz); }
static float ph_hf_h_old(int b, float x, float z, float *gx, float *gz) {
    const float *V = MVp[MESH0 + PH.hf_m[b]]; int N = PH.hf_n[b]; const float *o = PH.hf_o[b], *s = PH.hf_s[b];
    float u = ((x - o[0]) / s[0] + .5f) * (N - 1), v = ((z - o[2]) / s[2] + .5f) * (N - 1), lim = N - 1 - 1e-3f; u = u < 0 ? 0 : u > lim ? lim : u; v = v < 0 ? 0 : v > lim ? lim : v;
    int i = (int)u, j = (int)v; float fu = u - i, fv = v - j;
    float h00 = V[3 * (j * N + i) + 1], h10 = V[3 * (j * N + i + 1) + 1], h01 = V[3 * ((j + 1) * N + i) + 1], h11 = V[3 * ((j + 1) * N + i + 1) + 1], h, du, dv;
    if (fu + fv <= 1) { h = h00 + fu * (h10 - h00) + fv * (h01 - h00); du = h10 - h00; dv = h01 - h00; } else { h = h11 + (1 - fu) * (h01 - h11) + (1 - fv) * (h10 - h11); du = h11 - h01; dv = h11 - h10; }
    *gx = s[1] * du / (s[0] / (N - 1)); *gz = s[1] * dv / (s[2] / (N - 1)); return o[1] + s[1] * h;
}
/* tìm va chạm giữa a và b; n: pháp tuyến hướng từ b sang a; trả về độ xuyên (<= 0: không chạm) */
static float ph_contact(int a, int b, float *n) {
    int ta = PH.type[a], tb = PH.type[b]; const float *ca = PH.c[a], *cb = PH.c[b], *ha = PH.h[a], *hb = PH.h[b];
    if (ta == 3 || tb == 3) {   /* địa hình */
        int o = ta == 3 ? b : a, hf = ta == 3 ? a : b; float sgn = ta == 3 ? -1.f : 1.f; const float *co = PH.c[o], *ho = PH.h[o]; float gx, gz;
        if (PH.type[o] == 1) {
            float H = ph_hf_h(hf, co[0], co[2], &gx, &gz), nl = sqrtf(1 + gx * gx + gz * gz), d = (co[1] - H) / nl; if (d >= ho[0]) return 0;
            n[0] = -gx / nl * sgn; n[1] = 1.f / nl * sgn; n[2] = -gz / nl * sgn; return ho[0] - d;
        }
        float bottom = co[1] - ho[1], best = 0, bg[2] = {0, 0};
        for (int k = 0; k < 5; k++) { float px = co[0] + (k == 0 ? 0 : (k & 1 ? ho[0] : -ho[0])), pz = co[2] + (k == 0 ? 0 : (k & 2 ? ho[2] : -ho[2])), g0, g1; float H = ph_hf_h(hf, px, pz, &g0, &g1) - bottom; if (H > best) { best = H; bg[0] = g0; bg[1] = g1; } }
        if (best <= 0) return 0; float nl = sqrtf(1 + bg[0] * bg[0] + bg[1] * bg[1]); n[0] = -bg[0] / nl * sgn; n[1] = 1.f / nl * sgn; n[2] = -bg[1] / nl * sgn; return best / nl;
    }
    if (tb == 2 || ta == 2) {   /* mặt phẳng: luôn là b để gọn */
        int o = ta == 2 ? b : a, pl = ta == 2 ? a : b; float sgn = ta == 2 ? -1.f : 1.f; const float *N = PH.pn[pl], *co = PH.c[o], *ho = PH.h[o];
        float d = (co[0] - PH.c[pl][0]) * N[0] + (co[1] - PH.c[pl][1]) * N[1] + (co[2] - PH.c[pl][2]) * N[2];
        float rb = PH.type[o] == 1 ? ho[0] : ho[0] * fabsf(N[0]) + ho[1] * fabsf(N[1]) + ho[2] * fabsf(N[2]);
        if (d >= rb) return 0; for (int k = 0; k < 3; k++) n[k] = N[k] * sgn; return rb - d;
    }
    if (ta == 1 && tb == 1) {
        float d[3] = {ca[0] - cb[0], ca[1] - cb[1], ca[2] - cb[2]}, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), r = ha[0] + hb[0];
        if (l >= r) return 0; if (l < 1e-6f) { n[0] = 0; n[1] = 1; n[2] = 0; return r; } for (int k = 0; k < 3; k++) n[k] = d[k] / l; return r - l;
    }
    if (ta == 1 || tb == 1) {   /* cầu - hộp */
        int s = ta == 1 ? a : b, bx = ta == 1 ? b : a; float sgn = ta == 1 ? 1.f : -1.f; const float *cs = PH.c[s], *cx = PH.c[bx], *hx = PH.h[bx]; float r = PH.h[s][0], q[3], d[3], l2 = 0; int inside = 1;
        for (int k = 0; k < 3; k++) { float lo = cx[k] - hx[k], hi = cx[k] + hx[k]; q[k] = fminf(fmaxf(cs[k], lo), hi); d[k] = cs[k] - q[k]; l2 += d[k] * d[k]; if (d[k] != 0) inside = 0; }
        if (!inside) { float l = sqrtf(l2); if (l >= r) return 0; for (int k = 0; k < 3; k++) n[k] = sgn * d[k] / l; return r - l; }
        int ax = 0; float best = 1e30f, sg = 1; for (int k = 0; k < 3; k++) { float up = cx[k] + hx[k] - cs[k], dn = cs[k] - (cx[k] - hx[k]); float m = fminf(up, dn); if (m < best) { best = m; ax = k; sg = up < dn ? 1.f : -1.f; } }
        n[0] = n[1] = n[2] = 0; n[ax] = sgn * sg; return best + r;
    }
    {   /* hộp - hộp (AABB) */
        float best = 1e30f; int ax = 0; float sg = 1;
        for (int k = 0; k < 3; k++) { float dd = ca[k] - cb[k], ov = ha[k] + hb[k] - fabsf(dd); if (ov <= 0) return 0; if (ov < best) { best = ov; ax = k; sg = dd >= 0 ? 1.f : -1.f; } }
        n[0] = n[1] = n[2] = 0; n[ax] = sg; return best;
    }
}
static void ph_resolve(int a, int b, const float *n, float depth) {
    float ia = PH.inv[a], ib = PH.inv[b], is = ia + ib; if (is == 0) return;
    float corr = fmaxf(depth - .002f, 0) * .8f / is; for (int k = 0; k < 3; k++) { PH.c[a][k] += n[k] * corr * ia; PH.c[b][k] -= n[k] * corr * ib; }
    float vr[3] = {PH.v[a][0] - PH.v[b][0], PH.v[a][1] - PH.v[b][1], PH.v[a][2] - PH.v[b][2]}, vn = vr[0] * n[0] + vr[1] * n[1] + vr[2] * n[2];
    PH.touch[a] = PH.touch[b] = 1; if (vn >= 0) return;
    float e = vn > -1.f ? 0 : (PH.e[a] + PH.e[b]) * .5f, j = -(1 + e) * vn / is;
    for (int k = 0; k < 3; k++) { PH.v[a][k] += n[k] * j * ia; PH.v[b][k] -= n[k] * j * ib; }
    float v2[3] = {PH.v[a][0] - PH.v[b][0], PH.v[a][1] - PH.v[b][1], PH.v[a][2] - PH.v[b][2]}, vn2 = v2[0] * n[0] + v2[1] * n[1] + v2[2] * n[2];
    float t[3] = {v2[0] - n[0] * vn2, v2[1] - n[1] * vn2, v2[2] - n[2] * vn2}, tl = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    if (tl > 1e-5f) { float jt = fminf(tl / is, .5f * j); for (int k = 0; k < 3; k++) { float d = -t[k] / tl * jt; PH.v[a][k] += d * ia; PH.v[b][k] -= d * ib; } }
}
static void phys_tick(float dt) {
    if (!ph_on) phys_begin(); if (PH.n == 0 || dt <= 0) return;
    int ns = (int)ceilf(dt * 180.f); if (ns < 1) ns = 1; if (ns > 8) ns = 8; float h = dt / ns;
    for (int s = 0; s < ns; s++) {
        memset(PH.touch, 0, sizeof PH.touch);
        for (int b = 0; b < PH.n; b++) if (PH.inv[b] > 0) { PH.v[b][1] -= PH_G * h; for (int k = 0; k < 3; k++) { PH.v[b][k] *= 1.f - .05f * h; PH.c[b][k] += PH.v[b][k] * h; } }
        for (int it = 0; it < 6; it++)
            for (int a = 0; a < PH.n; a++) for (int b = a + 1; b < PH.n; b++) {
                if (PH.inv[a] == 0 && PH.inv[b] == 0) continue; float n[3], d = ph_contact(a, b, n); if (d > 0) ph_resolve(a, b, n, d); }
        for (int b = 0; b < PH.n; b++) if (PH.inv[b] > 0) {   /* ngủ: chỉ khi chạm và gần đứng yên liên tục 0.35 s (không ngủ giữa không trung) */
            float *v = PH.v[b]; if (PH.touch[b] && v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < .0036f) { PH.rest[b] += h; if (PH.rest[b] > .35f) v[0] = v[1] = v[2] = 0; } else PH.rest[b] = 0; }
    }
    for (int b = 0; b < PH.n; b++) if (PH.inv[b] > 0) {   /* ghi lại vị trí cục bộ = ban đầu + dịch chuyển (đổi sang không gian của cha) */
        Obj *o = &sc.o[PH.id[b]]; float d[3] = {PH.c[b][0] - PH.c0[b][0], PH.c[b][1] - PH.c0[b][1], PH.c[b][2] - PH.c0[b][2]}, ld[3];
        int ip = o->parent; if (ip >= 0 && ip < PH.id[b]) m3_inv_apply(&wm[ip], d, ld); else memcpy(ld, d, 12);
        for (int k = 0; k < 3; k++) o->p[k] = PH.p0[b][k] + ld[k];
    }
}
