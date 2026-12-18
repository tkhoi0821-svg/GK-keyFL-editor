/* GK KeyFL Editor - địa hình sinh theo thủ tục (Add > Terrain) và nước (Add > Water).
 * Địa hình là một Mesh lưới N x N (x, z trong [-0.5, 0.5], y trong [0, 1]; kích thước thật do Scale của vật), nhiễu fbm có bẻ miền + đỉnh núi dạng sống núi,
 * viền hạ về sát mặt đất để ghép với cảnh. Màu theo độ cao / độ dốc qua 16 khe vật liệu (cát, cỏ, rừng, đá, tuyết); không cần texture.
 * Nước là Plane có cờ water: sóng phân tích, Fresnel, phản chiếu trời + SSR ở chế độ GPU Realism. */
#define TERR_N 193
static float tn_hash(int x, int y, int s) { unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)s * 2147483647u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (h & 0xffffff) / 16777215.f; }
static float tn_val(float x, float y, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = tn_hash(xi, yi, s), b = tn_hash(xi + 1, yi, s), c = tn_hash(xi, yi + 1, s), d = tn_hash(xi + 1, yi + 1, s);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
static float tn_fbm(float x, float y, int s) { float a = .5f, f = 1, sum = 0, nr = 0; for (int o = 0; o < 6; o++) { sum += a * tn_val(x * f, y * f, s + o * 17); nr += a; a *= .5f; f *= 2.03f; } return sum / nr; }
static float tn_fbm_h(float x, float y, int s) { float a = .5f, f = 1, sum = 0, nr = 0; for (int o = 0; o < 5; o++) { sum += a * tn_val(x * f, y * f, s + o * 17); nr += a; a *= .42f; f *= 2.0f; } return sum / nr; }   /* địa hình: 5 tầng, tầng cao biên độ nhỏ để không gồ ghề quá mức khi lưới mịn */
static float tn_ss(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }

/* xói mòn thuỷ lực theo giọt nước (mỗi giọt lăn xuống dốc, nhặt đất khi nhanh và thả khi chậm) + trượt đất ở chỗ quá dốc: tạo thung lũng, sống núi và chân dốc tự nhiên */
static float tg_h(const float *H, int N, float x, float y, float *gx, float *gy) {
    int i = (int)x, j = (int)y; float fx = x - i, fy = y - j, h00 = H[j * N + i], h10 = H[j * N + i + 1], h01 = H[(j + 1) * N + i], h11 = H[(j + 1) * N + i + 1];
    *gx = (h10 - h00) * (1 - fy) + (h11 - h01) * fy; *gy = (h01 - h00) * (1 - fx) + (h11 - h10) * fx; return h00 * (1 - fx) * (1 - fy) + h10 * fx * (1 - fy) + h01 * (1 - fx) * fy + h11 * fx * fy;
}
static void terr_erode(float *H, int N, int seed, int drops) {
    unsigned rng = (unsigned)seed * 2654435761u + 12345u;
    for (int d = 0; d < drops; d++) {
        rng = rng * 1664525u + 1013904223u; float x = 1 + (rng >> 8) * (1.f / 16777216.f) * (N - 3); rng = rng * 1664525u + 1013904223u; float y = 1 + (rng >> 8) * (1.f / 16777216.f) * (N - 3);
        float dx = 0, dy = 0, vel = 1, wat = 1, sed = 0;
        for (int st = 0; st < 30; st++) {
            int i = (int)x, j = (int)y; float gx, gy, fx = x - i, fy = y - j, h = tg_h(H, N, x, y, &gx, &gy);
            dx = dx * .05f - gx * .95f; dy = dy * .05f - gy * .95f; float len = sqrtf(dx * dx + dy * dy);
            if (len < 1e-6f) { rng = rng * 1664525u + 1013904223u; float a = (rng >> 8) * (6.2831853f / 16777216.f); dx = cosf(a); dy = sinf(a); } else { dx /= len; dy /= len; }
            float nx = x + dx, ny = y + dy; if (nx < 1 || ny < 1 || nx >= N - 2 || ny >= N - 2) break;
            float g2x, g2y, dh = tg_h(H, N, nx, ny, &g2x, &g2y) - h, cap = fmaxf(-dh, .01f) * vel * wat * 4.f;
            if (sed > cap || dh > 0) { float dep = dh > 0 ? fminf(dh, sed) : (sed - cap) * .3f; sed -= dep; H[j * N + i] += dep * (1 - fx) * (1 - fy); H[j * N + i + 1] += dep * fx * (1 - fy); H[(j + 1) * N + i] += dep * (1 - fx) * fy; H[(j + 1) * N + i + 1] += dep * fx * fy; }
            else { float er = fminf((cap - sed) * .3f, -dh), ws = 0; for (int bj = -2; bj <= 2; bj++) for (int bi = -2; bi <= 2; bi++) { float dd = sqrtf((float)(bi * bi + bj * bj)); if (dd < 2.5f) ws += 2.5f - dd; }
                for (int bj = -2; bj <= 2; bj++) for (int bi = -2; bi <= 2; bi++) { int ci = i + bi, cj = j + bj; float dd = sqrtf((float)(bi * bi + bj * bj)); if (ci < 0 || cj < 0 || ci >= N || cj >= N || dd >= 2.5f) continue; float am = er * (2.5f - dd) / ws; if (am > H[cj * N + ci]) am = H[cj * N + ci]; H[cj * N + ci] -= am; }
                sed += er; }
            vel = sqrtf(fmaxf(vel * vel - dh * 4.f, 0)); wat *= .99f; x = nx; y = ny;
        }
    }
    for (int it = 0; it < 5; it++) for (int j = 1; j < N - 1; j++) for (int i = 1; i < N - 1; i++) {   /* trượt đất: chỗ dốc hơn góc nghỉ thì đẩy bớt xuống ô thấp nhất kề bên */
        float h = H[j * N + i], md = 0; int bi = 0, bj = 0; for (int dj = -1; dj <= 1; dj++) for (int di = -1; di <= 1; di++) { if (!di && !dj) continue; float d = (h - H[(j + dj) * N + i + di]) / (di && dj ? 1.414f : 1.f); if (d > md) { md = d; bi = di; bj = dj; } }
        if (md > .011f) { float am = .35f * (md - .011f); H[j * N + i] -= am; H[(j + bj) * N + i + bi] += am; } }
}
static const u32 TERR_COL[16] = {0xffd9c58f, 0xffbfa86f, 0xff7fa84a, 0xff6d9a3f, 0xff5f8c38, 0xff557f33, 0xff4a7430, 0xff3f6a2c, 0xff35582a, 0xff2e4d26, 0xff284421, 0xff8b867c, 0xff77736a, 0xff625f58, 0xffeef2f5, 0xffdce4ea};
static int terr_seed;
/* tạo mesh địa hình; trả về chỉ số mesh hoặc -1. ws, hs: kích thước dự kiến (để tính độ dốc khi tô màu) */
static int terrain_mesh(int seed, float ws, float hs) {
    const int N = TERR_N; if (nmesh >= MAXMESH) return -1;
    float *v = malloc((size_t)N * N * 12), *H = malloc((size_t)N * N * sizeof(float)); int *t = malloc((size_t)(N - 1) * (N - 1) * 2 * 12); u8 *ts = malloc((size_t)(N - 1) * (N - 1) * 2 + 1);
    if (!v || !H || !t || !ts) { free(v); free(H); free(t); free(ts); return -1; }
    float mn = 1e30f, mx = -1e30f;
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        float u = (float)i / (N - 1), w = (float)j / (N - 1);
        float wx = u * 3.2f + 1.3f * (tn_fbm(u * 2.1f + .3f, w * 2.1f + .7f, seed + 101) - .5f), wy = w * 3.2f + 1.3f * (tn_fbm(u * 2.1f + 5.1f, w * 2.1f + 2.9f, seed + 202) - .5f);
        float base = tn_fbm_h(wx * 1.1f, wy * 1.1f, seed), rid = 1.f - fabsf(2.f * tn_fbm_h(wx * 1.8f + 9, wy * 1.8f + 4, seed + 303) - 1.f);
        float h = base * .82f + rid * rid * .30f * tn_ss(.42f, .78f, base);
        float edge = fminf(fminf(u, 1 - u), fminf(w, 1 - w)); h *= tn_ss(0.f, .16f, edge);
        H[j * N + i] = h; if (h < mn) mn = h; if (h > mx) mx = h;
    }
    for (int k = 0; k < N * N; k++) { float h = (H[k] - mn) / (mx - mn + 1e-6f); H[k] = powf(h, 1.35f); }
    terr_erode(H, N, seed, 130000);
    mn = 1e30f; mx = -1e30f; for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) { float u = (float)i / (N - 1), w = (float)j / (N - 1), edge = fminf(fminf(u, 1 - u), fminf(w, 1 - w)); H[j * N + i] *= tn_ss(0.f, .035f, edge); if (H[j * N + i] < mn) mn = H[j * N + i]; if (H[j * N + i] > mx) mx = H[j * N + i]; }
    for (int k = 0; k < N * N; k++) H[k] = (H[k] - mn) / (mx - mn + 1e-6f);
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) { float *p = v + 3 * (j * N + i); p[0] = -.5f + (float)i / (N - 1); p[1] = H[j * N + i]; p[2] = -.5f + (float)j / (N - 1); }
    int w = 0; for (int j = 0; j < N - 1; j++) for (int i = 0; i < N - 1; i++) {
        int a = j * N + i, b = a + 1, c = a + N, d = c + 1; int q[2][3] = {{a, c, b}, {b, c, d}};   /* ngược chiều kim đồng hồ nhìn từ trên xuống: pháp tuyến hướng +y */
        for (int k = 0; k < 2; k++) {
            memcpy(t + 3 * w, q[k], 12);
            const float *p0 = v + 3 * q[k][0], *p1 = v + 3 * q[k][1], *p2 = v + 3 * q[k][2];
            float e1[3] = {(p1[0] - p0[0]) * ws, (p1[1] - p0[1]) * hs, (p1[2] - p0[2]) * ws}, e2[3] = {(p2[0] - p0[0]) * ws, (p2[1] - p0[1]) * hs, (p2[2] - p0[2]) * ws};
            float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0], nl = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-9f;
            if (ny < 0) { int sw = t[3 * w + 1]; t[3 * w + 1] = t[3 * w + 2]; t[3 * w + 2] = sw; ny = -ny; }
            float slope = 1.f - ny / nl, hh = (p0[1] + p1[1] + p2[1]) / 3.f, cx = (p0[0] + p1[0] + p2[0]) / 3 + .5f, cz = (p0[2] + p1[2] + p2[2]) / 3 + .5f, var = .72f * tn_fbm(cx * 9, cz * 9, seed + 505) + .28f * tn_val(cx * 61, cz * 61, seed + 606);
            float rock = tn_ss(.22f, .42f, slope + (var - .5f) * .08f), snow = tn_ss(.76f, .88f, hh + (var - .5f) * .06f) * (1.f - rock * .75f);
            int base, cnt; if (snow > .5f) { base = 14; cnt = 2; } else if (rock > .5f) { base = 11; cnt = 3; } else if (hh < .2f + (var - .5f) * .03f) { base = 0; cnt = 2; } else if (hh < .42f) { base = 2; cnt = 3; } else if (hh < .62f) { base = 5; cnt = 3; } else { base = 8; cnt = 3; }
            int k2 = (int)(tn_ss(.30f, .70f, var) * cnt); if (k2 >= cnt) k2 = cnt - 1; ts[w] = (u8)(base + k2); w++;
        }
    }
    if (getenv("GK_TERRSTAT")) { int c1 = 0, c2 = 0, c3 = 0; for (int k = 0; k < w; k++) { const float *p0 = v + 3 * t[3 * k], *p1 = v + 3 * t[3 * k + 1], *p2 = v + 3 * t[3 * k + 2]; float e1[3] = {(p1[0] - p0[0]) * ws, (p1[1] - p0[1]) * hs, (p1[2] - p0[2]) * ws}, e2[3] = {(p2[0] - p0[0]) * ws, (p2[1] - p0[1]) * hs, (p2[2] - p0[2]) * ws};
        float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0], sl = 1.f - fabsf(ny) / (sqrtf(nx * nx + ny * ny + nz * nz) + 1e-9f); if (sl > .3f) c1++; if (sl > .15f) c2++; if (sl > .05f) c3++; }
        fprintf(stderr, "TERR slope>0.3: %.1f%%  >0.15: %.1f%%  >0.05: %.1f%%\n", 100.f * c1 / w, 100.f * c2 / w, 100.f * c3 / w); }
    free(H); int idx = mesh_add("Terrain", v, N * N, t, w); if (idx < 0) { free(ts); return -1; }
    int m = MESH0 + idx; MTs[m] = ts; MNS[m] = 16; for (int s = 0; s < 16; s++) { MSL[m][s].col = TERR_COL[s]; MSL[m][s].tex = -1; MSL[m][s].nrm = 0; } mesh_gen++; return idx;
}
static int add_terrain_obj(void) {
    if (mode2d || sc.n >= MAXO || nmesh >= MAXMESH) return -1; if (!mesh_ready) mesh_init();
    sc_push(); const float ws = 30.f, hs = 4.6f; int idx = terrain_mesh(terr_seed++ * 7 + 3, ws, hs); if (idx < 0) return -1;
    int same = 0; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, "Terrain", 7)) same++;
    char nm[32]; if (same) snprintf(nm, sizeof nm, "Terrain %d", same + 1); else snprintf(nm, sizeof nm, "Terrain");
    obj_init(&sc.o[sc.n], nm, sc.n > 0 ? 0 : -1, SH_MESH, 0, .03f, 0, ws, hs, ws, 0xffffffff); sc.o[sc.n].mesh = idx; sc.o[sc.n].spec = .08f; sc.o[sc.n].water = 3; sc.sel = sc.n++; return sc.sel;
}
static int add_water_obj(void) {
    if (mode2d) return -1; int k = add_obj(SH_PLANE); if (k < 0) return -1; Obj *o = &sc.o[k]; snprintf(o->name, sizeof o->name, "Water"); o->water = 1; o->col = 0xff0c3a4a; o->spec = .95f;
    float y = .3f; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, "Terrain", 7) && sc.o[i].shape == SH_MESH) { y = sc.o[i].p[1] + .19f * sc.o[i].s[1]; o->s[0] = sc.o[i].s[0] * 1.02f; o->s[2] = sc.o[i].s[2] * 1.02f; break; }
    if (o->s[0] < 8) o->s[0] = o->s[2] = 14; o->p[1] = y; return k;
}

