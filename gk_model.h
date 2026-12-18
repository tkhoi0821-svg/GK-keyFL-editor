/* gk_model.h - mo hinh hoa kieu Blender (0.16.0): han dinh, extrude, inset, bevel, xoa,
 * Modifier (Subdivision / Mirror / Array), xuong + skin, primitive Cone / Torus.
 * Chen vao gk_editor.c ngay sau mesh_add(). Chi dung mang mesh (MVp/MTp/MUV/MTs), khong dung giao dien. */

static void ext_set_bin(const char *type, const void *data, size_t n); static void ext_del(const char *type); static const Chunk *ext_find(const char *type);
/* ---- bo dung mesh tam (MB): dinh, tam giac, UV tung goc (6 float / tam giac), o vat lieu tung tam giac ---- */
typedef struct { float *v; int *t; int nv, nt; float *uv; u8 *ts; } MB;
static void mb_free(MB *b) { free(b->v); free(b->t); free(b->uv); free(b->ts); memset(b, 0, sizeof *b); }
static MB mb_clone(const MB *s) {
    MB d = *s; d.v = malloc((size_t)(s->nv ? s->nv : 1) * 12); d.t = malloc((size_t)(s->nt ? s->nt : 1) * 12);
    d.uv = s->uv ? malloc((size_t)(s->nt ? s->nt : 1) * 24) : NULL; d.ts = s->ts ? malloc((size_t)(s->nt ? s->nt : 1)) : NULL;
    if (s->nv) memcpy(d.v, s->v, (size_t)s->nv * 12);
    if (s->nt) { memcpy(d.t, s->t, (size_t)s->nt * 12); if (s->uv) memcpy(d.uv, s->uv, (size_t)s->nt * 24); if (s->ts) memcpy(d.ts, s->ts, (size_t)s->nt); }
    return d;
}
static MB mb_of(int m) { MB b = {MVp[m], MTp[m], MNV[m], MNT[m], MUV[m], MTs[m]}; return mb_clone(&b); }
static void mesh_touch(int m) { MBBok[m] = 0; MVER[m]++; mesh_gen++; }
static void mb_install(int m, MB *b) {   /* nhan quyen so huu mang cua b vao thu vien mesh (chi m >= MESH0) */
    free(MVp[m]); free(MTp[m]); free(MUV[m]); free(MTs[m]);
    MVp[m] = b->v; MTp[m] = b->t; MUV[m] = b->uv; MTs[m] = b->ts; MNV[m] = b->nv; MNT[m] = b->nt; memset(b, 0, sizeof *b);
    mesh_normals(m); mesh_touch(m);
}

/* ---- bang bam (khoa 64 bit -> int) ---- */
typedef struct { unsigned long long *k; int *v; size_t cap; } HM;
static HM hm_new(size_t n) { HM h; size_t c = 16; while (c < n * 2 + 2) c <<= 1; h.cap = c; h.k = malloc(c * 8); h.v = malloc(c * 4); memset(h.k, 0xff, c * 8); return h; }
static void hm_free(HM *h) { free(h->k); free(h->v); }
static int *hm_at(HM *h, unsigned long long key, int *isnew) {   /* tra ve o gia tri; isnew = 1 neu vua them (gia tri 0) */
    size_t i = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 20) & (h->cap - 1);
    for (;;) {
        if (h->k[i] == key) { *isnew = 0; return &h->v[i]; }
        if (h->k[i] == ~0ull) { h->k[i] = key; h->v[i] = 0; *isnew = 1; return &h->v[i]; }
        i = (i + 1) & (h->cap - 1);
    }
}
#define EKEY(a, b) (((unsigned long long)((a) < (b) ? (a) : (b)) << 32) | (unsigned)((a) < (b) ? (b) : (a)))

/* ---- han dinh trung vi tri: wid[i] = chi so dinh duy nhat (0..nu-1) ---- */
static int *weld_ids(const float *v, int nv, int *nu) {
    int *wid = malloc((size_t)(nv ? nv : 1) * 4); size_t cap = 16; while (cap < (size_t)nv * 2 + 2) cap <<= 1;
    int *tab = malloc(cap * 4); memset(tab, 0xff, cap * 4); int n = 0;
    for (int i = 0; i < nv; i++) {
        long long q[3]; for (int k = 0; k < 3; k++) q[k] = llrintf(v[3 * i + k] * 10000.f);
        unsigned long long h = (unsigned long long)q[0] * 73856093ull ^ (unsigned long long)q[1] * 19349663ull ^ (unsigned long long)q[2] * 83492791ull;
        size_t s = (size_t)((h * 0x9E3779B97F4A7C15ull) >> 28) & (cap - 1);
        for (;;) {
            int j = tab[s];
            if (j < 0) { tab[s] = i; wid[i] = n++; break; }
            if (llrintf(v[3 * j] * 10000.f) == q[0] && llrintf(v[3 * j + 1] * 10000.f) == q[1] && llrintf(v[3 * j + 2] * 10000.f) == q[2]) { wid[i] = wid[j]; break; }
            s = (s + 1) & (cap - 1);
        }
    }
    free(tab); *nu = n; return wid;
}
static int mb_weld(MB *b) {   /* gop dinh trung vi tri, bo tam giac suy bien; UV / o vat lieu giu theo tung tam giac */
    int nu; int *wid = weld_ids(b->v, b->nv, &nu); int merged = b->nv - nu;
    float *nvv = malloc((size_t)(nu ? nu : 1) * 12); u8 *seen = calloc((size_t)(nu ? nu : 1), 1);
    for (int i = 0; i < b->nv; i++) if (!seen[wid[i]]) { seen[wid[i]] = 1; memcpy(nvv + 3 * wid[i], b->v + 3 * i, 12); }
    int w = 0;
    for (int t = 0; t < b->nt; t++) {
        int a = wid[b->t[3 * t]], c1 = wid[b->t[3 * t + 1]], c2 = wid[b->t[3 * t + 2]]; if (a == c1 || c1 == c2 || a == c2) continue;
        b->t[3 * w] = a; b->t[3 * w + 1] = c1; b->t[3 * w + 2] = c2;
        if (b->uv && w != t) memcpy(b->uv + 6 * w, b->uv + 6 * t, 24);
        if (b->ts) b->ts[w] = b->ts[t];
        w++;
    }
    free(b->v); b->v = nvv; b->nv = nu; b->nt = w; free(wid); free(seen); return merged;
}
static void mb_compact(MB *b, u8 **sel) {   /* bo dinh khong con dung; neu co sel thi gom theo */
    int nv = b->nv; int *map = calloc((size_t)nv + 1, 4);
    for (int i = 0; i < 3 * b->nt; i++) map[b->t[i]] = 1;
    int n = 0;
    for (int i = 0; i < nv; i++) {
        if (map[i]) { map[i] = n; if (n != i) { memcpy(b->v + 3 * n, b->v + 3 * i, 12); if (sel && *sel) (*sel)[n] = (*sel)[i]; } n++; } else map[i] = -1;
    }
    for (int i = 0; i < 3 * b->nt; i++) b->t[i] = map[b->t[i]];
    b->nv = n; if (sel && *sel) *sel = realloc(*sel, (size_t)(n ? n : 1)); free(map);
}
static float mb_volume(const MB *b) {   /* the tich co dau (> 0: mat huong ra ngoai theo chieu quay nguoc kim dong ho) */
    double V = 0; for (int t = 0; t < b->nt; t++) { const float *a = b->v + 3 * b->t[3 * t], *c = b->v + 3 * b->t[3 * t + 1], *d = b->v + 3 * b->t[3 * t + 2];
        V += a[0] * (c[1] * d[2] - c[2] * d[1]) - a[1] * (c[0] * d[2] - c[2] * d[0]) + a[2] * (c[0] * d[1] - c[1] * d[0]); }
    return (float)(V / 6);
}
static void mb_flip(MB *b) {   /* dao chieu tat ca tam giac (doi dinh 1 va 2, doi goc UV tuong ung) */
    for (int t = 0; t < b->nt; t++) { int x = b->t[3 * t + 1]; b->t[3 * t + 1] = b->t[3 * t + 2]; b->t[3 * t + 2] = x;
        if (b->uv) { float *u = b->uv + 6 * t; float a = u[2], c = u[3]; u[2] = u[4]; u[3] = u[5]; u[4] = a; u[5] = c; } }
}

