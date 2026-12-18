/* gk_sky.h - bầu trời + mây siêu thực cho GK KeyFL Editor (0.18.0). Được #include trong gk_editor.c.
   - Khí quyển: tán xạ Rayleigh + Mie + ozone (kiểu Nishita), bảng LUT 2 chiều (độ cao nhìn x góc tới mặt trời),
     dựng lại khi đổi độ cao mặt trời / preset. Hoàng hôn, chạng vạng, quầng mặt trời đều ra từ vật lý.
   - Mây tích: ray-march thể tích 3D (fBm + hình dạng theo độ cao, đáy phẳng, đỉnh bồng), ánh sáng tán xạ nhiều lần
     (kiểu Wrenninge), pha HG hai thùy (viền bạc), màu ánh sáng mặt trời bị khí quyển nhuộm đỏ lúc hoàng hôn.
   - Mây ti (cirrus) kéo sợi, mây phủ (Overcast), sao + Ngân Hà + Mặt Trăng (Night), tone map ACES + dither.
   - Mây dựng ở độ phân giải thấp, có bộ nhớ đệm (camera đứng yên thì không dựng lại), chạy đa luồng. */
#define SK_E 72
#define SK_G 112
#define S_RE 6360.f
#define S_RA 6420.f
#define S_BM 21e-3f
#define SK_ISUN 20.f
static const float S_BR[3] = {5.8e-3f, 13.5e-3f, 33.1e-3f}, S_BO[3] = {.65e-3f, 1.881e-3f, .085e-3f};
static struct { float t[SK_E * SK_G * 3]; float sunT[3], clT[3], amb[3], expo, se; int sky; float mie; int valid; } SKL;

static inline float sk_sm(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
static inline float sk_cl(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float sk_h3(int x, int y, int z) { unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 1274126177u; h = (h ^ (h >> 13)) * 1103515245u; h ^= h >> 16; return (h & 0xffffff) * (1.f / 16777216.f); }
static float sk_n3(float x, float y, float z) {
    int xi = (int)floorf(x), yi = (int)floorf(y), zi = (int)floorf(z); float fx = x - xi, fy = y - yi, fz = z - zi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    float a = sk_h3(xi, yi, zi), b = sk_h3(xi + 1, yi, zi), c = sk_h3(xi, yi + 1, zi), d = sk_h3(xi + 1, yi + 1, zi), e = sk_h3(xi, yi, zi + 1), f = sk_h3(xi + 1, yi, zi + 1), g = sk_h3(xi, yi + 1, zi + 1), h = sk_h3(xi + 1, yi + 1, zi + 1);
    float x0 = a + (b - a) * fx, x1 = c + (d - c) * fx, x2 = e + (f - e) * fx, x3 = g + (h - g) * fx, y0 = x0 + (x1 - x0) * fy, y1 = x2 + (x3 - x2) * fy; return y0 + (y1 - y0) * fz;
}
static float sk_n2(float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = sk_h3(xi, yi, 7), b = sk_h3(xi + 1, yi, 7), c = sk_h3(xi, yi + 1, 7), d = sk_h3(xi + 1, yi + 1, 7); float x0 = a + (b - a) * fx, x1 = c + (d - c) * fx; return x0 + (x1 - x0) * fy;
}
static float sk_f2(float x, float y, int o) { float s = 0, a = .5f, n = 0; for (int i = 0; i < o; i++) { s += a * sk_n2(x, y); n += a; x = x * 2.03f + 17.1f; y = y * 2.03f + 5.3f; a *= .5f; } return s / n; }

/* ---------- khí quyển ---------- */
static int sk_sph(const float *o, const float *d, float R, float *t0, float *t1) {
    float b = o[0] * d[0] + o[1] * d[1] + o[2] * d[2], c = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - R * R, h = b * b - c; if (h < 0) return 0; h = sqrtf(h); *t0 = -b - h; *t1 = -b + h; return 1;
}
static int sk_light_od(const float *p, const float *l, int n, float *od) {   /* độ dày quang học R/M/O từ p theo l tới đỉnh khí quyển; 0 nếu hành tinh che */
    float t0, t1; if (sk_sph(p, l, S_RE, &t0, &t1) && t0 > 0) return 0;
    sk_sph(p, l, S_RA, &t0, &t1); float ds = t1 / n; od[0] = od[1] = od[2] = 0;
    for (int i = 0; i < n; i++) { float t = ds * (i + .5f), q[3] = {p[0] + l[0] * t, p[1] + l[1] * t, p[2] + l[2] * t}, h = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]) - S_RE, z = 1 - fabsf(h - 25) / 15;
        od[0] += expf(-h * .125f) * ds; od[1] += expf(-h * (1 / 1.2f)) * ds; od[2] += (z > 0 ? z : 0) * ds; }
    return 1;
}
static void sk_trans(float alt, float se, float mie, float *T) {   /* ánh sáng mặt trời còn lại (RGB 0..1) ở độ cao alt km */
    float o[3] = {0, S_RE + alt, 0}, l[3] = {cosf(se), sinf(se), 0}, od[3]; T[0] = T[1] = T[2] = 0; if (!sk_light_od(o, l, 24, od)) return;
    for (int c = 0; c < 3; c++) T[c] = expf(-(S_BR[c] * od[0] + 1.11f * S_BM * mie * od[1] + S_BO[c] * od[2]));
}
static struct { float s, mie, cs_, sn_, o[3]; } SB; static int sb_next;
static void *sk_build_worker(void *arg) {   /* mỗi luồng tính trọn một hàng độ cao ie của LUT khí quyển */
    (void)arg; const float s = SB.s, mie = SB.mie, cs_ = SB.cs_, sn_ = SB.sn_; float o[3] = {SB.o[0], SB.o[1], SB.o[2]}; (void)s;
    for (;;) { int ie = __atomic_fetch_add(&sb_next, 1, __ATOMIC_RELAXED); if (ie >= SK_E) break;
    for (int ig = 0; ig < SK_G; ig++) {
        float ue = ie / (float)(SK_E - 1), rho = ue * ue, ce = sqrtf(1 - rho * rho), ug = ig / (float)(SK_G - 1), s2 = ug * ug * ug * ug, cg = 1 - 2 * s2;
        float cp = ce * cs_ > 1e-4f ? (cg - rho * sn_) / (ce * cs_) : 1; cp = cp < -1 ? -1 : cp > 1 ? 1 : cp; float sp = sqrtf(1 - cp * cp);
        float v[3] = {ce, rho, 0}, l[3] = {cs_ * cp, sn_, cs_ * sp}, t0, t1; sk_sph(o, v, S_RA, &t0, &t1);
        float sumR[3] = {0}, sumM[3] = {0}, ms[3] = {0}, odv[3] = {0}; const int NV = 14;
        for (int i = 0; i < NV; i++) {
            float f0 = i / (float)NV, f1 = (i + 1) / (float)NV, e0 = t1 * f0 * f0, e1 = t1 * f1 * f1, tm = .5f * (e0 + e1), ds = e1 - e0;
            float q[3] = {o[0] + v[0] * tm, o[1] + v[1] * tm, o[2] + v[2] * tm}, h = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]) - S_RE, z = 1 - fabsf(h - 25) / 15;
            float dR = expf(-h * .125f) * ds, dM = expf(-h * (1 / 1.2f)) * ds, dO = (z > 0 ? z : 0) * ds, lo[3];
            odv[0] += .5f * dR; odv[1] += .5f * dM; odv[2] += .5f * dO;
            if (sk_light_od(q, l, 6, lo)) for (int c = 0; c < 3; c++) { float tau = S_BR[c] * (odv[0] + lo[0]) + 1.11f * S_BM * mie * (odv[1] + lo[1]) + S_BO[c] * (odv[2] + lo[2]), at = expf(-tau);
                sumR[c] += at * dR; sumM[c] += at * dM; ms[c] += at * (dR * S_BR[c] + dM * S_BM * mie); }
            odv[0] += .5f * dR; odv[1] += .5f * dM; odv[2] += .5f * dO;
        }
        const float g = .76f, pR = 3.f / (16 * 3.14159265f) * (1 + cg * cg), pM = 3.f / (8 * 3.14159265f) * ((1 - g * g) * (1 + cg * cg)) / ((2 + g * g) * powf(1 + g * g - 2 * g * cg, 1.5f));
        for (int c = 0; c < 3; c++) SKL.t[(ie * SK_G + ig) * 3 + c] = SK_ISUN * (sumR[c] * S_BR[c] * pR + sumM[c] * S_BM * mie * pM + ms[c] * .22f / (4 * 3.14159265f));
        } }
    return NULL;
}
static void sk_build(int k) {
    float s = lt.pit; if (s < -1.5f) s = -1.5f; if (s > 1.5f) s = 1.5f; float mie = k == 1 ? 2.6f : 1.2f, cs_ = cosf(s), sn_ = sinf(s), o[3] = {0, S_RE + .2f, 0};
    SKL.se = s; SKL.sky = k; SKL.mie = mie; SKL.valid = 1;
    SB.s = s; SB.mie = mie; SB.cs_ = cs_; SB.sn_ = sn_; SB.o[0] = o[0]; SB.o[1] = o[1]; SB.o[2] = o[2]; sb_next = 0;
    { int nt = gk_nthreads(); if (nt > SK_E) nt = SK_E; if (nt > 32) nt = 32; pthread_t th[32]; int made = 0; for (int i = 1; i < nt; i++) if (pthread_create(&th[made], NULL, sk_build_worker, NULL) == 0) made++;
      sk_build_worker(NULL); for (int i = 0; i < made; i++) pthread_join(th[i], NULL); }
    sk_trans(.2f, s, mie, SKL.sunT); sk_trans(2.5f, s, mie, SKL.clT);
    { int ie = (int)(sqrtf(.766f) * (SK_E - 1) + .5f), ig = (int)(sqrtf(sqrtf(.5f)) * (SK_G - 1) + .5f); for (int c = 0; c < 3; c++) SKL.amb[c] = SKL.t[(ie * SK_G + ig) * 3 + c] * 1.25f; }
    float lum = .2126f * SKL.amb[0] + .7152f * SKL.amb[1] + .0722f * SKL.amb[2] + 1e-9f; lum /= 1.25f;
    if (getenv("GK_SKYDBG")) { int e1=(int)(sqrtf(.766f)*(SK_E-1)),g1=(int)(sqrtf(sqrtf(.5f))*(SK_G-1)),e2=SK_E-1,g2=SK_G-1; fprintf(stderr,"se=%.1f amb=%g %g %g zenith=%g %g %g  sunT=%g %g %g clT=%g %g %g\n",s*57.3f,SKL.amb[0],SKL.amb[1],SKL.amb[2],SKL.t[(e2*SK_G+g2)*3],SKL.t[(e2*SK_G+g2)*3+1],SKL.t[(e2*SK_G+g2)*3+2],SKL.sunT[0],SKL.sunT[1],SKL.sunT[2],SKL.clT[0],SKL.clT[1],SKL.clT[2]); (void)e1;(void)g1; }
    float ex = .36f * powf(lum / .20f, -.90f); SKL.expo = ex < .55f ? .55f : ex > 450.f ? 450.f : ex;   /* tự chỉnh phơi sáng theo độ cao mặt trời */
}
static inline void sk_lut(float rho, float cs, float *o) {
    float ue = sqrtf(rho < 0 ? 0 : rho) * (SK_E - 1), ug = sqrtf(sqrtf((1 - cs) * .5f > 0 ? (1 - cs) * .5f : 0)) * (SK_G - 1); if (ue > SK_E - 1.001f) ue = SK_E - 1.001f; if (ug > SK_G - 1.001f) ug = SK_G - 1.001f;
    int i = (int)ue, j = (int)ug; float fi = ue - i, fj = ug - j; const float *a = &SKL.t[(i * SK_G + j) * 3], *b = a + 3, *c = a + SK_G * 3, *d = c + 3;
    for (int k = 0; k < 3; k++) { float x0 = a[k] + (b[k] - a[k]) * fj, x1 = c[k] + (d[k] - c[k]) * fj; o[k] = x0 + (x1 - x0) * fi; }
}