/* ---------------- rải cây và cỏ lên địa hình (Add > Trees / Add > Grass) ----------------
 * Mỗi lần là MỘT mesh gộp (hàng trăm cây / hàng nghìn bụi cỏ), toạ độ đỉnh nằm trong không gian thế giới nên đặt vật ở gốc (0,0,0).
 * uv.y của đỉnh là hệ số lay theo gió (0 ở gốc, lớn dần lên ngọn); vật mang cờ water = 2 (lá cây) để shader lay đỉnh theo giờ trên timeline. */
static float hf_height(const float *V, int N, const float *o, const float *s, float x, float z, float *gx, float *gz) {
    float u = ((x - o[0]) / s[0] + .5f) * (N - 1), v = ((z - o[2]) / s[2] + .5f) * (N - 1), lim = N - 1 - 1e-3f; u = u < 0 ? 0 : u > lim ? lim : u; v = v < 0 ? 0 : v > lim ? lim : v;
    int i = (int)u, j = (int)v; float fu = u - i, fv = v - j;
    float h00 = V[3 * (j * N + i) + 1], h10 = V[3 * (j * N + i + 1) + 1], h01 = V[3 * ((j + 1) * N + i) + 1], h11 = V[3 * ((j + 1) * N + i + 1) + 1], h, du, dv;
    if (fu + fv <= 1) { h = h00 + fu * (h10 - h00) + fv * (h01 - h00); du = h10 - h00; dv = h01 - h00; } else { h = h11 + (1 - fu) * (h01 - h11) + (1 - fv) * (h10 - h11); du = h11 - h01; dv = h11 - h10; }
    *gx = s[1] * du / (s[0] / (N - 1)); *gz = s[1] * dv / (s[2] / (N - 1)); return o[1] + s[1] * h;
}
static const u32 TREE_COL[16] = {0xff4a3322, 0xff1f3d24, 0xff27472a, 0xff2f5230, 0xff386036, 0xff3f6b2c, 0xff4a7a31, 0xff58873a, 0xff6a9640, 0xff7ba04a, 0xff9a6a28, 0xffb08030, 0xffc4942e, 0xff5b4733, 0xff6b5a47, 0xff3a2a1c};
static const u32 GRASS_COL[16] = {0xff4a7a2c, 0xff5a8a32, 0xff6b9a3a, 0xff7aa844, 0xff8cb450, 0xff9cbe5c, 0xffb4ab62, 0xffa39a55, 0xffc2b870, 0xfff2f0e4, 0xffe9cf4a, 0xffd88ab5, 0xff3d6b25, 0xff4a7a2c, 0xff557f33, 0xff6a9a3a};
typedef struct { float *v, *ws; int *t; u8 *ts; int nv, nt, cv, ct; } FoB;   /* ws: (shade, sway) mỗi đỉnh -> uv của mesh */
static int sb_vtx(FoB *b, float x, float y, float z, float shade, float sway) {
    if (b->nv >= b->cv) { int nc = b->cv ? b->cv * 2 : 8192; float *nv = realloc(b->v, (size_t)nc * 12), *nw = realloc(b->ws, (size_t)nc * 8); if (!nv || !nw) return -1; b->v = nv; b->ws = nw; b->cv = nc; }
    float *p = b->v + 3 * b->nv; p[0] = x; p[1] = y; p[2] = z; b->ws[2 * b->nv] = shade; b->ws[2 * b->nv + 1] = sway; return b->nv++;
}
static void sb_tri(FoB *b, int a, int c, int d, u8 slot, float rx, float ry, float rz) {   /* (rx, ry, rz) = điểm "bên trong": pháp tuyến luôn quay ra xa điểm đó */
    if (a < 0 || c < 0 || d < 0) return;
    if (b->nt >= b->ct) { int nc = b->ct ? b->ct * 2 : 8192; int *nt = realloc(b->t, (size_t)nc * 12); u8 *ns = realloc(b->ts, (size_t)nc); if (!nt || !ns) return; b->t = nt; b->ts = ns; b->ct = nc; }
    const float *A = b->v + 3 * a, *B = b->v + 3 * c, *C = b->v + 3 * d; float e1[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]}, e2[3] = {C[0] - A[0], C[1] - A[1], C[2] - A[2]};
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    float dd = n[0] * ((A[0] + B[0] + C[0]) / 3 - rx) + n[1] * ((A[1] + B[1] + C[1]) / 3 - ry) + n[2] * ((A[2] + B[2] + C[2]) / 3 - rz); if (dd < 0) { int sw = c; c = d; d = sw; }
    int *T = b->t + 3 * b->nt; T[0] = a; T[1] = c; T[2] = d; b->ts[b->nt++] = slot;
}
static float fo_r(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (*s >> 8) * (1.f / 16777216.f); }
/* thân cây thon dần, có thể nghiêng nhẹ */
static void sb_trunk(FoB *b, float cx, float cy, float cz, float r0, float r1, float h, float lx, float lz, int sides, u8 slot, float s0, float s1, float w0, float w1) {
    int lo[12], hi[12]; if (sides > 12) sides = 12; for (int i = 0; i < sides; i++) { float a = 6.2831853f * i / sides; lo[i] = sb_vtx(b, cx + r0 * cosf(a), cy, cz + r0 * sinf(a), s0, w0); hi[i] = sb_vtx(b, cx + lx + r1 * cosf(a), cy + h, cz + lz + r1 * sinf(a), s1, w1); }
    for (int i = 0; i < sides; i++) { int j = (i + 1) % sides; sb_tri(b, lo[i], lo[j], hi[i], slot, cx, cy + h * .5f, cz); sb_tri(b, lo[j], hi[j], hi[i], slot, cx, cy + h * .5f, cz); }
}
/* một lá (hình thoi) có mặt phẳng hướng theo n; tập hợp hàng trăm lá hướng ra ngoài cho tán cây sáng tối như một khối */
static void sb_leaf(FoB *b, float cx, float cy, float cz, float nx, float ny, float nz, float size, float ang, u8 slot, float shade, float sway) {
    float tx = ny * 0 - nz * 1, ty = nz * 0 - nx * 0, tz = nx * 1 - ny * 0;   /* cross(n, (0,1,0)) -> (-nz, 0, nx) */ float tl = sqrtf(tx * tx + tz * tz); if (tl < 1e-4f) { tx = 1; tz = 0; tl = 1; } tx /= tl; tz /= tl; (void)ty;
    float ux = ny * tz, uy = nz * tx - nx * tz, uz = -ny * tx;   /* cross(n, t) */
    float ca = cosf(ang), sa = sinf(ang), t1x = tx * ca + ux * sa, t1y = uy * sa, t1z = tz * ca + uz * sa, t2x = ux * ca - tx * sa, t2y = uy * ca, t2z = uz * ca - tz * sa, h = size * .5f;
    int a = sb_vtx(b, cx - t2x * h, cy - t2y * h, cz - t2z * h, shade * .8f, sway), c = sb_vtx(b, cx + t1x * h * .65f, cy + t1y * h * .65f, cz + t1z * h * .65f, shade, sway);
    int d = sb_vtx(b, cx + t2x * h, cy + t2y * h, cz + t2z * h, shade, sway), e = sb_vtx(b, cx - t1x * h * .65f, cy - t1y * h * .65f, cz - t1z * h * .65f, shade, sway);
    sb_tri(b, a, c, d, slot, cx - nx, cy - ny, cz - nz); sb_tri(b, a, d, e, slot, cx - nx, cy - ny, cz - nz);
}
/* tầng cành thông: vòng ngoài răng cưa (đỉnh xen kẽ bán kính) buông thấp, nối lên đỉnh trong; sáng ở đầu cành, tối sát thân */
static void sb_tier(FoB *b, float cx, float cy, float cz, float R, float h, int sides, u8 slot, float shadeOut, float sw0, float sw1, unsigned *rs) {
    int ring[16]; if (sides > 16) sides = 16; for (int i = 0; i < sides; i++) { float a = 6.2831853f * (i + .3f * fo_r(rs)) / sides, rr = R * (i & 1 ? .74f + .1f * fo_r(rs) : 1.f - .08f * fo_r(rs));
        ring[i] = sb_vtx(b, cx + rr * cosf(a), cy - h * .22f * (i & 1 ? 1.4f : 1.f), cz + rr * sinf(a), shadeOut * (.75f + .25f * fo_r(rs)), sw0 + (sw1 - sw0) * .5f); }
    int apex = sb_vtx(b, cx, cy + h, cz, .12f, sw1 * .5f); for (int i = 0; i < sides; i++) sb_tri(b, ring[i], ring[(i + 1) % sides], apex, slot, cx, cy + h * .3f, cz);
}
static int terr_find(float *org, float *scl, int *N, const float **V) {   /* địa hình đang chọn, không có thì địa hình đầu tiên; chỉ nhận địa hình không xoay */
    int cand[2] = {sc.sel, -1}; for (int i = 0; i < sc.n; i++) if (sc.o[i].shape == SH_MESH && !strncmp(MNAME[sc.o[i].mesh], "Terrain", 7)) { cand[1] = i; break; }
    for (int c = 0; c < 2; c++) { int i = cand[c]; if (i < 0 || i >= sc.n) continue; Obj *o = &sc.o[i]; if (o->shape != SH_MESH || o->mesh < 0 || o->mesh >= nmesh || strncmp(MNAME[o->mesh], "Terrain", 7)) continue;
        int m = MESH0 + o->mesh, n = (int)sqrtf((float)MNV[m] + .5f); if (n * n != MNV[m] || n < 3) continue; world_all(); const M4 *w = &wm[i];
        if (fabsf(w->m[1]) + fabsf(w->m[2]) + fabsf(w->m[4]) + fabsf(w->m[6]) + fabsf(w->m[8]) + fabsf(w->m[9]) > 1e-3f * (fabsf(w->m[0]) + fabsf(w->m[5]) + fabsf(w->m[10]))) continue;
        org[0] = w->m[3]; org[1] = w->m[7]; org[2] = w->m[11]; scl[0] = w->m[0]; scl[1] = w->m[5]; scl[2] = w->m[10]; *N = n; *V = MVp[m]; return i; }
    return -1;
}
/* kind: 0 cây, 1 cỏ */
static int add_scatter_obj(int kind) {
    float org[3], scl[3]; int N; const float *V; if (mode2d || sc.n >= MAXO || nmesh >= MAXMESH) return -1;
    int ti = terr_find(org, scl, &N, &V); if (ti < 0) return -2;
    float wl = org[1] + .19f * scl[1]; for (int i = 0; i < sc.n; i++) if (sc.o[i].water == 1 && sc.o[i].shape == SH_PLANE) { wl = sc.o[i].p[1]; break; }
    int seed = 911 + terr_seed * 13 + kind * 7 + sc.n; FoB b; memset(&b, 0, sizeof b);
    float sp = kind ? .36f : 1.15f; int cap = kind ? 5200 : 320, made = 0;
    for (float z = org[2] - scl[2] * .5f + sp; z < org[2] + scl[2] * .5f - sp && made < cap; z += sp) for (float x = org[0] - scl[0] * .5f + sp; x < org[0] + scl[0] * .5f - sp && made < cap; x += sp) {
        int ix = (int)floorf(x * 17.f), iz = (int)floorf(z * 17.f); unsigned rs = (unsigned)(ix * 73856093) ^ (unsigned)(iz * 19349663) ^ (unsigned)(seed * 83492791); fo_r(&rs); fo_r(&rs);
        float px = x + (fo_r(&rs) - .5f) * sp * .9f, pz = z + (fo_r(&rs) - .5f) * sp * .9f, gx, gz, H = hf_height(V, N, org, scl, px, pz, &gx, &gz), hn = (H - org[1]) / scl[1], slope = sqrtf(gx * gx + gz * gz);
        float dens = tn_fbm(px * (kind ? .22f : .16f) + 3.1f, pz * (kind ? .22f : .16f) + 7.7f, seed + 9), rr = fo_r(&rs);
        if (H < wl + (kind ? .20f : .32f) || hn > (kind ? .60f : .70f) || slope > (kind ? .85f : .62f) || hn < .21f) continue;
        if (kind == 0) {
            float pr = .06f + .9f * tn_ss(.44f, .60f, dens); if (rr > pr) continue; float sz = .6f + .8f * fo_r(&rs); int conifer = hn > .36f || fo_r(&rs) < .35f;
            if (conifer) {   /* thông: thân + 7 tầng cành răng cưa, nhỏ dần lên ngọn */
                float Ht = 3.6f * sz * (.85f + .35f * fo_r(&rs)); u8 g = (u8)(1 + (int)(fo_r(&rs) * 3.99f)); int T = 7;
                sb_trunk(&b, px, H - .12f, pz, .13f * sz, .05f * sz, Ht * .78f, 0, 0, 7, 0, .45f, .6f, 0, .12f);
                for (int k = 0; k < T; k++) { float t = (float)k / (T - 1), y = H + Ht * (.16f + .62f * t), R = Ht * .27f * (1.f - .8f * t), hh = Ht * .2f * (1.f - .3f * t); u8 gg = (u8)(g + (k > T / 2 && g < 4 ? 0 : 0));
                    sb_tier(&b, px, y, pz, R, hh, 14, gg, .6f + .4f * t, .12f + .3f * t, .2f + .45f * t, &rs); }
            } else {   /* cây lá rộng: thân nghiêng nhẹ + ba cụm tán gồm nhiều lá nhỏ hướng ra ngoài */
                float th = 1.55f * sz, lx = (fo_r(&rs) - .5f) * .35f * sz, lz = (fo_r(&rs) - .5f) * .35f * sz; int autumn = fo_r(&rs) < .06f; u8 g0 = autumn ? 10 : (u8)(5 + (int)(fo_r(&rs) * 4.99f));
                sb_trunk(&b, px, H - .12f, pz, .17f * sz, .09f * sz, th, lx, lz, 8, 0, .4f, .55f, 0, .1f);
                float cxs[3] = {px + lx, px + lx + .8f * sz, px + lx - .6f * sz}, cys[3] = {H + th + .85f * sz, H + th + .35f * sz, H + th + .5f * sz}, czs[3] = {pz + lz, pz + lz + .3f * sz, pz + lz - .55f * sz}, rad[3] = {1.15f * sz, .8f * sz, .75f * sz}; int cnt[3] = {120, 64, 64};
                sb_trunk(&b, px + lx * .7f, H + th * .75f, pz + lz * .7f, .05f * sz, .03f * sz, .75f * sz, .55f * sz, .2f * sz, 5, 0, .5f, .6f, .05f, .12f);
                sb_trunk(&b, px + lx * .7f, H + th * .7f, pz + lz * .7f, .05f * sz, .03f * sz, .7f * sz, -.45f * sz, -.4f * sz, 5, 0, .5f, .6f, .05f, .12f);
                for (int cr = 0; cr < 3; cr++) for (int i = 0; i < cnt[cr]; i++) {
                    float vx = fo_r(&rs) * 2 - 1, vy = fo_r(&rs) * 2 - 1, vz = fo_r(&rs) * 2 - 1, vl = sqrtf(vx * vx + vy * vy + vz * vz); if (vl < .05f) continue; vx /= vl; vy /= vl; vz /= vl; float rd = powf(fo_r(&rs), .45f);
                    float lxp = cxs[cr] + vx * rd * rad[cr], lyp = cys[cr] + vy * rd * rad[cr] * .85f, lzp = czs[cr] + vz * rd * rad[cr];
                    float nx = vx * .85f + (fo_r(&rs) - .5f) * .5f, ny = vy * .85f + .45f + (fo_r(&rs) - .5f) * .4f, nz = vz * .85f + (fo_r(&rs) - .5f) * .5f, nl = sqrtf(nx * nx + ny * ny + nz * nz); nx /= nl; ny /= nl; nz /= nl;
                    float shade = .2f + .55f * rd + .22f * vy + .15f * fo_r(&rs); if (shade > 1) shade = 1; if (shade < .08f) shade = .08f; u8 g = (u8)(autumn ? g0 + (int)(fo_r(&rs) * 2.99f) : (g0 + (fo_r(&rs) < .3f ? 1 : 0)));
                    sb_leaf(&b, lxp, lyp, lzp, nx, ny, nz, (.2f + .16f * fo_r(&rs)) * sz, 6.2831853f * fo_r(&rs), g > 9 && !autumn ? 9 : g, shade, .3f + .3f * (lyp - H) / (th + 2.f * sz));
                }
            }
        } else {
            float pr = .1f + .75f * tn_ss(.34f, .6f, dens); if (rr > pr) continue; int nb = 5 + (int)(fo_r(&rs) * 3.99f); float hb = .32f + .36f * fo_r(&rs); u8 g = (u8)(fo_r(&rs) * 5.99f); if (hn > .5f) g = (u8)(6 + (int)(fo_r(&rs) * 2.99f));
            for (int k = 0; k < nb; k++) {
                float a = 6.2831853f * (k + fo_r(&rs)) / nb, lean = .1f + .18f * fo_r(&rs), hh = hb * (.65f + .6f * fo_r(&rs)), bw = .05f + .02f * fo_r(&rs), ca = cosf(a), sa = sinf(a);
                float cx = px + .06f * ca, cz = pz + .06f * sa, mx = cx + lean * .3f * ca, mz = cz + lean * .3f * sa, tx = cx + lean * ca, tz = cz + lean * sa, sx = -sa, sz2 = ca; u8 gk = (u8)(hn > .5f ? g : (g + (k & 1)) % 6);
                int b0 = sb_vtx(&b, cx - sx * bw * .5f, H - .03f, cz - sz2 * bw * .5f, .18f, 0), b1 = sb_vtx(&b, cx + sx * bw * .5f, H - .03f, cz + sz2 * bw * .5f, .18f, 0);
                int m0 = sb_vtx(&b, mx - sx * bw * .32f, H + hh * .5f, mz - sz2 * bw * .32f, .6f, .3f), m1 = sb_vtx(&b, mx + sx * bw * .32f, H + hh * .5f, mz + sz2 * bw * .32f, .6f, .3f), tp = sb_vtx(&b, tx, H + hh * .93f, tz, 1.f, 1.f);
                sb_tri(&b, b0, b1, m0, gk, cx, H - 1.f, cz); sb_tri(&b, b1, m1, m0, gk, cx, H - 1.f, cz); sb_tri(&b, m0, m1, tp, gk, cx, H - 1.f, cz);
            }
            if (fo_r(&rs) > .968f) { u8 fl = 9 + (u8)(fo_r(&rs) * 2.99f); float fy = H + hb * .85f; int f0 = sb_vtx(&b, px - .05f, fy, pz, 1.f, 1.f), f1 = sb_vtx(&b, px + .05f, fy, pz, 1.f, 1.f), f2 = sb_vtx(&b, px, fy + .09f, pz + .02f, 1.f, 1.f); sb_tri(&b, f0, f1, f2, fl, px, fy - 1.f, pz); }
        }
        made++;
    }
    if (b.nt < 1) { free(b.v); free(b.ws); free(b.t); free(b.ts); return -3; }
    float *uv = malloc((size_t)b.nt * 24 + 1); if (!uv) { free(b.v); free(b.ws); free(b.t); free(b.ts); return -1; }
    for (int k = 0; k < b.nt; k++) for (int c = 0; c < 3; c++) { int vi = b.t[k * 3 + c]; uv[k * 6 + c * 2] = b.ws[2 * vi]; uv[k * 6 + c * 2 + 1] = b.ws[2 * vi + 1]; }
    free(b.ws); sc_push(); u8 *ts = b.ts; int idx = mesh_add(kind ? "Grass" : "Trees", b.v, b.nv, b.t, b.nt); if (idx < 0) { free(ts); free(uv); return -1; }
    const u32 *pal = kind ? GRASS_COL : TREE_COL; int m = MESH0 + idx; MUV[m] = uv; MTs[m] = ts; MNS[m] = 16; for (int s2 = 0; s2 < 16; s2++) { MSL[m][s2].col = pal[s2]; MSL[m][s2].tex = -1; MSL[m][s2].nrm = 0; } mesh_gen++;
    int same = 0; const char *base = kind ? "Grass" : "Trees"; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, base, strlen(base))) same++;
    char nm[32]; if (same) snprintf(nm, sizeof nm, "%s %d", base, same + 1); else snprintf(nm, sizeof nm, "%s", base);
    obj_init(&sc.o[sc.n], nm, 0, SH_MESH, 0, 0, 0, 1, 1, 1, 0xffffffff); sc.o[sc.n].mesh = idx; sc.o[sc.n].spec = .1f; sc.o[sc.n].water = 2; sc.sel = sc.n++; return sc.sel;
}