/* ---- Subdivision (kieu Loop tren luoi tam giac; han dinh theo vi tri nen khong nut o duong may UV) ---- */
static int mb_subdiv(MB *b) {
    int nt = b->nt; if (nt < 1 || (long long)nt * 4 > 900000) return 0;
    int nu; int *wid = weld_ids(b->v, b->nv, &nu);
    int *c = malloc((size_t)nt * 12); for (int i = 0; i < 3 * nt; i++) c[i] = wid[b->t[i]];
    float *P = calloc((size_t)nu * 3 + 3, 4); u8 *seen = calloc((size_t)nu + 1, 1);
    for (int i = 0; i < b->nv; i++) if (!seen[wid[i]]) { seen[wid[i]] = 1; memcpy(P + 3 * wid[i], b->v + 3 * i, 12); }
    HM eh = hm_new((size_t)nt * 3); int *te = malloc((size_t)nt * 12), cap = nt * 3, ne = 0;
    int *ea = malloc((size_t)cap * 4), *eb = malloc((size_t)cap * 4), *eo = malloc((size_t)cap * 8), *ec = calloc((size_t)cap, 4);
    for (int t = 0; t < nt; t++) {
        int *q = c + 3 * t; if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) { te[3 * t] = -1; continue; }
        for (int k = 0; k < 3; k++) {
            int a = q[k], bb = q[(k + 1) % 3], o = q[(k + 2) % 3], isnew; int *e = hm_at(&eh, EKEY(a, bb), &isnew);
            if (isnew) { *e = ne; ea[ne] = a; eb[ne] = bb; eo[2 * ne] = o; eo[2 * ne + 1] = -1; ne++; }
            else if (ec[*e] == 1) eo[2 * (*e) + 1] = o;
            ec[*e]++; te[3 * t + k] = *e;
        }
    }
    float *S = calloc((size_t)nu * 3 + 3, 4), *Bs = calloc((size_t)nu * 3 + 3, 4); int *val = calloc((size_t)nu + 1, 4), *bc = calloc((size_t)nu + 1, 4);
    for (int e = 0; e < ne; e++) {
        int a = ea[e], bb = eb[e]; val[a]++; val[bb]++;
        for (int k = 0; k < 3; k++) { S[3 * a + k] += P[3 * bb + k]; S[3 * bb + k] += P[3 * a + k]; }
        if (ec[e] != 2) { bc[a]++; bc[bb]++; for (int k = 0; k < 3; k++) { Bs[3 * a + k] += P[3 * bb + k]; Bs[3 * bb + k] += P[3 * a + k]; } }
    }
    float *NV = malloc(((size_t)nu + ne) * 12 + 12);
    for (int u = 0; u < nu; u++) for (int k = 0; k < 3; k++) {
        float p = P[3 * u + k];
        if (bc[u] == 0 && val[u] >= 3) { int n = val[u]; float be = n == 3 ? 0.1875f : 3.f / (8.f * n); NV[3 * u + k] = (1 - n * be) * p + be * S[3 * u + k]; }
        else if (bc[u] == 2) NV[3 * u + k] = .75f * p + .125f * Bs[3 * u + k];
        else NV[3 * u + k] = p;
    }
    for (int e = 0; e < ne; e++) for (int k = 0; k < 3; k++) {
        float pa = P[3 * ea[e] + k], pb = P[3 * eb[e] + k];
        NV[3 * (nu + e) + k] = (ec[e] == 2 && eo[2 * e + 1] >= 0) ? .375f * (pa + pb) + .125f * (P[3 * eo[2 * e] + k] + P[3 * eo[2 * e + 1] + k]) : .5f * (pa + pb);
    }
    int *nT = malloc((size_t)nt * 4 * 12); float *nUV = b->uv ? malloc((size_t)nt * 4 * 24) : NULL; u8 *nTs = b->ts ? malloc((size_t)nt * 4) : NULL; int w = 0;
    static const int IU[4][3] = {{0, 3, 5}, {3, 1, 4}, {5, 4, 2}, {3, 4, 5}};
    for (int t = 0; t < nt; t++) {
        if (te[3 * t] < 0) continue;
        int C0 = c[3 * t], C1 = c[3 * t + 1], C2 = c[3 * t + 2], M0 = nu + te[3 * t], M1 = nu + te[3 * t + 1], M2 = nu + te[3 * t + 2];
        int q[4][3] = {{C0, M0, M2}, {M0, C1, M1}, {M2, M1, C2}, {M0, M1, M2}};
        float U[6][2] = {{0}}; if (b->uv) { const float *u = b->uv + 6 * t; for (int k = 0; k < 3; k++) { U[k][0] = u[2 * k]; U[k][1] = u[2 * k + 1]; }
            for (int k = 0; k < 2; k++) { U[3][k] = (U[0][k] + U[1][k]) * .5f; U[4][k] = (U[1][k] + U[2][k]) * .5f; U[5][k] = (U[2][k] + U[0][k]) * .5f; } }
        for (int s = 0; s < 4; s++) {
            memcpy(nT + 3 * w, q[s], 12);
            if (nUV) for (int k = 0; k < 3; k++) { nUV[6 * w + 2 * k] = U[IU[s][k]][0]; nUV[6 * w + 2 * k + 1] = U[IU[s][k]][1]; }
            if (nTs) nTs[w] = b->ts[t];
            w++;
        }
    }
    free(b->v); free(b->t); free(b->uv); free(b->ts);
    b->v = NV; b->nv = nu + ne; b->t = nT; b->nt = w; b->uv = nUV; b->ts = nTs;
    free(wid); free(c); free(P); free(seen); hm_free(&eh); free(te); free(ea); free(eb); free(eo); free(ec); free(S); free(Bs); free(val); free(bc);
    return 1;
}