/* ---------- tone map ---------- */
static float SK_GAM[4097]; static int sk_gam_ok;
static inline float sk_aces(float x) { x = x < 0 ? 0 : x; float r = (x * (2.51f * x + .03f)) / (x * (2.43f * x + .59f) + .14f); return r > 1 ? 1 : r; }
static inline float sk_gamma(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; float f = x * 4096, k = floorf(f); int i = (int)k; if (i >= 4096) return SK_GAM[4096]; return SK_GAM[i] + (SK_GAM[i + 1] - SK_GAM[i]) * (f - k); }

/* ---------- mây ---------- */
typedef struct { float *c; int w, h; unsigned long long sig; int valid; } SkyCB;
static SkyCB SKC[2]; static int skc_next;
static struct { int x0, y0, x1, y1, dv, ns, nl, next, k, cw, ch; float ox, oz, cover, cir, sunI[3], amb[3], Lc[3], expo; SkyCB *cb;
    float sunc[3], fog_hz; int st, nr, nc, rp, cm; } SKJ;
static double sk_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
/* ---- noise 3D tính sẵn, tile được (giống Unity HDRP / Horizon Zero Dawn): base = Perlin-Worley + 3 tầng Worley, detail = Worley mịn ---- */
#define SK_BN 64
#define SK_DN 32
#define SKC_HB 1.3f
#define SKC_HT 5.0f
static unsigned char *SKN_B, *SKN_D; static int skn_ok;
static void sk_noise_init(void);
static inline void sk_tex3(const unsigned char *t, int n, int ch, float x, float y, float z, float *o) {   /* nội suy 3 tuyến tính, lặp (wrap) */
    x = x * n - .5f; y = y * n - .5f; z = z * n - .5f; float fx0 = floorf(x), fy0 = floorf(y), fz0 = floorf(z), fx = x - fx0, fy = y - fy0, fz = z - fz0; int m = n - 1, xi = (int)fx0, yi = (int)fy0, zi = (int)fz0;
    for (int c = 0; c < ch; c++) o[c] = 0;
    for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
        float w = (i ? fx : 1 - fx) * (j ? fy : 1 - fy) * (k ? fz : 1 - fz); const unsigned char *p = t + ((size_t)(((zi + k) & m) * n + ((yi + j) & m)) * n + ((xi + i) & m)) * ch;
        for (int c = 0; c < ch; c++) o[c] += w * p[c]; }
    for (int c = 0; c < ch; c++) o[c] *= 1.f / 255.f;
}
static float sk_cd(const float *p, int hi, float *hh) {   /* mật độ mây tại p (km), 0..1 - quy trình kiểu HZD/Unity: cloud map + profile loại mây + base Perlin-Worley + erosion Worley */
    float hf = (p[1] - SKC_HB) / (SKC_HT - SKC_HB); if (hf <= 0 || hf >= 1) return 0;
    float cv = .6f * sk_n2(p[0] * .16f + 7.3f, p[2] * .16f) + .4f * sk_n2(p[0] * .4f, p[2] * .4f + 3.1f);
    float wc = sk_sm(.34f, .78f, cv + (SKJ.cover - .5f) * 1.1f); if (wc <= .01f) return 0;
    float ty = sk_cl(.22f + sk_n2(p[0] * .07f + 2.f, p[2] * .07f + 9.f) * (.4f + .25f * SKJ.cover));   /* 0 = stratocumulus, .5 = cumulus, 1 = cumulonimbus */
    float st = sk_sm(0, .08f, hf) * (1 - sk_sm(.18f, .3f, hf)), cu = sk_sm(0, .1f, hf) * (1 - sk_sm(.5f, .8f, hf)), cb = sk_sm(0, .08f, hf) * (1 - sk_sm(.65f, 1.f, hf));
    float g = ty < .5f ? st + (cu - st) * (ty * 2) : cu + (cb - cu) * (ty * 2 - 1); if (g <= .001f) return 0; *hh = hf;
    float b[4]; sk_tex3(SKN_B, SK_BN, 4, p[0] * (1 / 4.4f), p[1] * (1 / 4.4f), p[2] * (1 / 4.4f), b);
    float wf = hi ? b[1] * .625f + b[2] * .25f + b[3] * .125f : b[1] * .7f + b[2] * .3f + .05f;
    float base = (b[0] + 1 - wf) / (2 - wf) * g, cl = sk_cl((base - (1 - wc)) / wc) * wc; if (cl <= 0) return 0;
    if (hi) { float dn[1]; sk_tex3(SKN_D, SK_DN, 1, p[0] * (1 / .85f), p[1] * (1 / .85f), p[2] * (1 / .85f), dn); float dm = (dn[0] + (1 - 2 * dn[0]) * sk_cl(hf * 8.f)) * .55f; cl = sk_cl((cl - dm) / (1 - dm)); }
    cl = (cl - .05f) * 3.4f; return cl < 0 ? 0 : cl > 1 ? 1 : cl;   /* mép dốc -> mây nét, không như khói */
}
static inline float sk_hg(float c, float g) { float k = 1 + g * g - 2 * g * c; return (1 - g * g) / (12.566371f * k * sqrtf(k)); }
static void sk_cloud_px(const float *d, float jit, float *C, float *Tout) {
    const float SIG = 2.8f, y0 = .2f; float rho = d[1], T = 1; C[0] = C[1] = C[2] = 0; *Tout = 1; if (rho < .012f || SKJ.cover < .01f) return;
    float cosL = d[0] * SKJ.Lc[0] + d[1] * SKJ.Lc[1] + d[2] * SKJ.Lc[2];
    float tin = (SKC_HB - y0) / rho, tout = (SKC_HT - y0) / rho, span = tout - tin; if (span > 42) span = 42; int ns = SKJ.ns, nneed = (int)(span * (1.f / .11f)) + 8; if (nneed < ns) ns = nneed; float dt = span / ns, t = tin + dt * jit, aw = 0, at = 0;
    static const float LS5[6] = {.05f, .11f, .24f, .5f, .95f, 1.6f}, LS3[3] = {.2f, .6f, 1.4f};
    for (int i = 0; i < ns && T > .015f; i++, t += dt) {
        float p[3] = {d[0] * t + SKJ.ox, y0 + d[1] * t, d[2] * t + SKJ.oz}, hh = 0, dn = sk_cd(p, t < 28.f, &hh); if (dn <= .004f) continue;
        float od = 0, lp[3] = {p[0], p[1], p[2]}; for (int q = 0; q < SKJ.nl; q++) { float st = SKJ.nl >= 5 ? LS5[q] : LS3[q], h2 = 0; lp[0] += SKJ.Lc[0] * st; lp[1] += SKJ.Lc[1] * st; lp[2] += SKJ.Lc[2] * st; od += sk_cd(lp, q < 3, &h2) * st * SIG; }
        float L = 0, a = 1, b = 1, c = 1; for (int o = 0; o < 3; o++) { L += a * expf(-od * b) * (.7f * sk_hg(cosL, .7f * c) + .3f * sk_hg(cosL, -.28f * c)); a *= .5f; b *= .5f; c *= .5f; }
        float ak = (.4f + .6f * powf(hh, .8f)) * (1 - .35f * dn), dT = expf(-SIG * dn * dt), w = T * (1 - dT);
        for (int ch = 0; ch < 3; ch++) C[ch] += w * (SKJ.sunI[ch] * L + SKJ.amb[ch] * ak);
        aw += w; at += w * t; T *= dT;
    }
    if (aw > 0) { float hz = 1 - expf(-(at / aw) * (1 / 150.f)); for (int ch = 0; ch < 3; ch++) C[ch] *= 1 - hz; T = 1 - (1 - T) * (1 - hz); }
    *Tout = T;
}
static void sk_cirrus_px(const float *d, float *C, float *T) {
    C[0] = C[1] = C[2] = 0; *T = 1; float rho = d[1]; if (rho < .02f || SKJ.cir < .01f) return;
    float tc = (9.f - .2f) / rho, cx = d[0] * tc + SKJ.ox * 1.7f + 40, cz = d[2] * tc + SKJ.oz * 1.7f, u = cx * .82f + cz * .57f, v = -cx * .57f + cz * .82f;
    float w1 = sk_n2(u * .1f, v * .5f), n = .5f * sk_n2(u * .07f + w1 * 1.2f, v * .45f + w1 * .8f) + .32f * sk_n2(u * .18f + w1, v * 1.1f) + .18f * sk_n2(u * .42f, v * 2.6f + w1);
    float dc = sk_sm(.58f, .85f, n) * SKJ.cir * sk_sm(.02f, .2f, rho); if (dc <= 0) return; float al = 1 - expf(-dc * 1.6f), hz = 1 - expf(-tc * (1 / 170.f)), cosL = d[0] * SKJ.Lc[0] + d[1] * SKJ.Lc[1] + d[2] * SKJ.Lc[2];
    float ph = .09f + 1.6f * sk_hg(cosL, .7f); for (int c = 0; c < 3; c++) C[c] = (SKJ.sunI[c] * ph + SKJ.amb[c] * .6f) * al * (1 - hz); *T = 1 - al * (1 - hz);
}
static void sk_blur_cb(SkyCB *cb, int w, int hh) {   /* lọc mịn 3x3 (1-2-1) khử hạt nhiễu bước ngẫu nhiên của ray-march */
    static float *tmp; static size_t cap; size_t n = (size_t)w * hh * 4; if (n > cap) { free(tmp); tmp = malloc(n * sizeof(float)); cap = tmp ? n : 0; } if (!tmp) return;
    for (int pass = 0; pass < 2; pass++) { const float *s = pass ? tmp : cb->c; float *d = pass ? cb->c : tmp;
        for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 4; c++) { float a, b, e;
            if (!pass) { a = s[((size_t)y * w + (x > 0 ? x - 1 : 0)) * 4 + c]; b = s[((size_t)y * w + x) * 4 + c]; e = s[((size_t)y * w + (x < w - 1 ? x + 1 : x)) * 4 + c]; }
            else { a = s[((size_t)(y > 0 ? y - 1 : 0) * w + x) * 4 + c]; b = s[((size_t)y * w + x) * 4 + c]; e = s[((size_t)(y < hh - 1 ? y + 1 : y) * w + x) * 4 + c]; }
            d[((size_t)y * w + x) * 4 + c] = (a + 2 * b + e) * .25f; } }
}
static inline void sk_dir(int x, int y, float *d) {
    float dx = (x - cam.cx) / cam.fpx, dy = (cam.cy - y) / cam.fpx; d[0] = cam.fx + cam.rx * dx + cam.ux * dy; d[1] = cam.fy + cam.ry * dx + cam.uy * dy; d[2] = cam.fz + cam.rz * dx + cam.uz * dy;
    float l = 1 / (sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-9f); d[0] *= l; d[1] *= l; d[2] *= l;
}
/* Khi đang xoay/kéo: không dựng lại mây (ít bước -> vằn sọc/nhiễu), mà chiếu lại khung mây NÉT vừa vẽ lúc đứng yên (đúng khi chỉ xoay camera). */
static struct { float *c; size_t cap; int w, h, dv, x0, y0; Cam cam; unsigned long long psig, sig; int valid; } SKA;
static int sk_reproj(const float *d, float *o) {
    const Cam *a = &SKA.cam; float df = d[0] * a->fx + d[1] * a->fy + d[2] * a->fz; if (df < .05f) return 0;
    float sx = a->cx + a->fpx * (d[0] * a->rx + d[1] * a->ry + d[2] * a->rz) / df, sy = a->cy - a->fpx * (d[0] * a->ux + d[1] * a->uy + d[2] * a->uz) / df;
    float fx = (sx - SKA.x0 - SKA.dv * .5f) / SKA.dv, fy = (sy - SKA.y0 - SKA.dv * .5f) / SKA.dv; if (fx < 0 || fy < 0 || fx > SKA.w - 1 || fy > SKA.h - 1) return 0;
    int i = (int)fx, j = (int)fy, i1 = i + 1 < SKA.w ? i + 1 : i, j1 = j + 1 < SKA.h ? j + 1 : j; float u = fx - i, v = fy - j;
    const float *p00 = SKA.c + ((size_t)j * SKA.w + i) * 4, *p10 = SKA.c + ((size_t)j * SKA.w + i1) * 4, *p01 = SKA.c + ((size_t)j1 * SKA.w + i) * 4, *p11 = SKA.c + ((size_t)j1 * SKA.w + i1) * 4;
    for (int c = 0; c < 4; c++) { float x0 = p00[c] + (p10[c] - p00[c]) * u, x1 = p01[c] + (p11[c] - p01[c]) * u; o[c] = x0 + (x1 - x0) * v; } return 1;
}
static void *sk_cloud_worker(void *arg) {
    (void)arg; for (;;) { int j = __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (j >= SKJ.ch) break;
        for (int i = 0; i < SKJ.cw; i++) { float d[3], C[3], T, C2[3], T2; sk_dir(SKJ.x0 + i * SKJ.dv + SKJ.dv / 2, SKJ.y0 + j * SKJ.dv + SKJ.dv / 2, d);
            if (SKJ.rp && sk_reproj(d, SKJ.cb->c + ((size_t)j * SKJ.cw + i) * 4)) continue;
            float jit = SKJ.ns >= 32 ? sk_h3(i, j, 99) : .5f; sk_cloud_px(d, jit, C, &T); sk_cirrus_px(d, C2, &T2);
            float *o = SKJ.cb->c + ((size_t)j * SKJ.cw + i) * 4; for (int c = 0; c < 3; c++) o[c] = C[c] + T * C2[c]; o[3] = T * T2; } }
    return NULL;
}
static void sk_run(void *(*fn)(void *)) {
    int nt = gk_nthreads(); SKJ.next = 0; pthread_t th[64]; int made = 0; for (int i = 1; i < nt && made < 63; i++) if (pthread_create(&th[made], NULL, fn, NULL) == 0) made++;
    fn(NULL); for (int i = 0; i < made; i++) pthread_join(th[i], NULL);
}