/* Add > Rocks: đá tảng méo (cầu bị nhiễu, đáy dẹt, chôn một phần xuống đất) rải trên sườn dốc và ven nước; một mesh gộp, vật liệu đá + rêu tính theo điểm ảnh (water = 5) */
static int add_rocks_obj(void) {
    float org[3], scl[3]; int N; const float *V; if (mode2d || sc.n >= MAXO || nmesh >= MAXMESH) return -1;
    int ti = terr_find(org, scl, &N, &V); if (ti < 0) return -2;
    float wl = org[1] + .19f * scl[1]; for (int i = 0; i < sc.n; i++) if (sc.o[i].water == 1 && sc.o[i].shape == SH_PLANE) { wl = sc.o[i].p[1]; break; }
    int seed = 4242 + terr_seed * 11 + sc.n; FoB b; memset(&b, 0, sizeof b); const int R = 9, S = 12; float sp = 1.9f; int made = 0, cap = 150;
    for (float z = org[2] - scl[2] * .5f + sp; z < org[2] + scl[2] * .5f - sp && made < cap; z += sp) for (float x = org[0] - scl[0] * .5f + sp; x < org[0] + scl[0] * .5f - sp && made < cap; x += sp) {
        int ix = (int)floorf(x * 13.f), iz = (int)floorf(z * 13.f); unsigned rs = (unsigned)(ix * 73856093) ^ (unsigned)(iz * 19349663) ^ (unsigned)(seed * 83492791); fo_r(&rs); fo_r(&rs);
        float px = x + (fo_r(&rs) - .5f) * sp * .9f, pz = z + (fo_r(&rs) - .5f) * sp * .9f, gx, gz, H = hf_height(V, N, org, scl, px, pz, &gx, &gz), hn = (H - org[1]) / scl[1], slope = sqrtf(gx * gx + gz * gz);
        float dens = tn_fbm(px * .2f + 5.f, pz * .2f + 1.f, seed + 3), rr = fo_r(&rs); int shore = fabsf(H - wl) < .8f && H > wl - .35f;
        float pr = (shore ? .30f : 0.f) + (slope > .3f ? .22f : .035f) * (.4f + tn_ss(.3f, .7f, dens)); if (hn > .85f || rr > pr) continue;
        float sz = .22f + 1.0f * powf(fo_r(&rs), 2.3f), sx = sz * (.8f + .5f * fo_r(&rs)), sy = sz * (.5f + .4f * fo_r(&rs)), sz2 = sz * (.8f + .5f * fo_r(&rs)), yaw = 6.2831853f * fo_r(&rs); int rseed = (int)(rs & 0xffff);
        int pole0 = -1, pole1 = -1, ring[9][12]; float cy = H + .12f * sy, ca = cosf(yaw), sa = sinf(yaw);
        for (int i = 0; i <= R; i++) {
            float th = 3.14159265f * i / R, ct = cosf(th), st = sinf(th);
            for (int j = 0; j < (i == 0 || i == R ? 1 : S); j++) {
                float ph = 6.2831853f * j / S, dx = st * cosf(ph), dy = ct, dz = st * sinf(ph); if (i == 0) { dx = 0; dy = 1; dz = 0; } if (i == R) { dx = 0; dy = -1; dz = 0; }
                float nz = tn_val(dx * 2.7f + dy * 1.9f + 11, dz * 2.7f + dy * 1.4f + 3, rseed) * .30f + tn_val(dx * 6.3f + 5, dz * 6.3f + dy * 5.1f + 9, rseed + 7) * .10f, rad = .78f + nz;
                if (dy < -.3f) dy = -.3f + (dy + .3f) * .25f;   /* đáy dẹt, ngồi vào đất */
                float lx = dx * rad * sx, ly = dy * rad * sy, lz = dz * rad * sz2, wx = px + lx * ca - lz * sa, wz = pz + lx * sa + lz * ca;
                int vi = sb_vtx(&b, wx, cy + ly, wz, .5f, 0); if (i == 0) pole0 = vi; else if (i == R) pole1 = vi; else ring[i][j] = vi;
            }
        }
        for (int j = 0; j < S; j++) { int k = (j + 1) % S; sb_tri(&b, pole0, ring[1][j], ring[1][k], 0, px, cy, pz); sb_tri(&b, pole1, ring[R - 1][j], ring[R - 1][k], 0, px, cy, pz);
            for (int i = 1; i < R - 1; i++) { sb_tri(&b, ring[i][j], ring[i + 1][j], ring[i][k], 0, px, cy, pz); sb_tri(&b, ring[i][k], ring[i + 1][j], ring[i + 1][k], 0, px, cy, pz); } }
        made++;
    }
    if (b.nt < 1) { free(b.v); free(b.ws); free(b.t); free(b.ts); return -3; }
    float *uv = calloc((size_t)b.nt * 6 + 1, 4); if (!uv) { free(b.v); free(b.ws); free(b.t); free(b.ts); return -1; }
    free(b.ws); sc_push(); u8 *ts = b.ts; int idx = mesh_add("Rocks", b.v, b.nv, b.t, b.nt); if (idx < 0) { free(ts); free(uv); return -1; }
    int m = MESH0 + idx; MUV[m] = uv; MTs[m] = ts; MNS[m] = 1; MSL[m][0].col = 0xff7a756c; MSL[m][0].tex = -1; MSL[m][0].nrm = 0; mesh_gen++;
    int same = 0; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, "Rocks", 5)) same++;
    char nm[32]; if (same) snprintf(nm, sizeof nm, "Rocks %d", same + 1); else snprintf(nm, sizeof nm, "Rocks");
    obj_init(&sc.o[sc.n], nm, 0, SH_MESH, 0, 0, 0, 1, 1, 1, 0xffffffff); sc.o[sc.n].mesh = idx; sc.o[sc.n].spec = .1f; sc.o[sc.n].water = 5; sc.sel = sc.n++; return sc.sel;
}