/* ---- Mirror (qua mat phang truc ax cua toa do cuc bo; dinh nam tren mat phang duoc dung chung) ---- */
static int mb_mirror(MB *b, int ax) {
    int nv = b->nv, nt = b->nt; if (nt < 1 || (long long)nt * 2 > 900000) return 0;
    int *mp = malloc((size_t)nv * 4 + 4), extra = 0;
    for (int i = 0; i < nv; i++) mp[i] = fabsf(b->v[3 * i + ax]) < 1e-5f ? i : nv + extra++;
    float *vv = realloc(b->v, ((size_t)nv + extra) * 12 + 12);
    for (int i = 0; i < nv; i++) if (mp[i] != i) { memcpy(vv + 3 * mp[i], vv + 3 * i, 12); vv[3 * mp[i] + ax] = -vv[3 * mp[i] + ax]; }
    int *tt = realloc(b->t, (size_t)nt * 24);
    for (int t = 0; t < nt; t++) { tt[3 * (nt + t)] = mp[tt[3 * t]]; tt[3 * (nt + t) + 1] = mp[tt[3 * t + 2]]; tt[3 * (nt + t) + 2] = mp[tt[3 * t + 1]]; }
    if (b->uv) { b->uv = realloc(b->uv, (size_t)nt * 48); for (int t = 0; t < nt; t++) { const float *u = b->uv + 6 * t; float *d = b->uv + 6 * (nt + t); d[0] = u[0]; d[1] = u[1]; d[2] = u[4]; d[3] = u[5]; d[4] = u[2]; d[5] = u[3]; } }
    if (b->ts) { b->ts = realloc(b->ts, (size_t)nt * 2); memcpy(b->ts + nt, b->ts, (size_t)nt); }
    b->v = vv; b->t = tt; b->nv = nv + extra; b->nt = nt * 2; free(mp); return 1;
}

/* ---- Array (n ban sao, moi ban cach nhau off theo toa do cuc bo) ---- */
static int mb_array(MB *b, int n, const float *off) {
    int nv = b->nv, nt = b->nt; while (n >= 2 && ((long long)nt * n > 900000 || (long long)nv * n > 1500000)) n--; if (n < 2 || nt < 1) return 0;
    float *vv = realloc(b->v, (size_t)nv * n * 12); int *tt = realloc(b->t, (size_t)nt * n * 12);
    for (int k = 1; k < n; k++) {
        for (int i = 0; i < nv; i++) for (int j = 0; j < 3; j++) vv[3 * (k * nv + i) + j] = vv[3 * i + j] + off[j] * k;
        for (int i = 0; i < 3 * nt; i++) tt[3 * k * nt + i] = tt[i] + k * nv;
    }
    if (b->uv) { b->uv = realloc(b->uv, (size_t)nt * n * 24); for (int k = 1; k < n; k++) memcpy(b->uv + 6 * k * nt, b->uv, (size_t)nt * 24); }
    if (b->ts) { b->ts = realloc(b->ts, (size_t)nt * n); for (int k = 1; k < n; k++) memcpy(b->ts + k * nt, b->ts, (size_t)nt); }
    b->v = vv; b->t = tt; b->nv = nv * n; b->nt = nt * n; return 1;
}

/* ---- Edit Mode: extrude / inset mat chon (mat chon = tam giac co ca 3 dinh duoc chon; mesh da han dinh) ----
 * dist: doc phap tuyen (extrude); inset: 0..1 keo cac dinh moi ve tam vung chon. *psel duoc thay bang vung chon moi. */