/* ---- sinh noise (một lần, đa luồng) ---- */
static inline unsigned sk_hu(int x, int y, int z, int s) { unsigned h = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u ^ (unsigned)s * 2654435761u; h ^= h >> 13; h *= 1274126177u; h ^= h >> 16; return h; }
static float sk_wor(float x, float y, float z, int f, int seed) {   /* Worley F1 tuần hoàn, trả 1 - khoảng cách (búi tròn) */
    float px = x * f, py = y * f, pz = z * f, best = 9; int ix = (int)floorf(px), iy = (int)floorf(py), iz = (int)floorf(pz);
    for (int dz = -1; dz <= 1; dz++) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int cx = ix + dx, cy = iy + dy, cz = iz + dz; unsigned q = sk_hu(((cx % f) + f) % f, ((cy % f) + f) % f, ((cz % f) + f) % f, seed);
        float fx = cx + (q & 255) / 255.f - px, fy = cy + ((q >> 8) & 255) / 255.f - py, fz = cz + ((q >> 16) & 255) / 255.f - pz, d = fx * fx + fy * fy + fz * fz; if (d < best) best = d; }
    float r = 1 - sqrtf(best) * 1.15f; return r < 0 ? 0 : r > 1 ? 1 : r;
}
static float sk_pv(float x, float y, float z, int f, int seed) {   /* value noise tuần hoàn */
    float px = x * f, py = y * f, pz = z * f; int ix = (int)floorf(px), iy = (int)floorf(py), iz = (int)floorf(pz); float fx = px - ix, fy = py - iy, fz = pz - iz; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz); float v[8];
    for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) v[k * 4 + j * 2 + i] = (sk_hu((ix + i) % f, (iy + j) % f, (iz + k) % f, seed) & 0xffff) / 65535.f;
    float a0 = v[0] + (v[1] - v[0]) * fx, a1 = v[2] + (v[3] - v[2]) * fx, a2 = v[4] + (v[5] - v[4]) * fx, a3 = v[6] + (v[7] - v[6]) * fx, b0 = a0 + (a1 - a0) * fy, b1 = a2 + (a3 - a2) * fy; return b0 + (b1 - b0) * fz;
}
static void *sk_noise_worker(void *arg) {
    (void)arg; for (;;) { int s = __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (s >= SK_BN + SK_DN) break;
        if (s < SK_BN) { int k = s; for (int j = 0; j < SK_BN; j++) for (int i = 0; i < SK_BN; i++) { float x = (i + .5f) / SK_BN, y = (j + .5f) / SK_BN, z = (k + .5f) / SK_BN;
            float pf = (sk_pv(x, y, z, 4, 1) * .5f + sk_pv(x, y, z, 8, 2) * .3f + sk_pv(x, y, z, 16, 3) * .2f), w1 = sk_wor(x, y, z, 4, 11), pw = w1 + pf * (1 - w1);
            unsigned char *o = SKN_B + (((size_t)k * SK_BN + j) * SK_BN + i) * 4; float v[4] = {pw, sk_wor(x, y, z, 4, 12), sk_wor(x, y, z, 8, 13), sk_wor(x, y, z, 16, 14)}; for (int c = 0; c < 4; c++) o[c] = (unsigned char)(v[c] * 255.f + .5f); } }
        else { int k = s - SK_BN; for (int j = 0; j < SK_DN; j++) for (int i = 0; i < SK_DN; i++) { float x = (i + .5f) / SK_DN, y = (j + .5f) / SK_DN, z = (k + .5f) / SK_DN;
            float d = sk_wor(x, y, z, 2, 21) * .625f + sk_wor(x, y, z, 4, 22) * .25f + sk_wor(x, y, z, 8, 23) * .125f; SKN_D[((size_t)k * SK_DN + j) * SK_DN + i] = (unsigned char)(d * 255.f + .5f); } } }
    return NULL;
}
static void sk_noise_init(void) {
    if (skn_ok) return; SKN_B = malloc((size_t)SK_BN * SK_BN * SK_BN * 4); SKN_D = malloc((size_t)SK_DN * SK_DN * SK_DN); if (!SKN_B || !SKN_D) { free(SKN_B); free(SKN_D); SKN_B = SKN_D = NULL; return; }
    SKJ.next = 0; sk_run(sk_noise_worker); skn_ok = 1;
}
/* ---------- cubemap mây (cả vòm trời) dựng dần: xoay camera chỉ cần lấy mẫu, không phải ray-march lại ---------- */
#ifndef CM_R
#define CM_R 512                   /* 1024 chậm 4 lần mà mây mềm nên gần như không khác; muốn nét hơn: -DCM_R=768 -DCM_T=48 */
#endif
#ifndef CM_T
#define CM_T 32                    /* ô nhỏ: mỗi vòng dựng ngắn, khung hình không bị khựng */
#endif
#define CM_N (CM_R / CM_T)
#define CM_ROWS ((CM_N * 9 + 15) / 16)                  /* mặt bên chỉ cần phần trên đường chân trời (độ cao > -0.12) */
#define CM_K (1.f + 2.f / CM_R)    /* phủ lấn nhẹ ra ngoài mặt để nội suy không lộ đường nối */
#define CM_CS 16.f                 /* màu HDR lưu 16 bit: giá trị / 16 */
static struct { uint16_t *px; unsigned char *st; int done, total; unsigned long long psig; int valid; } CM;   /* st: 0 chưa dựng, 1 xong, 2 không cần */
static struct { uint16_t *px; unsigned char *st; int valid; } CMO;   /* cubemap cũ đã dựng xong: hiển thị tạm trong lúc cubemap mới còn đang dựng (ô nào chưa xong lấy từ đây) */
static float CMD[5 * CM_N * CM_N][3];
static inline void cm_dir(int f, float a, float b, float *d) {
    switch (f) { case 0: d[0] = 1; d[1] = b; d[2] = -a; break; case 1: d[0] = -1; d[1] = b; d[2] = a; break; case 2: d[0] = a; d[1] = b; d[2] = 1; break; case 3: d[0] = -a; d[1] = b; d[2] = -1; break; default: d[0] = a; d[1] = 1; d[2] = b; }
    float l = 1.f / sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); d[0] *= l; d[1] *= l; d[2] *= l;
}
static inline void cm_texel_dir(int f, int i, int j, float *d) {
    float a = (2 * (i + .5f) / CM_R - 1) * CM_K, b = f < 4 ? (1 - 2 * (j + .5f) / CM_R) * CM_K : (2 * (j + .5f) / CM_R - 1) * CM_K; cm_dir(f, a, b, d);
}
static inline void cm_lookup(const float *d, int *f, float *u, float *v) {
    float ax = fabsf(d[0]), ay = fabsf(d[1]), az = fabsf(d[2]), a, b;
    if (d[1] > 0 && ay >= ax && ay >= az) { *f = 4; a = d[0] / d[1]; b = d[2] / d[1]; }
    else if (ax >= az) { if (d[0] > 0) { *f = 0; a = -d[2] / d[0]; b = d[1] / d[0]; } else { *f = 1; a = d[2] / -d[0]; b = d[1] / -d[0]; } }
    else { if (d[2] > 0) { *f = 2; a = d[0] / d[2]; b = d[1] / d[2]; } else { *f = 3; a = d[0] / d[2]; b = d[1] / -d[2]; } }
    a /= CM_K; b /= CM_K; *u = (a + 1) * .5f * CM_R - .5f; *v = (*f < 4 ? (1 - b) : (1 + b)) * .5f * CM_R - .5f;
}
static int cm_sample_from(const uint16_t *px, const unsigned char *stp, const float *d, float *o) {   /* 1 nếu cả 4 texel lân cận đã dựng xong */
    int f; float u, v; cm_lookup(d, &f, &u, &v); const float mx = CM_R - 1.001f; if (u < 0) u = 0; if (v < 0) v = 0; if (u > mx) u = mx; if (v > mx) v = mx;
    int i = (int)u, j = (int)v; float fu = u - i, fv = v - j; const unsigned char *st = stp + f * CM_N * CM_N;
    if (st[(j / CM_T) * CM_N + i / CM_T] != 1 || st[(j / CM_T) * CM_N + (i + 1) / CM_T] != 1 || st[((j + 1) / CM_T) * CM_N + i / CM_T] != 1 || st[((j + 1) / CM_T) * CM_N + (i + 1) / CM_T] != 1) return 0;
    const uint16_t *b0 = px + ((size_t)f * CM_R * CM_R + (size_t)j * CM_R + i) * 4, *b1 = b0 + 4, *b2 = b0 + (size_t)CM_R * 4, *b3 = b2 + 4;
    for (int c = 0; c < 4; c++) { float x0 = b0[c] + (b1[c] - b0[c]) * fu, x1 = b2[c] + (b3[c] - b2[c]) * fu, r = (x0 + (x1 - x0) * fv) * (1.f / 65535.f); o[c] = c < 3 ? r * CM_CS : r; }
    return 1;
}
static int cm_sample(const float *d, float *o) {
    if (!CM.valid) return 0; if (cm_sample_from(CM.px, CM.st, d, o)) return 1;
    return CMO.valid && cm_sample_from(CMO.px, CMO.st, d, o);   /* ô mới chưa xong: dùng bản cũ, không phải ray-march lại khi xoay */
}
static void cm_render_tile(int f, int ti, int tj) {
    enum { P = CM_T + 2 }; float tmp[P * P * 4], tb[P * P * 4];
    for (int jj = 0; jj < P; jj++) for (int ii = 0; ii < P; ii++) {
        int i = ti * CM_T + ii - 1, j = tj * CM_T + jj - 1; i = i < 0 ? 0 : i > CM_R - 1 ? CM_R - 1 : i; j = j < 0 ? 0 : j > CM_R - 1 ? CM_R - 1 : j;
        float d[3], C[3], T, C2[3], T2; cm_texel_dir(f, i, j, d); sk_cloud_px(d, sk_h3(i, j, f + 7), C, &T); sk_cirrus_px(d, C2, &T2); float *o = tmp + (jj * P + ii) * 4; for (int c = 0; c < 3; c++) o[c] = C[c] + T * C2[c]; o[3] = T * T2; }
    for (int jj = 0; jj < P; jj++) for (int ii = 0; ii < P; ii++) for (int c = 0; c < 4; c++) { int a = ii > 0 ? ii - 1 : 0, b = ii < P - 1 ? ii + 1 : P - 1; tb[(jj * P + ii) * 4 + c] = (tmp[(jj * P + a) * 4 + c] + 2 * tmp[(jj * P + ii) * 4 + c] + tmp[(jj * P + b) * 4 + c]) * .25f; }
    for (int jj = 1; jj <= CM_T; jj++) for (int ii = 1; ii <= CM_T; ii++) { uint16_t *o = CM.px + ((size_t)f * CM_R * CM_R + (size_t)(tj * CM_T + jj - 1) * CM_R + (ti * CM_T + ii - 1)) * 4;
        for (int c = 0; c < 4; c++) { float v = (tb[((jj - 1) * P + ii) * 4 + c] + 2 * tb[(jj * P + ii) * 4 + c] + tb[((jj + 1) * P + ii) * 4 + c]) * .25f; if (c < 3) v *= 1.f / CM_CS; v = v < 0 ? 0 : v > 1 ? 1 : v; o[c] = (uint16_t)(v * 65535.f + .5f); } }
}
static struct { int list[64]; int n; } CMJ;
static void *cm_worker(void *arg) {
    (void)arg; for (;;) { int q = __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (q >= CMJ.n) break; int t = CMJ.list[q], f = t / (CM_N * CM_N), r = t % (CM_N * CM_N); cm_render_tile(f, r % CM_N, r / CM_N); CM.st[t] = 1; __atomic_fetch_add(&CM.done, 1, __ATOMIC_RELAXED); }
    return NULL;
}
static void cm_reset(unsigned long long psig) {
    if (CM.valid && CM.px && CM.st && CM.total > 0 && CM.done == CM.total) { uint16_t *tp = CMO.px; unsigned char *ts = CMO.st; CMO.px = CM.px; CMO.st = CM.st; CMO.valid = 1; CM.px = tp; CM.st = ts; }   /* bản vừa xong thành bản dự phòng, tái dùng bộ nhớ của bản dự phòng trước */
    if (!CM.px) { CM.px = malloc((size_t)5 * CM_R * CM_R * 4 * sizeof(uint16_t)); CM.st = malloc(5 * CM_N * CM_N); static int dir_ok; if (!dir_ok) { for (int t = 0; t < 5 * CM_N * CM_N; t++) { int f = t / (CM_N * CM_N), r = t % (CM_N * CM_N); cm_texel_dir(f, (r % CM_N) * CM_T + CM_T / 2, (r / CM_N) * CM_T + CM_T / 2, CMD[t]); } dir_ok = 1; } }
    if (!CM.px || !CM.st) { free(CM.px); free(CM.st); CM.px = NULL; CM.st = NULL; CM.valid = 0; return; }
    CM.total = 0; CM.done = 0; for (int t = 0; t < 5 * CM_N * CM_N; t++) { int f = t / (CM_N * CM_N), r = t % (CM_N * CM_N); int need = f == 4 || (r / CM_N) < CM_ROWS; CM.st[t] = need ? 0 : 2; CM.total += need; }
    CM.psig = psig; CM.valid = 1;
}
static void cm_step(double budget_ms) {   /* dựng các ô gần hướng đang nhìn nhất trước, trong giới hạn thời gian */
    if (!CM.valid || budget_ms <= 0) return; int nt = gk_nthreads(); if (nt > 32) nt = 32; double t0 = sk_now();
    SKJ.ns = 56; SKJ.nl = 5; SKJ.rp = 0;
    while (CM.done < CM.total && (sk_now() - t0) * 1e3 < budget_ms) {
        CMJ.n = 0; for (int k = 0; k < nt; k++) { int best = -1; float bs = -2; for (int t = 0; t < 5 * CM_N * CM_N; t++) { if (CM.st[t] != 0) continue; int dup = 0; for (int q = 0; q < CMJ.n; q++) if (CMJ.list[q] == t) { dup = 1; break; } if (dup) continue;
                float s = CMD[t][0] * cam.fx + CMD[t][1] * cam.fy + CMD[t][2] * cam.fz; if (s > bs) { bs = s; best = t; } } if (best < 0) break; CMJ.list[CMJ.n++] = best; }
        if (!CMJ.n) break; SKJ.next = 0; sk_run(cm_worker);
    }
}
/* ---------- sao, Ngân Hà, Mặt Trăng ---------- */
static float sk_stars(const float *d, float fpx, float *tint) {
    float ax = fabsf(d[0]), ay = fabsf(d[1]), az = fabsf(d[2]); int m = ax > ay && ax > az ? 0 : ay > az ? 1 : 2, m1 = (m + 1) % 3, m2 = (m + 2) % 3; const float K = 110.f;
    float im = 1.f / fabsf(d[m]), fa = (d[m1] * im + 1) * K, fb = (d[m2] * im + 1) * K; int ia = (int)fa, ib = (int)fb, face = m * 2 + (d[m] > 0), best = 0; float sg = .8f * K / fpx, acc = 0; tint[0] = tint[1] = tint[2] = 1; (void)best;
    for (int da = -1; da <= 1; da++) for (int db = -1; db <= 1; db++) {
        int ca = ia + da, cb = ib + db; float h = sk_h3(ca + face * 4096, cb, 31); if (h > .06f) continue;
        float u = h / .06f, bx = ca + .2f + .6f * sk_h3(ca, cb + face * 977, 5), by = cb + .2f + .6f * sk_h3(ca + 13, cb, face + 9), rx = fa - bx, ry = fb - by, g = expf(-(rx * rx + ry * ry) / (2 * sg * sg));
        float amp = .012f + .95f * powf(1 - u, 8.f); if (g * amp > acc) { acc = g * amp; float tc = sk_h3(ca, cb, face + 50); tint[0] = .75f + .25f * (1 - tc); tint[1] = .8f; tint[2] = .75f + .25f * tc; } }
    return acc;
}
static float sk_milky(const float *d) {
    float x = d[0] * .35f + d[1] * .8f + d[2] * .49f, band = expf(-(x * x) / .02f); if (band < .02f) return 0;
    float n = sk_n3(d[0] * 5, d[1] * 5, d[2] * 5) * .6f + sk_n3(d[0] * 13, d[1] * 13 + 4, d[2] * 13) * .4f, lane = 1 - .7f * expf(-(x * x) / .0016f) * sk_sm(.3f, .7f, sk_n3(d[0] * 9 + 2, d[1] * 9, d[2] * 9));
    return band * (.35f + .9f * n) * lane;
}