static int mb_extrude(MB *b, u8 **psel, float dist, float inset) {
    u8 *sel = *psel; int nv = b->nv, nt = b->nt;
    u8 *ft = calloc((size_t)nt + 1, 1); int nf = 0;
    for (int t = 0; t < nt; t++) { int *q = b->t + 3 * t; if (sel[q[0]] && sel[q[1]] && sel[q[2]]) { ft[t] = 1; nf++; } }
    if (!nf) { free(ft); return 0; }
    float *vn = calloc((size_t)nv * 3 + 3, 4), cen[3] = {0, 0, 0}; u8 *used = calloc((size_t)nv + 1, 1); int nused = 0;
    for (int t = 0; t < nt; t++) if (ft[t]) {
        const float *a = b->v + 3 * b->t[3 * t], *c1 = b->v + 3 * b->t[3 * t + 1], *c2 = b->v + 3 * b->t[3 * t + 2];
        float ux = c1[0] - a[0], uy = c1[1] - a[1], uz = c1[2] - a[2], wx = c2[0] - a[0], wy = c2[1] - a[1], wz = c2[2] - a[2];
        float n[3] = {uy * wz - uz * wy, uz * wx - ux * wz, ux * wy - uy * wx};
        for (int k = 0; k < 3; k++) { int v = b->t[3 * t + k]; for (int j = 0; j < 3; j++) vn[3 * v + j] += n[j]; if (!used[v]) { used[v] = 1; nused++; for (int j = 0; j < 3; j++) cen[j] += b->v[3 * v + j]; } }
    }
    for (int j = 0; j < 3; j++) cen[j] /= nused;
    HM eh = hm_new((size_t)nf * 3);
    for (int t = 0; t < nt; t++) if (ft[t]) for (int k = 0; k < 3; k++) { int a = b->t[3 * t + k], c1 = b->t[3 * t + (k + 1) % 3], isnew; int *e = hm_at(&eh, EKEY(a, c1), &isnew); (*e)++; }
    int *nm = malloc((size_t)nv * 4 + 4), j = 0; float *vv = realloc(b->v, ((size_t)nv + nused) * 12 + 12);
    for (int v = 0; v < nv; v++) {
        if (!used[v]) { nm[v] = -1; continue; }
        float *n = vn + 3 * v, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l > 1e-12f) { n[0] /= l; n[1] /= l; n[2] /= l; } else n[0] = n[1] = n[2] = 0;
        nm[v] = nv + j++; float *d = vv + 3 * nm[v];
        for (int k = 0; k < 3; k++) { float p = vv[3 * v + k] + n[k] * dist; d[k] = p + (cen[k] - p) * inset; }
    }
    int nb = 0; for (int t = 0; t < nt; t++) if (ft[t]) for (int k = 0; k < 3; k++) { int isnew; int *e = hm_at(&eh, EKEY(b->t[3 * t + k], b->t[3 * t + (k + 1) % 3]), &isnew); if (*e == 1) nb++; }
    int *tt = realloc(b->t, ((size_t)nt + 2 * nb) * 12 + 12); float *uv = b->uv ? realloc(b->uv, ((size_t)nt + 2 * nb) * 24 + 24) : NULL; u8 *ts = b->ts ? realloc(b->ts, (size_t)nt + 2 * nb + 1) : NULL; int w = nt;
    for (int t = 0; t < nt; t++) if (ft[t]) for (int k = 0; k < 3; k++) {
        int a = tt[3 * t + k], c1 = tt[3 * t + (k + 1) % 3], isnew; int *e = hm_at(&eh, EKEY(a, c1), &isnew);
        if (*e != 1) continue;
        int q[2][3] = {{a, c1, nm[c1]}, {a, nm[c1], nm[a]}};
        for (int s = 0; s < 2; s++) { memcpy(tt + 3 * w, q[s], 12); if (uv) memset(uv + 6 * w, 0, 24); if (ts) ts[w] = b->ts[t]; w++; }
    }
    for (int t = 0; t < nt; t++) if (ft[t]) for (int k = 0; k < 3; k++) tt[3 * t + k] = nm[tt[3 * t + k]];
    u8 *ns = calloc((size_t)(nv + nused) + 1, 1); for (int v = 0; v < nv; v++) if (nm[v] >= 0) ns[nm[v]] = 1;
    b->v = vv; b->t = tt; b->uv = uv; b->ts = ts; b->nv = nv + nused; b->nt = w; free(sel); *psel = ns;
    hm_free(&eh); free(ft); free(vn); free(used); free(nm); return 1;
}
/* ---- xoa: any = 1 -> bo moi tam giac cham dinh duoc chon; any = 0 -> chi tam giac co du 3 dinh duoc chon ---- */
static int mb_delete(MB *b, u8 **psel, int any) {
    u8 *sel = *psel; int w = 0, del = 0;
    for (int t = 0; t < b->nt; t++) {
        int *q = b->t + 3 * t, s = sel[q[0]] + sel[q[1]] + sel[q[2]]; int kill = any ? s > 0 : s == 3;
        if (kill) { del++; continue; }
        if (w != t) { memcpy(b->t + 3 * w, q, 12); if (b->uv) memcpy(b->uv + 6 * w, b->uv + 6 * t, 24); if (b->ts) b->ts[w] = b->ts[t]; } w++;
    }
    if (w == 0) return 0; b->nt = w; memset(sel, 0, (size_t)b->nv); mb_compact(b, psel); return del;
}
/* ---- bevel dinh (vat goc): cat moi canh ke dinh tai khoang width, bit lai bang mot da giac. Dinh khong co quat khep kin hoac ke
 * nhau thi bo qua. Tra ve so dinh da bevel; *psel = vong dinh moi. ---- */
static int mb_bevel(MB *b, u8 **psel, float width) {
    u8 *sel = *psel; int nv = b->nv, nt = b->nt;
    int *st = calloc((size_t)nv + 2, 4), *tl = malloc((size_t)nt * 12 + 4);
    for (int i = 0; i < 3 * nt; i++) st[b->t[i] + 1]++;
    for (int i = 0; i < nv; i++) st[i + 1] += st[i];
    int *pos = malloc(((size_t)nv + 1) * 4); memcpy(pos, st, ((size_t)nv + 1) * 4);
    for (int t = 0; t < nt; t++) for (int k = 0; k < 3; k++) tl[pos[b->t[3 * t + k]]++] = t;
    u8 *proc = calloc((size_t)nv + 1, 1); int nproc = 0;
    typedef struct { int v, n; int ring[32]; int nr; } Fan; Fan *fans = malloc(sizeof(Fan) * (size_t)(nv > 0 ? nv : 1)); int nfans = 0;
    for (int v = 0; v < nv; v++) {
        if (!sel[v]) continue; int k = st[v + 1] - st[v]; if (k < 3 || k > 32) continue;
        int fa[32], fb[32], ft_[32], ok = 1;
        for (int i = 0; i < k; i++) { int t = tl[st[v] + i]; int *q = b->t + 3 * t, r = q[0] == v ? 0 : q[1] == v ? 1 : 2; ft_[i] = t; fa[i] = q[(r + 1) % 3]; fb[i] = q[(r + 2) % 3]; }
        int order[32], used_[32] = {0}, cur = 0; order[0] = 0; used_[0] = 1;
        for (int s = 1; s < k && ok; s++) { int nx = -1; for (int i = 0; i < k; i++) if (!used_[i] && fa[i] == fb[cur]) { if (nx >= 0) ok = 0; nx = i; } if (nx < 0) ok = 0; else { order[s] = nx; used_[nx] = 1; cur = nx; } }
        if (!ok || fb[cur] != fa[order[0]]) continue;
        Fan *F = &fans[nfans]; F->v = v; F->n = k; F->nr = k; for (int s = 0; s < k; s++) F->ring[s] = ft_[order[s]];   /* chi so tam giac theo thu tu quanh dinh */
        nfans++;
    }
    /* chon tham lam: bo quat co dinh vong la dinh da duoc bevel (khong the bevel hai dinh ke nhau trong mot lan) */
    u8 *kept = calloc((size_t)nv + 1, 1); int nf2 = 0;
    for (int f = 0; f < nfans; f++) {
        int v = fans[f].v, bad = 0;
        for (int s = 0; s < fans[f].nr && !bad; s++) { int *q = b->t + 3 * fans[f].ring[s]; for (int c = 0; c < 3; c++) if (q[c] != v && kept[q[c]]) bad = 1; }
        if (!bad) { kept[v] = 1; fans[nf2++] = fans[f]; }
    }
    nfans = nf2; free(kept);
    for (int f = 0; f < nfans; f++) proc[fans[f].v] = 1;
    int maxnew = 0; for (int f = 0; f < nfans; f++) maxnew += fans[f].n;
    float *vv = realloc(b->v, ((size_t)nv + maxnew) * 12 + 12); int nvn = nv;
    int *tt = malloc(((size_t)nt + (size_t)maxnew * 3 + 8) * 12); float *uv = b->uv ? malloc(((size_t)nt + (size_t)maxnew * 3 + 8) * 24) : NULL; u8 *ts = b->ts ? malloc((size_t)nt + (size_t)maxnew * 3 + 8) : NULL; int w = 0;
    for (int t = 0; t < nt; t++) { int *q = b->t + 3 * t; if (proc[q[0]] || proc[q[1]] || proc[q[2]]) continue; memcpy(tt + 3 * w, q, 12); if (uv) memcpy(uv + 6 * w, b->uv + 6 * t, 24); if (ts) ts[w] = b->ts[t]; w++; }
    u8 *ns = calloc((size_t)nv + maxnew + 1, 1);
    for (int f = 0; f < nfans; f++) {
        int v = fans[f].v, k = fans[f].n, nidx[32]; float tfr[32];
        for (int s = 0; s < k; s++) {   /* dinh vong s: dinh 'a' cua tam giac thu s trong quat */
            int t = fans[f].ring[s]; int *q = b->t + 3 * t, r = q[0] == v ? 0 : q[1] == v ? 1 : 2, a = q[(r + 1) % 3];
            float d[3] = {vv[3 * a] - vv[3 * v], vv[3 * a + 1] - vv[3 * v + 1], vv[3 * a + 2] - vv[3 * v + 2]}, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float tf = l > 1e-9f ? width / l : 0; if (tf > .45f) tf = .45f; if (tf < 0) tf = 0; tfr[s] = tf;
            nidx[s] = nvn++; for (int j = 0; j < 3; j++) vv[3 * nidx[s] + j] = vv[3 * v + j] + d[j] * tf; ns[nidx[s]] = 1;
        }
        for (int s = 0; s < k; s++) {   /* tam giac thu s = (v, a_s, a_{s+1}); a_{s+1} la dinh vong cua tam giac ke tiep */
            int t = fans[f].ring[s], s2 = (s + 1) % k; int *q = b->t + 3 * t, r = q[0] == v ? 0 : q[1] == v ? 1 : 2, a = q[(r + 1) % 3], c1 = q[(r + 2) % 3];
            int tri[2][3] = {{nidx[s], a, c1}, {nidx[s], c1, nidx[s2]}};
            float U[3][2] = {{0}}; if (uv) { const float *u = b->uv + 6 * t; for (int c = 0; c < 3; c++) { U[c][0] = u[2 * ((r + c) % 3)]; U[c][1] = u[2 * ((r + c) % 3) + 1]; } }
            float un[2] = {U[0][0] + (U[1][0] - U[0][0]) * tfr[s], U[0][1] + (U[1][1] - U[0][1]) * tfr[s]}, un2[2] = {U[0][0] + (U[2][0] - U[0][0]) * tfr[s2], U[0][1] + (U[2][1] - U[0][1]) * tfr[s2]};
            float uu[2][3][2] = {{{un[0], un[1]}, {U[1][0], U[1][1]}, {U[2][0], U[2][1]}}, {{un[0], un[1]}, {U[2][0], U[2][1]}, {un2[0], un2[1]}}};
            for (int x = 0; x < 2; x++) { memcpy(tt + 3 * w, tri[x], 12); if (uv) memcpy(uv + 6 * w, uu[x], 24); if (ts) ts[w] = b->ts[t]; w++; }
        }
        for (int s = 1; s + 1 < k; s++) { int cap[3] = {nidx[0], nidx[s], nidx[s + 1]}; memcpy(tt + 3 * w, cap, 12); if (uv) { for (int c = 0; c < 3; c++) { uv[6 * w + 2 * c] = b->uv[6 * fans[f].ring[0]]; uv[6 * w + 2 * c + 1] = b->uv[6 * fans[f].ring[0] + 1]; } } if (ts) ts[w] = b->ts[fans[f].ring[0]]; w++; }
        nproc++;
    }
    free(b->t); free(b->uv); free(b->ts); b->v = vv; b->t = tt; b->uv = uv; b->ts = ts; b->nv = nvn; b->nt = w;
    free(*psel); *psel = ns; mb_compact(b, psel);
    free(st); free(tl); free(pos); free(proc); free(fans); return nproc;
}