/* ---------- vẽ ---------- */
static inline int sk_gpos(int j, int a, int b, int st) { int p = a + j * st; return p < b - 1 ? p : b - 1; }   /* toạ độ điểm lưới thứ j (điểm cuối kẹp vào b-1) */
static void *sk_pix_worker(void *arg) {
    (void)arg; const int k = SKJ.k, night = k == 2; const float se = SKL.se, sdeg = se * 57.29578f, expo = SKJ.expo;
    float sf = night ? 1.f : sk_sm(-3.f, -13.f, sdeg), mv = sk_sm(-.12f, .06f, Ld[1]); const float dayf = sk_sm(-8.f, 28.f, sdeg);
    for (;;) { int jr = __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (jr >= SKJ.nr) break; int y = sk_gpos(jr, SKJ.y0, SKJ.y1, SKJ.st);
        for (int ic = 0; ic < SKJ.nc; ic++) { int x = sk_gpos(ic, SKJ.x0, SKJ.x1, SKJ.st);
            float d[3]; sk_dir(x, y, d); float rho = d[1], cs = d[0] * Ld[0] + d[1] * Ld[1] + d[2] * Ld[2], q = (1 - cs) > 0 ? 1 - cs : 0, ang = sqrtf(2 * q), hdr[3], Tc = 1;
            if (k == 3) {   /* mây phủ: lớp stratus xám, sáng hơn ở thiên đỉnh và quanh mặt trời */
                float r = rho > 0 ? rho : 0, base = (1 + 2 * r) / 3, e = rho > .05f ? rho : .05f; float px = d[0] / e * 1.6f + SKJ.ox * .4f, pz = d[2] / e * 1.6f + SKJ.oz * .4f;
                float n = sk_f2(px, pz, 5), n2 = sk_f2(px * .35f + 9, pz * .35f, 3), dark = sk_sm(.3f, .75f, n) * .55f + n2 * .5f, cv = lt.cloud, hz = sk_sm(.02f, .35f, rho);
                float shade = 1 - (.1f + .42f * cv) * dark * hz; float glow = .9f * expf(-ang / .35f) * dayf * (1 - .5f * cv); float I = (.08f + .92f * dayf) * 1.05f;
                float lv = I * base * shade * (1 + glow); float low = 1 - dayf; hdr[0] = lv * (.82f + .1f * low) * 1.0f; hdr[1] = lv * (.86f - .02f * low); hdr[2] = lv * (.95f - .12f * low);
                if (rho < 0) { float g = sk_sm(0, .15f, -rho); for (int c = 0; c < 3; c++) hdr[c] *= 1 - .45f * g; }
            } else if (night) {
                float r = rho > 0 ? rho : 0, w = powf(1 - r, 2.2f); hdr[0] = .0018f + (.0070f - .0018f) * w; hdr[1] = .0027f + (.0105f - .0027f) * w; hdr[2] = .0070f + (.0250f - .0070f) * w;
                float halo = (.16f * expf(-ang / .04f) + .035f * expf(-ang / .30f)) * mv; hdr[0] += halo * .75f; hdr[1] += halo * .85f; hdr[2] += halo;
                if (rho < 0) { float g = sk_sm(0, .2f, -rho); for (int c = 0; c < 3; c++) hdr[c] *= 1 - .6f * g; }
            } else {
                float r = rho > 0 ? rho : 0; sk_lut(r, cs, hdr);
                if (rho < 0) { float g = sk_sm(0, .1f, -rho), dk = 1 - .5f * sk_sm(0, .6f, -rho); hdr[0] *= (1 - g) + g * .22f * dk; hdr[1] *= (1 - g) + g * .24f * dk; hdr[2] *= (1 - g) + g * .21f * dk; }
            }
            int gotc = 0; { float c2[4]; if (SKJ.cm && rho > -.02f && cm_sample(d, c2)) { Tc = c2[3]; for (int c = 0; c < 3; c++) hdr[c] = c2[c] + Tc * hdr[c]; gotc = 1; } }
            if (!gotc && SKJ.cb && rho > -.05f) {   /* ghép lớp mây (nội suy song tuyến từ bộ đệm độ phân giải thấp) */
                float fx = (x - SKJ.x0) / (float)SKJ.dv - .5f + .5f / SKJ.dv, fy = (y - SKJ.y0) / (float)SKJ.dv - .5f + .5f / SKJ.dv; if (fx < 0) fx = 0; if (fy < 0) fy = 0;
                int i = (int)fx, j = (int)fy; if (i > SKJ.cw - 2) i = SKJ.cw - 2 > 0 ? SKJ.cw - 2 : 0; if (j > SKJ.ch - 2) j = SKJ.ch - 2 > 0 ? SKJ.ch - 2 : 0; float u = fx - i, v = fy - j; if (u > 1) u = 1; if (v > 1) v = 1;
                int i1 = i + 1 < SKJ.cw ? i + 1 : i, j1 = j + 1 < SKJ.ch ? j + 1 : j; const float *a = SKJ.cb->c + ((size_t)j * SKJ.cw + i) * 4, *b = SKJ.cb->c + ((size_t)j * SKJ.cw + i1) * 4, *c2 = SKJ.cb->c + ((size_t)j1 * SKJ.cw + i) * 4, *dd = SKJ.cb->c + ((size_t)j1 * SKJ.cw + i1) * 4; float cc[4];
                for (int c = 0; c < 4; c++) { float x0 = a[c] + (b[c] - a[c]) * u, x1 = c2[c] + (dd[c] - c2[c]) * u; cc[c] = x0 + (x1 - x0) * v; }
                Tc = cc[3]; for (int c = 0; c < 3; c++) hdr[c] = cc[c] + Tc * hdr[c];
            }
            float col[3]; for (int c = 0; c < 3; c++) col[c] = sk_aces(hdr[c] * expo);
            if (!lt.nosun && !night && k != 3 && rho > -.002f && ang < .02f) {   /* đĩa mặt trời (có tối viền), cường độ giảm khi bị mây che */
                const float R = .0062f; float px = 1.f / cam.fpx, cov = sk_cl((R - ang) / px + .5f);
                if (cov > 0) { float rr = ang / R; rr = rr > 1 ? 1 : rr; float mu = sqrtf(1 - rr * rr), li = 1 - .5f * (1 - mu), mx = SKL.sunT[0] > SKL.sunT[1] ? SKL.sunT[0] : SKL.sunT[1]; if (SKL.sunT[2] > mx) mx = SKL.sunT[2]; mx += 1e-6f;
                    float vis = sk_sm(.02f, .45f, Tc) * cov; for (int c = 0; c < 3; c++) col[c] += (sk_cl(SKL.sunT[c] / mx * 1.15f * li * 1.3f) - col[c]) * vis; }
            }
            if (night && !lt.nosun && rho > -.01f && ang < .03f) {   /* Mặt Trăng */
                const float R = .0105f; float px = 1.f / cam.fpx, cov = sk_cl((R - ang) / px + .5f) * mv * sk_sm(.02f, .4f, Tc);
                if (cov > 0) { float ux = (d[0] - Ld[0]) * 95.f, uy = (d[1] - Ld[1]) * 95.f, uz = (d[2] - Ld[2]) * 95.f, mar = sk_n3(ux + 3, uy, uz) * .6f + sk_n3(ux * 2.3f, uy * 2.3f, uz * 2.3f + 5) * .4f, sh = .62f + .38f * sk_sm(.35f, .65f, mar), rr = ang / R, edge = 1 - .25f * rr * rr;
                    float L = sh * edge; float mc[3] = {.93f * L, .94f * L, 1.0f * L}; for (int c = 0; c < 3; c++) col[c] += (mc[c] - col[c]) * cov; }
            }
            if (sf > .01f && rho > 0) {   /* sao + Ngân Hà (cộng sau tone map), mờ đi dưới mây / gần mặt trăng / khi trời còn sáng */
                float lum = (col[0] + col[1] + col[2]) * .3333f, vis = sf * Tc * sk_cl(1 - lum * 14.f) * sk_sm(0.f, .12f, rho), tint[3];
                if (night) vis *= 1 - sk_cl((.16f * expf(-ang / .04f) + .035f * expf(-ang / .30f)) * mv * 9.f);
                if (vis > .003f) { float sv = sk_stars(d, cam.fpx, tint), mw = sk_milky(d) * .022f; for (int c = 0; c < 3; c++) col[c] += (sv * tint[c] + mw * (c == 2 ? 1.f : c == 1 ? .92f : .85f)) * vis; }
            }
            float dith = (fmodf(52.9829189f * fmodf(.06711056f * x + .00583715f * y, 1.f), 1.f) - .5f) * (1.f / 255.f); u32 pr[3];
            for (int c = 0; c < 3; c++) { float v = sk_gamma(col[c] > 1 ? 1 : col[c]) * 255.f + dith * 255.f + .5f; pr[c] = (u32)(v < 0 ? 0 : v > 255 ? 255 : v); }
            fb[(size_t)y * W + x] = 0xff000000u | pr[0] << 16 | pr[1] << 8 | pr[2];
        } }
    return NULL;
}
static inline u32 sk_mix(u32 a, u32 b, int w) { u32 o = 0xff000000u; for (int sh = 0; sh <= 16; sh += 8) o |= (u32)(((a >> sh & 255) * (256 - w) + (b >> sh & 255) * w) >> 8) << sh; return o; }
static void *sk_vfill_worker(void *arg) {   /* nội suy dọc giữa hai hàng lưới, chỉ tại các cột lưới */
    (void)arg; for (;;) { int j = __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (j >= SKJ.nr - 1) break; int ya = sk_gpos(j, SKJ.y0, SKJ.y1, SKJ.st), yb = sk_gpos(j + 1, SKJ.y0, SKJ.y1, SKJ.st);
        for (int y = ya + 1; y < yb; y++) { int w = (y - ya) * 256 / (yb - ya); for (int ic = 0; ic < SKJ.nc; ic++) { int x = sk_gpos(ic, SKJ.x0, SKJ.x1, SKJ.st); fb[(size_t)y * W + x] = sk_mix(fb[(size_t)ya * W + x], fb[(size_t)yb * W + x], w); } } }
    return NULL;
}
static void *sk_hfill_worker(void *arg) {   /* nội suy ngang giữa các cột lưới trên từng hàng */
    (void)arg; for (;;) { int y = SKJ.y0 + __atomic_fetch_add(&SKJ.next, 1, __ATOMIC_RELAXED); if (y >= SKJ.y1) break; u32 *r = fb + (size_t)y * W;
        for (int i = 0; i < SKJ.nc - 1; i++) { int xa = sk_gpos(i, SKJ.x0, SKJ.x1, SKJ.st), xb = sk_gpos(i + 1, SKJ.x0, SKJ.x1, SKJ.st); for (int x = xa + 1; x < xb; x++) r[x] = sk_mix(r[xa], r[xb], (x - xa) * 256 / (xb - xa)); } }
    return NULL;
}
static void sk_view_cb(int x0, int y0, int x1, int y1, int dv, int ns, int nl, unsigned long long psig) {   /* bộ đệm mây theo khung nhìn (cache theo camera + thông số) */
    int w = x1 - x0, h = y1 - y0; SKJ.dv = dv; SKJ.ns = ns; SKJ.nl = nl; SKJ.rp = 0; SKJ.cw = (w + dv - 1) / dv; SKJ.ch = (h + dv - 1) / dv;
    struct { float c[14]; int i[8]; unsigned long long p; } sg; memset(&sg, 0, sizeof sg); const float cf[14] = {cam.ex, cam.ey, cam.ez, cam.rx, cam.ry, cam.rz, cam.ux, cam.uy, cam.uz, cam.fx, cam.fy, cam.fz, cam.fpx, cam.ppu}; memcpy(sg.c, cf, sizeof cf);
    sg.i[0] = x0; sg.i[1] = y0; sg.i[2] = x1; sg.i[3] = y1; sg.i[4] = cam.cx; sg.i[5] = cam.cy; sg.i[6] = dv; sg.i[7] = ns; sg.p = psig; unsigned long long sig = fnv_mix(1469598103934665603ull, &sg, sizeof sg); SkyCB *cb = NULL;
    for (int i = 0; i < 2; i++) if (SKC[i].valid && SKC[i].sig == sig) cb = &SKC[i];
    if (!cb) { cb = &SKC[skc_next]; skc_next ^= 1; size_t need = (size_t)SKJ.cw * SKJ.ch * 4; static size_t cap[2]; int ix = (int)(cb - SKC); if (need > cap[ix]) { free(cb->c); cb->c = malloc(need * sizeof(float)); cap[ix] = cb->c ? need : 0; }
        if (cb->c) { SKJ.cb = cb; SKJ.next = 0; sk_run(sk_cloud_worker); if (ns >= 32) sk_blur_cb(cb, SKJ.cw, SKJ.ch); cb->sig = sig; cb->valid = 1; cb->w = SKJ.cw; cb->h = SKJ.ch; } else cb->valid = 0; }
    SKJ.cb = cb && cb->valid ? cb : NULL;
}
static void sky_fill(int x0, int y0, int x1, int y1) {
    if (!sk_gam_ok) { for (int i = 0; i <= 4096; i++) { float x = i / 4096.f; SK_GAM[i] = x <= .0031308f ? 12.92f * x : 1.055f * powf(x, 1 / 2.4f) - .055f; } sk_gam_ok = 1; }
    int k = lt.sky & 3, w = x1 - x0, h = y1 - y0; if (w <= 0 || h <= 0) return;
    float sc = lt.pit < -1.5f ? -1.5f : lt.pit > 1.5f ? 1.5f : lt.pit;
    if (k == 0 || k == 1) { if (!SKL.valid || SKL.sky != k || fabsf(SKL.se - sc) > .0006f) sk_build(k); }
    else { SKL.se = sc; SKL.sky = k; SKL.valid = 0; }
    SKJ.x0 = x0; SKJ.y0 = y0; SKJ.x1 = x1; SKJ.y1 = y1; SKJ.k = k; SKJ.cover = lt.cloud; SKJ.cir = k == 3 ? 0 : lt.cloud > .04f ? sk_cl((lt.cloud - .25f) * 1.1f) * .16f : 0;
    SKJ.ox = (ov_on ? 0.f : ptime) * .35f + 31.7f; SKJ.oz = 12.3f;   /* mây ở vô cực: không dịch theo vị trí camera */ for (int c = 0; c < 3; c++) SKJ.Lc[c] = Ld[c];
    if (k == 2) { static const float mc[3] = {.30f, .36f, .52f}; SKJ.expo = 1; for (int c = 0; c < 3; c++) { SKJ.sunI[c] = mc[c] * .22f * (Ld[1] > -.1f ? 1.f : 0.f) * sk_sm(-.12f, .08f, Ld[1]); SKJ.amb[c] = mc[c] * .012f; } }
    else if (k == 3) { SKJ.expo = 1; }
    else { SKJ.expo = SKL.expo; for (int c = 0; c < 3; c++) { SKJ.sunI[c] = SK_ISUN * SKL.clT[c] * .42f;   /* mây không cháy trắng: giữ bóng giữa các búi */ { float lm = .2126f * SKL.amb[0] + .7152f * SKL.amb[1] + .0722f * SKL.amb[2]; SKJ.amb[c] = (SKL.amb[c] * .45f + lm * .55f) * 1.5f; }   /* ambient trung tính hơn: đáy mây xám sáng, không xanh đen */ } }
    if (getenv("GK_NOCIR")) SKJ.cir = 0;
    SKJ.cb = NULL;
    const int mvq = (g_gui && g_interact && ov_on && !getenv("GK_SKYHQ")) || getenv("GK_SKYMOVE"); SKJ.st = mvq && w >= 64 && h >= 64 ? 4 : 1; SKJ.nr = (h - 1 + SKJ.st - 1) / SKJ.st + 1; SKJ.nc = (w - 1 + SKJ.st - 1) / SKJ.st + 1;   /* đang xoay/kéo: tính sao thưa 4x4 rồi nội suy */
    double T0 = sk_now(); if (k != 3 && lt.cloud > .01f && !skn_ok) sk_noise_init(); double T1 = sk_now();
    SKJ.cm = 0; SKJ.cb = NULL; SKJ.rp = 0; sk_pending = 0; static unsigned long long last_psig;
    if (k != 3 && lt.cloud > .01f && skn_ok) {
        const float tdrift = ov_on ? 0.f : ptime;   /* ptime KHÔNG nằm trong chữ ký khi chỉnh sửa/phát (chạy flame không dựng lại mây); chỉ xuất ảnh/video mây mới trôi */
        struct { float a[7]; } pg; memset(&pg, 0, sizeof pg); pg.a[0] = lt.cloud; pg.a[1] = lt.pit; pg.a[2] = lt.yaw; pg.a[3] = tdrift; pg.a[4] = (float)k; pg.a[5] = SKJ.expo; pg.a[6] = (float)lt.nosun;
        unsigned long long psig = fnv_mix(1469598103934665603ull, &pg, sizeof pg);
        if (ov_on) {
            /* Cubemap mây (cả vòm trời) dựng dần ở nền, ưu tiên hướng đang nhìn: xoay camera chỉ việc lấy mẫu -> nét ở mọi hướng, không lag */
            int same = psig == last_psig; last_psig = psig; if (!CM.valid || CM.psig != psig) cm_reset(psig);
            if (CM.valid) { cm_step(getenv("GK_CMFULL") ? 1e9 : same ? (g_interact ? 10.0 : 35.0) : 0.0); SKJ.cm = 1; sk_pending = CM.done < CM.total; SKJ.st = 1; SKJ.nr = h; SKJ.nc = w; }
            if (!CMO.valid && (!CM.valid || CM.done < CM.total)) { if (same && !g_interact) sk_view_cb(x0, y0, x1, y1, 3, 24, 3, psig); else sk_view_cb(x0, y0, x1, y1, 6, 16, 2, psig); }   /* đang kéo nắng/mây: bản thô hơn nhiều cho mượt, dừng tay mới tính bản đẹp */   /* ô chưa dựng xong: tạm dùng bản nhanh */
        } else sk_view_cb(x0, y0, x1, y1, 1, 72, 6, psig);   /* xuất ảnh/video: dựng nét theo khung nhìn, có trôi theo thời gian */
    }
    double T2 = sk_now(); SKJ.next = 0; sk_run(sk_pix_worker);
    if (SKJ.st > 1) { SKJ.next = 0; sk_run(sk_vfill_worker); SKJ.next = 0; sk_run(sk_hfill_worker); }
    if (getenv("GK_SKYTIME")) fprintf(stderr, "[sky] noise %.0f ms, cloud+cube %.0f ms (cube %d/%d, buf=%d), pixels %.0f ms\n", (T1 - T0) * 1e3, (T2 - T1) * 1e3, CM.done, CM.total, SKJ.cb != NULL, (sk_now() - T2) * 1e3);
    { float hor[3]; if (k == 0 || k == 1) sk_lut(0.f, .3f, hor); else if (k == 2) { hor[0] = .007f; hor[1] = .0105f; hor[2] = .025f; } else { hor[0] = .8f; hor[1] = .85f; hor[2] = .93f; }
      float ex = k == 3 ? ((.08f + .92f * sk_sm(-8.f, 28.f, sc * 57.29578f))) : SKJ.expo; for (int c = 0; c < 3; c++) sk_fogc[c] = sk_gamma(sk_aces(hor[c] * ex * (k == 3 ? .8f : 1.f))) * 255.f; }
}