/* ---- primitive moi dang mesh: Cone, Torus ---- */
static MB prim_build(int kind) {   /* 0 Cone, 1 Torus; mat huong ra ngoai */
    MB b = {0}; int *t; float *v;
    if (kind == 0) {
        int n = 24; v = malloc((size_t)(n + 2) * 12); t = malloc((size_t)n * 2 * 12);
        for (int k = 0; k < n; k++) { float an = 6.2831853f * k / n; v[3 * k] = .5f * cosf(an); v[3 * k + 1] = -.5f; v[3 * k + 2] = .5f * sinf(an); }
        v[3 * n] = 0; v[3 * n + 1] = .5f; v[3 * n + 2] = 0; v[3 * (n + 1)] = 0; v[3 * (n + 1) + 1] = -.5f; v[3 * (n + 1) + 2] = 0;
        for (int k = 0; k < n; k++) { int k2 = (k + 1) % n; int s[3] = {k2, k, n}, c[3] = {n + 1, k, k2}; memcpy(t + 6 * k, s, 12); memcpy(t + 6 * k + 3, c, 12); }
        b.nv = n + 2; b.nt = n * 2;
    } else {
        int nu = 24, nvv = 12; float R = .36f, r = .14f; v = malloc((size_t)nu * nvv * 12); t = malloc((size_t)nu * nvv * 2 * 12);
        for (int i = 0; i < nu; i++) for (int j = 0; j < nvv; j++) { float u = 6.2831853f * i / nu, w = 6.2831853f * j / nvv, rr = R + r * cosf(w); float *p = v + 3 * (i * nvv + j); p[0] = rr * cosf(u); p[1] = r * sinf(w); p[2] = rr * sinf(u); }
        int w = 0; for (int i = 0; i < nu; i++) for (int j = 0; j < nvv; j++) { int i2 = (i + 1) % nu, j2 = (j + 1) % nvv, a = i * nvv + j, c = i2 * nvv + j, d = i2 * nvv + j2, e = i * nvv + j2; int q[2][3] = {{a, c, d}, {a, d, e}}; memcpy(t + 3 * w, q[0], 12); memcpy(t + 3 * w + 3, q[1], 12); w += 2; }
        b.nv = nu * nvv; b.nt = w;
    }
    b.v = v; b.t = t; if (mb_volume(&b) < 0) mb_flip(&b); return b;
}
static void obj_to_mesh_fix(MB *b, int shape) {   /* primitive dung san co chieu quay khong nhat quan: dua ve huong ra ngoai */
    if (shape == SH_PLANE) { mb_flip(b); return; }
    if (mb_volume(b) < 0) mb_flip(b);
}
static int convert_obj_to_mesh(int oi) {   /* Cube/Sphere/Plane/Cylinder -> Mesh co the sua; tra ve chi so mesh hoac -1 */
    Obj *o = &sc.o[oi]; if (o->shape == SH_MESH) return o->mesh; if (o->shape < SH_CUBE || o->shape > SH_CYL || mode2d) return -1;
    if (!mesh_ready) mesh_init();
    MB b = mb_of(o->shape); mb_weld(&b); obj_to_mesh_fix(&b, o->shape); if (b.nt < 1) { mb_free(&b); return -1; }
    if (nmesh >= MAXMESH) { mb_free(&b); return -1; }
    int idx = mesh_add(SHN[o->shape], b.v, b.nv, b.t, b.nt); b.v = NULL; b.t = NULL; mb_free(&b);
    if (idx < 0) return -1; o->shape = SH_MESH; o->mesh = idx; return idx;
}
static int add_prim_obj(int kind) {   /* them Cone / Torus nhu mot Mesh moi */
    if (mode2d || sc.n >= MAXO || nmesh >= MAXMESH) return -1; if (!mesh_ready) mesh_init();
    sc_push(); MB b = prim_build(kind); int idx = mesh_add(kind == 0 ? "Cone" : "Torus", b.v, b.nv, b.t, b.nt); b.v = NULL; b.t = NULL; mb_free(&b); if (idx < 0) return -1;
    char nm[32]; int same = 0; const char *base = kind == 0 ? "Cone" : "Torus"; for (int i = 0; i < sc.n; i++) if (!strncmp(sc.o[i].name, base, strlen(base))) same++;
    if (same) snprintf(nm, sizeof nm, "%s %d", base, same + 1); else snprintf(nm, sizeof nm, "%s", base);
    obj_init(&sc.o[sc.n], nm, -1, SH_MESH, 0, .5f, 0, 1, 1, 1, PAL[(sc.n * 3 + 4) % 16]); sc.o[sc.n].mesh = idx; sc.sel = sc.n++; return sc.sel;
}

/* ---- ma tran affine: nghich dao ---- */
static M4 m4_inv_aff(const M4 *a) {
    const float *m = a->m; float a00 = m[0], a01 = m[1], a02 = m[2], a10 = m[4], a11 = m[5], a12 = m[6], a20 = m[8], a21 = m[9], a22 = m[10];
    float c00 = a11 * a22 - a12 * a21, c01 = a12 * a20 - a10 * a22, c02 = a10 * a21 - a11 * a20, det = a00 * c00 + a01 * c01 + a02 * c02; if (fabsf(det) < 1e-12f) return m4_id(); float id = 1.f / det;
    float r[9] = {c00 * id, (a02 * a21 - a01 * a22) * id, (a01 * a12 - a02 * a11) * id, c01 * id, (a00 * a22 - a02 * a20) * id, (a02 * a10 - a00 * a12) * id, c02 * id, (a01 * a20 - a00 * a21) * id, (a00 * a11 - a01 * a10) * id};
    M4 o = m4_id(); for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o.m[i * 4 + j] = r[i * 3 + j];
    float tx = m[3], ty = m[7], tz = m[11]; o.m[3] = -(r[0] * tx + r[1] * ty + r[2] * tz); o.m[7] = -(r[3] * tx + r[4] * ty + r[5] * tz); o.m[11] = -(r[6] * tx + r[7] * ty + r[8] * tz); return o;
}