/* Bản đồ môi trường cho path tracer: cùng mô hình bầu trời với nền (LUT khí quyển ngày/hoàng hôn, đêm, u ám), chưa có mây.
 * Chuẩn hoá để độ sáng trung bình trên nửa cầu trên (theo cos) = 1: độ sáng tổng do thanh Ambient quyết định, bầu trời chỉ cho hướng và màu. */
static void pt_env_fill(float *o, int ew, int eh, float *sunc) {
    const int k = lt.sky & 3; float sc = lt.pit < -1.5f ? -1.5f : lt.pit > 1.5f ? 1.5f : lt.pit;
    if (k == 0 || k == 1) { if (!SKL.valid || SKL.sky != k || fabsf(SKL.se - sc) > .0006f) sk_build(k); }
    const float dayf = sk_sm(-8.f, 28.f, sc * 57.29578f), low = 1 - dayf, cv = lt.cloud;
    double ws = 0, ls = 0;
    for (int j = 0; j < eh; j++) {
        float th = (j + .5f) / eh * 3.14159265f, sy = cosf(th), sr = sinf(th);
        for (int i = 0; i < ew; i++) {
            float ph = ((i + .5f) / ew - .5f) * 6.2831853f, d[3] = {sr * cosf(ph), sy, sr * sinf(ph)}, hdr[3], rho = d[1];
            float cs = d[0] * Ld[0] + d[1] * Ld[1] + d[2] * Ld[2], q = (1 - cs) > 0 ? 1 - cs : 0, ang = sqrtf(2 * q), r = rho > 0 ? rho : 0;
            if (k == 3) {
                float base = (1 + 2 * r) / 3, glow = .9f * expf(-ang / .35f) * dayf * (1 - .5f * cv), I = (.08f + .92f * dayf) * 1.05f, lv = I * base * (1 + glow);
                hdr[0] = lv * (.82f + .1f * low); hdr[1] = lv * (.86f - .02f * low); hdr[2] = lv * (.95f - .12f * low);
            } else if (k == 2) {
                float w = powf(1 - r, 2.2f); hdr[0] = .0018f + (.0070f - .0018f) * w; hdr[1] = .0027f + (.0105f - .0027f) * w; hdr[2] = .0070f + (.0250f - .0070f) * w;
            } else sk_lut(r, cs, hdr);
            if (rho < 0) { float g = sk_sm(0, .1f, -rho); for (int c = 0; c < 3; c++) hdr[c] *= (1 - g) + g * .25f; }
            float *p = o + 3 * ((size_t)j * ew + i); p[0] = hdr[0]; p[1] = hdr[1]; p[2] = hdr[2];
            if (rho > 0) { float w = rho * sr, lm = .2126f * hdr[0] + .7152f * hdr[1] + .0722f * hdr[2]; ws += w; ls += w * lm; }
        }
    }
    /* quầng mặt trời (Mie) rất sáng: kẹp để không sinh hạt sáng, vì mặt trời đã được lấy mẫu trực tiếp riêng */
    float mean = ls > 0 && ws > 0 ? (float)(ls / ws) : 1.f, cap = 0;
    { double l2 = 0, w2 = 0; for (int j = 0; j < eh; j++) { float rho = cosf((j + .5f) / eh * 3.14159265f), sr = sinf((j + .5f) / eh * 3.14159265f); if (rho <= 0) continue;
          for (int i = 0; i < ew; i++) { const float *p = o + 3 * ((size_t)j * ew + i); float lm = .2126f * p[0] + .7152f * p[1] + .0722f * p[2]; if (lm > 3 * mean) lm = 3 * mean; l2 += rho * sr * lm; w2 += rho * sr; } }
      if (w2 > 0 && l2 > 0) mean = (float)(l2 / w2); cap = 3 * mean; }
    for (int n = 0; n < ew * eh; n++) { float *p = o + 3 * (size_t)n, lm = .2126f * p[0] + .7152f * p[1] + .0722f * p[2]; float s = lm > cap && lm > 0 ? cap / lm : 1.f; for (int c = 0; c < 3; c++) p[c] = p[c] * s / mean; }
    /* màu nắng: hoàng hôn ngả cam theo độ suy giảm khí quyển, ban ngày chỉ hơi ấm, đêm xanh lạnh */
    sunc[0] = 1.f; sunc[1] = .95f; sunc[2] = .85f;
    if (k == 0 || k == 1) { float mx = SKL.sunT[0] > SKL.sunT[1] ? SKL.sunT[0] : SKL.sunT[1]; if (SKL.sunT[2] > mx) mx = SKL.sunT[2]; mx += 1e-6f; float a = k == 1 ? .85f : .35f; for (int c = 0; c < 3; c++) sunc[c] = sunc[c] * (1 - a) + sk_cl(SKL.sunT[c] / mx) * a; }
    else if (k == 2) { sunc[0] = .62f; sunc[1] = .72f; sunc[2] = 1.f; }
    else { sunc[0] = .92f; sunc[1] = .94f; sunc[2] = 1.f; }
}