/* ---- xuong + skin: SH_BONE la mot doan tu goc cuc bo den (0, do dai, 0); do dai = Obj.range ----
 * "Bind" tinh trong so tu khoang cach dinh -> doan xuong (toi da 4 xuong / dinh) va nho tu the nghi (nghich dao ma tran the gioi). */
#define MAXBN 32
#define MAXSK 16
typedef struct { int used, nb, nv; char bn[MAXBN][32]; float rinv[MAXBN][16]; u8 *wi; float *ww; } Skin;
static Skin SK[MAXSK];
static void skin_free(Skin *s) { free(s->wi); free(s->ww); memset(s, 0, sizeof *s); }
static void skins_clear(void) { for (int i = 0; i < MAXSK; i++) skin_free(&SK[i]); }
static void bone_ends(int bi, float *head, float *tail) {
    float len = sc.o[bi].range; if (len < .05f) len = .05f; float h[3] = {0, 0, 0}, t[3] = {0, len, 0}; m4_pt(&wm[bi], h, head); m4_pt(&wm[bi], t, tail);
}
static float seg_dist2(const float *p, const float *a, const float *b) {
    float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]}, l2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2], t = l2 > 1e-12f ? (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / l2 : 0;
    if (t < 0) t = 0; if (t > 1) t = 1; float d[3] = {p[0] - (a[0] + ab[0] * t), p[1] - (a[1] + ab[1] * t), p[2] - (a[2] + ab[2] * t)}; return d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
}
static int skin_bind(int oi) {   /* tra ve so xuong, 0 neu khong co xuong / khong co mesh */
    Obj *o = &sc.o[oi]; if (o->shape == SH_EMPTY || o->shape == SH_LIGHT || o->shape == SH_CAMERA || o->shape == SH_BONE) return 0;
    int base = o->shape == SH_MESH ? MESH0 + (o->mesh >= 0 && o->mesh < nmesh ? o->mesh : 0) : o->shape; if (MNV[base] < 1) return 0;
    int bones[MAXBN], nb = 0; for (int i = 0; i < sc.n && nb < MAXBN; i++) if (sc.o[i].shape == SH_BONE && vis[i]) bones[nb++] = i;
    if (!nb) return 0;
    int slot = o->bind > 0 && o->bind <= MAXSK ? o->bind - 1 : -1; if (slot < 0) for (int i = 0; i < MAXSK; i++) if (!SK[i].used) { slot = i; break; }
    if (slot < 0) return 0; Skin *s = &SK[slot]; skin_free(s); s->used = 1; s->nb = nb; s->nv = MNV[base];
    s->wi = malloc((size_t)s->nv * 4); s->ww = malloc((size_t)s->nv * 16);
    for (int k = 0; k < nb; k++) { snprintf(s->bn[k], 32, "%s", sc.o[bones[k]].name); M4 iv = m4_inv_aff(&wm[bones[k]]); memcpy(s->rinv[k], iv.m, 64); }
    float hd[MAXBN][3], tl[MAXBN][3]; for (int k = 0; k < nb; k++) bone_ends(bones[k], hd[k], tl[k]);
    for (int v = 0; v < s->nv; v++) {
        float pw[3]; m4_pt(&wm[oi], MVp[base] + 3 * v, pw); float bw[4] = {0, 0, 0, 0}; int bi[4] = {0, 0, 0, 0};
        for (int k = 0; k < nb; k++) {
            float d2 = seg_dist2(pw, hd[k], tl[k]), w = 1.f / ((d2 + 1e-3f) * (d2 + 1e-3f));
            for (int j = 0; j < 4; j++) if (w > bw[j]) { for (int q = 3; q > j; q--) { bw[q] = bw[q - 1]; bi[q] = bi[q - 1]; } bw[j] = w; bi[j] = k; break; }
        }
        float sum = bw[0] + bw[1] + bw[2] + bw[3]; for (int j = 0; j < 4; j++) { s->wi[4 * v + j] = (u8)bi[j]; s->ww[4 * v + j] = sum > 0 ? bw[j] / sum : (j == 0); }
    }
    o->bind = slot + 1; return nb;
}
static void skin_unbind(int oi) { Obj *o = &sc.o[oi]; if (o->bind > 0 && o->bind <= MAXSK) skin_free(&SK[o->bind - 1]); o->bind = 0; }
static void skin_apply(MB *b, int oi) {   /* bien dang dinh theo tu the hien tai cua xuong (toa do cuc bo cua oi) */
    Obj *o = &sc.o[oi]; if (o->bind < 1 || o->bind > MAXSK) return; Skin *s = &SK[o->bind - 1]; if (!s->used || s->nv != b->nv) return;
    M4 Mo = wm[oi], Mi = m4_inv_aff(&Mo), SM[MAXBN];
    for (int k = 0; k < s->nb; k++) {
        int bi = -1; for (int i = 0; i < sc.n; i++) if (sc.o[i].shape == SH_BONE && !strcmp(sc.o[i].name, s->bn[k])) { bi = i; break; }
        M4 R; memcpy(R.m, s->rinv[k], 64); M4 B = bi >= 0 ? m4_mul(wm[bi], R) : m4_id(); SM[k] = m4_mul(Mi, m4_mul(B, Mo));
    }
    for (int v = 0; v < b->nv; v++) {
        float acc[3] = {0, 0, 0}, p[3], q[3]; memcpy(p, b->v + 3 * v, 12);
        for (int j = 0; j < 4; j++) { float w = s->ww[4 * v + j]; if (w <= 0) continue; m4_pt(&SM[s->wi[4 * v + j]], p, q); acc[0] += w * q[0]; acc[1] += w * q[1]; acc[2] += w * q[2]; }
        memcpy(b->v + 3 * v, acc, 12);
    }
}
static void skins_to_ext(void) {   /* chunk SKN_: u32 so skin; moi skin: id u32, nb u32, nv u32, ten[nb][32], rinv float[nb*16], wi u8[nv*4], ww float[nv*4] */
    Buf o = {0}; u32 n = 0; for (int i = 0; i < MAXSK; i++) if (SK[i].used) n++;
    if (!n) { ext_del("SKN_"); return; }
    b32(&o, n);
    for (int i = 0; i < MAXSK; i++) if (SK[i].used) { Skin *s = &SK[i]; b32(&o, (u32)i); b32(&o, (u32)s->nb); b32(&o, (u32)s->nv); bput(&o, s->bn, (size_t)s->nb * 32); bput(&o, s->rinv, (size_t)s->nb * 64); bput(&o, s->wi, (size_t)s->nv * 4); bput(&o, s->ww, (size_t)s->nv * 16); }
    ext_set_bin("SKN_", o.p, o.n); free(o.p);
}
static void skins_from_ext(void) {
    skins_clear(); const Chunk *c = ext_find("SKN_"); if (!c || c->len < 4) return; const u8 *p = c->data; size_t n = c->len, at = 4; u32 cnt = r32(p);
    for (u32 q = 0; q < cnt && q < MAXSK; q++) {
        if (at + 12 > n) return; u32 id = r32(p + at), nb = r32(p + at + 4), nv = r32(p + at + 8); at += 12; if (id >= MAXSK || nb > MAXBN || nv > 4000000) return;
        size_t need = (size_t)nb * 32 + (size_t)nb * 64 + (size_t)nv * 4 + (size_t)nv * 16; if (at + need > n) return; Skin *s = &SK[id]; skin_free(s); s->used = 1; s->nb = (int)nb; s->nv = (int)nv;
        memcpy(s->bn, p + at, (size_t)nb * 32); at += (size_t)nb * 32; memcpy(s->rinv, p + at, (size_t)nb * 64); at += (size_t)nb * 64;
        s->wi = malloc((size_t)nv * 4 + 4); memcpy(s->wi, p + at, (size_t)nv * 4); at += (size_t)nv * 4; s->ww = malloc((size_t)nv * 16 + 4); memcpy(s->ww, p + at, (size_t)nv * 16); at += (size_t)nv * 16;
        for (int k = 0; k < s->nb; k++) s->bn[k][31] = 0;
    }
}

/* ---- Modifier: Skin -> Mirror -> Array -> Subdivision, ket qua la mesh dan xuat (DER0 + chi so doi tuong), cache theo chu ky ---- */
static int base_of(const Obj *o) { return o->shape == SH_MESH ? MESH0 + (o->mesh >= 0 && o->mesh < nmesh ? o->mesh : 0) : o->shape; }
static int mods_active(const Obj *o) { return o->sub > 0 || o->mir || o->arr > 1 || o->bind > 0; }
static unsigned long long hmix(unsigned long long h, const void *p, size_t n) { const u8 *q = p; for (size_t i = 0; i < n; i++) { h ^= q[i]; h *= 1099511628211ull; } return h; }
static void der_free(int i) { int d = DER0 + i; free(MVp[d]); free(MTp[d]); free(MCn[d]); free(MUV[d]); free(MTs[d]); MVp[d] = NULL; MTp[d] = NULL; MCn[d] = NULL; MUV[d] = NULL; MTs[d] = NULL; MNV[d] = MNT[d] = 0; MNS[d] = 0; MBBok[d] = 0; dvalid[i] = 0; }
static void mods_update(void) {
    for (int i = 0; i < sc.n; i++) {
        Obj *o = &sc.o[i]; int skip = o->shape == SH_EMPTY || o->shape == SH_LIGHT || o->shape == SH_CAMERA || o->shape == SH_BONE || mode2d || i == g_edit_obj || !mods_active(o);
        if (skip) { if (dvalid[i]) { der_free(i); mesh_gen++; } continue; }
        int base = base_of(o); if (MNT[base] < 1) { if (dvalid[i]) { der_free(i); mesh_gen++; } continue; }
        unsigned long long h = 1469598103934665603ull; h = hmix(h, &base, 4); h = hmix(h, &MVER[base], 4); h = hmix(h, &o->sub, 12); h = hmix(h, o->aoff, 12); h = hmix(h, &o->bind, 4);
        if (o->bind > 0 && o->bind <= MAXSK && SK[o->bind - 1].used) { Skin *s = &SK[o->bind - 1]; h = hmix(h, wm[i].m, 64); h = hmix(h, &s->nv, 4);
            for (int k = 0; k < s->nb; k++) for (int j = 0; j < sc.n; j++) if (sc.o[j].shape == SH_BONE && !strcmp(sc.o[j].name, s->bn[k])) { h = hmix(h, wm[j].m, 64); break; } }
        if (dvalid[i] && dsig[i] == h) continue;
        MB b = mb_of(base);
        if (o->bind > 0) skin_apply(&b, i);
        for (int ax = 0; ax < 3; ax++) if (o->mir & (1 << ax)) mb_mirror(&b, ax);
        if (o->arr > 1) mb_array(&b, o->arr, o->aoff);
        for (int l = 0; l < o->sub && l < 3; l++) if (!mb_subdiv(&b)) break;
        int d = DER0 + i; MNS[d] = MNS[base]; memcpy(MSL[d], MSL[base], sizeof MSL[d]);
        if (b.nt < 1) { mb_free(&b); der_free(i); continue; }
        mb_install(d, &b); dvalid[i] = 1; dsig[i] = h;
    }
}
static int bake_mods(int oi) {   /* "Apply": nuong mod thanh mesh that cua doi tuong */
    Obj *o = &sc.o[oi]; if (!dvalid[oi] || nmesh >= MAXMESH) return 0; int d = DER0 + oi; MB b = mb_of(d);
    char nm[32]; snprintf(nm, sizeof nm, "%.24s Baked", o->name); int idx = mesh_add(nm, b.v, b.nv, b.t, b.nt); if (idx < 0) { free(b.uv); free(b.ts); return 0; }
    int m = MESH0 + idx; MUV[m] = b.uv; MTs[m] = b.ts; MNS[m] = MNS[d]; memcpy(MSL[m], MSL[d], sizeof MSL[m]);
    sc_push(); if (o->bind > 0) skin_unbind(oi); o->shape = SH_MESH; o->mesh = idx; o->sub = 0; o->mir = 0; o->arr = 0; dvalid[oi] = 0; der_free(oi); mesh_touch(m); return 1;
}
