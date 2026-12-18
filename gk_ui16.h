/* gk_ui16.h - giao dien 0.16.0: thanh cong cu trong khung nhin (Edit Mode, che do hien thi, camera, chia khung),
 * tab Modifiers (Subdivision / Mirror / Array / Armature) va tab Graph (duong cong keyframe).
 * Chen vao gk_editor.c truoc tip_text() (can ui_btn, field_lbl, hit_btn, txt, fbrr...). */

static int gr_grp, gr_drag = -1, gr_dch, gr_moved, gr_x0, gr_x1, gr_y0, gr_y1; static float gr_vmin, gr_vmax;
/* 0.17.0: bang easing (tab Graph, ben phai) */
static int gr_sel = -1, gr_hd, gr_px0, gr_px1, gr_sqx, gr_sqy, gr_sqs, gr_pk = -1;
static int gr_cur_key(void) {   /* key chu cua doan dang chinh: key da chon, hoac key gan nhat truoc dau phat */
    int o = sc.sel; if (o < 0) return -1; if (gr_sel >= 0 && gr_sel < sc.nk && sc.k[gr_sel].obj == o) return gr_sel;
    int best = -1; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == o && sc.k[k].t <= ptime + .5f / fpsv && (best < 0 || sc.k[k].t > sc.k[best].t)) best = k; return best;
}
static int gr_has_next(int k) { for (int q = 0; q < sc.nk; q++) if (sc.k[q].obj == sc.k[k].obj && sc.k[q].t > sc.k[k].t + 1e-6f) return 1; return 0; }
static int ip_eff(const Key *K) { return K->ip > 0 && K->ip < NIP ? K->ip : (interp_smooth ? 3 : 1); }
static const char *SHD_N[3] = {"Wireframe", "Solid", "Material"}, *SPL_N[4] = {"Top", "Front", "Right", "Camera"};
static void shade_set(int s) { g_shade = s; vp_force = 1; G.view_sig = 0; set_msg("SHADING: %s", SHD_N[g_shade]); }
static int act16(int id) {   /* tra ve 1 neu id thuoc ve 0.16.0 */
    Obj *o = sc.sel >= 0 && sc.sel < sc.n ? &sc.o[sc.sel] : NULL; int meshy = o && o->shape != SH_EMPTY && o->shape != SH_LIGHT && o->shape != SH_CAMERA && o->shape != SH_BONE;
    switch (id) {
        case B_EDIT: if (g_edit_obj >= 0) { em_exit(); set_msg("OBJECT MODE"); } else em_enter(); return 1;
        case B_EM0: case B_EM1: case B_EM2: em_mode = id - B_EM0; return 1;
        case B_EGRAB: case B_ESCL: case B_EROT: if (g_edit_obj >= 0) em_begin(id == B_EGRAB ? EO_GRAB : id == B_ESCL ? EO_SCALE : EO_ROT, mx, my); return 1;
        case B_EEXT: case B_EINS: case B_EBEV: if (g_edit_obj >= 0) { em_begin(id == B_EEXT ? EO_EXTRUDE : id == B_EINS ? EO_INSET : EO_BEVEL, mx, my); if (em_op) em_apply(mx, my); } return 1;
        case B_EDEL: if (g_edit_obj >= 0) em_delete(); return 1;
        case B_SHADE: shade_set((g_shade + 1) % 3); return 1;
        case B_CAMV: camview_toggle(); return 1;
        case B_SPLIT: if (mode2d) set_msg("SPLIT VIEW NEEDS 3D"); else { g_split ^= 1; vp_force = 1; set_msg(g_split ? "SPLIT VIEW: %s (RIGHT PANE IS VIEW-ONLY)" : "SPLIT VIEW OFF", SPL_N[g_splitv]); } return 1;
        case B_SPLV: g_splitv = (g_splitv + 1) % 4; vp_force = 1; set_msg("RIGHT PANE: %s", SPL_N[g_splitv]); return 1;
        case B_CONE: case B_TORUS: { int k = add_prim_obj(id - B_CONE); set_msg(k < 0 ? "CANNOT ADD" : "ADDED %s", k < 0 ? "" : sc.o[k].name); return 1; }
        case B_SUBM: case B_SUBP: if (meshy) { sc_push(); o->sub += id == B_SUBP ? 1 : -1; if (o->sub < 0) o->sub = 0; if (o->sub > 3) o->sub = 3; } return 1;
        case B_MIRX: case B_MIRY: case B_MIRZ: if (meshy) { sc_push(); o->mir ^= 1 << (id - B_MIRX); } return 1;
        case B_ARRM: case B_ARRP: if (meshy) { sc_push(); if (o->arr < 2 && id == B_ARRP) { o->arr = 2; if (fabsf(o->aoff[0]) + fabsf(o->aoff[1]) + fabsf(o->aoff[2]) < 1e-4f) o->aoff[0] = 1.2f; } else o->arr += id == B_ARRP ? 1 : -1; if (o->arr < 2) o->arr = 0; if (o->arr > 32) o->arr = 32; } return 1;
        case B_MAPPLY: if (meshy) { if (!bake_mods(sc.sel)) set_msg("NO MODIFIER TO APPLY"); else set_msg("MODIFIERS APPLIED"); } return 1;
        case B_ADDBONE: { int par = sc.sel; int k = add_obj(SH_BONE); if (k < 0) set_msg("MAX OBJECTS"); else { if (par >= 0 && sc.o[par].shape == SH_BONE) { sc.o[k].parent = par; sc.o[k].p[1] = sc.o[par].range; } set_msg("ADDED %s", sc.o[k].name); } return 1; }
        case B_BIND: if (meshy) { world_all(); sc_push(); int n = skin_bind(sc.sel); set_msg(n ? "BOUND TO %d BONES (POSE THE BONES, THEN KEY THEM)" : "ADD BONES FIRST (ADD > BONE)", n); dvalid[sc.sel] = 0; } return 1;
        case B_UNBIND: if (meshy && o->bind) { sc_push(); skin_unbind(sc.sel); set_msg("UNBOUND"); } return 1;
        case B_SKY: lt.sky = (lt.sky + 1) & 3; if (lt.sky == 1 && lt.pit > .25f) lt.pit = .07f; else if (lt.sky == 0 && lt.pit < .2f) lt.pit = .85f; else if (lt.sky == 2 && lt.pit < .15f) lt.pit = .55f; vp_force = 1; G.view_sig = 0; set_msg("SKY: %s", SKYN[lt.sky]); return 1;
        case B_GRPX1: case B_GRPX2: lt.cloud += id == B_GRPX2 ? .15f : -.15f; if (lt.cloud < .01f) lt.cloud = 0; if (lt.cloud > 1) lt.cloud = 1; vp_force = 1; G.view_sig = 0; set_msg("CLOUDS: %d%%", (int)(lt.cloud * 100 + .5f)); return 1;
        case B_SUNV: lt.nosun ^= 1; vp_force = 1; return 1;
        default:
            if (id >= B_IP0 && id <= B_IPX) { int k = gr_cur_key(); if (k >= 0 && gr_has_next(k)) { sc_push(); Key *K = &sc.k[k]; K->ip = id - B_IP0; if (K->ip == 9 && K->c[0] == 0 && K->c[1] == 0 && K->c[2] == 0 && K->c[3] == 0) { K->c[0] = .25f; K->c[1] = .1f; K->c[2] = .25f; K->c[3] = 1; } anim_apply(); set_msg("EASING: %s", IPN[K->ip]); } else set_msg("SELECT A KEY THAT HAS A NEXT KEY"); return 1; }
            if (id >= B_GRP && id < B_GRP + 3) { gr_grp = id - B_GRP; return 1; } return 0;
    }
}

/* ---- thanh cong cu trong khung nhin ---- */
static void vp_hud(void) {
    int y = TOP + 8 * S, h = 12 * S, x1 = W - RB - 58 * S; char b[96];
    if (g_split && !mode2d) { int mid = (LB + W - RB) / 2; fbrect(mid, TOP, S, VB - TOP, 0xff2a303c); }

    const char *shl = SHD_N[g_shade]; int w;
    w = text_w(shl, S) + 12 * S; x1 -= w; ui_btn(B_SHADE, x1, y, w, h, shl, g_shade != SHD_MAT); x1 -= 2 * S;
    w = text_w("Camera", S) + 12 * S; x1 -= w; ui_btn(B_CAMV, x1, y, w, h, "Camera", g_camview >= 0); x1 -= 2 * S;
    if (g_split) { w = text_w(SPL_N[g_splitv], S) + 12 * S; x1 -= w; ui_btn(B_SPLV, x1, y, w, h, SPL_N[g_splitv], 0); x1 -= 2 * S; }
    w = text_w("Split", S) + 12 * S; x1 -= w; ui_btn(B_SPLIT, x1, y, w, h, "Split", g_split); x1 -= 2 * S;
    const char *el = g_edit_obj >= 0 ? "Object" : "Edit"; w = text_w(el, S) + 12 * S; x1 -= w; ui_btn(B_EDIT, x1, y, w, h, el, g_edit_obj >= 0);
    if (g_camview >= 0 && g_camview < sc.n) { snprintf(b, sizeof b, "Camera view: %.30s", sc.o[g_camview].name); int cw = text_w(b, S) + 14 * S; fbrr_a((LB + W - RB - cw) / 2, TOP + 8 * S, cw, 12 * S, 6 * S, 0xff000000, .55f); txt((LB + W - RB - cw) / 2 + 7 * S, TOP + 8 * S + 2 * S + S / 2, b, 0xffffd54f); }
    if (g_edit_obj < 0) return;
    int x = LB + 8 * S; y = TOP + 22 * S; static const char *MN3[3] = {"Vert", "Edge", "Face"};
    for (int i = 0; i < 3; i++) { w = text_w(MN3[i], S) + 10 * S; ui_btn(B_EM0 + i, x, y, w, h, MN3[i], em_mode == i); x += w + S; } x += 4 * S;
    static const struct { int id; const char *l; } T[] = {{B_EGRAB, "Grab"}, {B_ESCL, "Scale"}, {B_EROT, "Rotate"}, {B_EEXT, "Extrude"}, {B_EINS, "Inset"}, {B_EBEV, "Bevel"}, {B_EDEL, "Delete"}};
    for (unsigned k = 0; k < sizeof T / sizeof *T; k++) { w = text_w(T[k].l, S) + 10 * S; if (x + w > W - RB - 8 * S) { x = LB + 8 * S; y += h + 2 * S; } ui_btn(T[k].id, x, y, w, h, T[k].l, 0); x += w + S; }
    int ns = em_count(), nf = em_face_count();
    if (em_op) { static const char *ON[] = {"", "Grab", "Scale", "Rotate", "Extrude", "Inset", "Bevel"}; snprintf(b, sizeof b, "%s%s%s   click / Enter: confirm   Esc / right click: cancel", ON[em_op], em_axis >= 0 && em_axis < 3 ? "  axis " : "", em_axis == 0 ? "X" : em_axis == 1 ? "Y" : em_axis == 2 ? "Z" : ""); }
    else snprintf(b, sizeof b, "Edit mode  %s   selected %d verts / %d faces   %d verts  %d tris   1 2 3 mode  G S R  E I B  X  A  Tab", MN3[em_mode], ns, nf, MNV[em_m], MNT[em_m]);
    char t[200]; clip_text(t, sizeof t, b, W - RB - LB - 20 * S); int cw = text_w(t, S) + 14 * S; fbrr_a(LB + 8 * S, VB - 20 * S, cw, 12 * S, 6 * S, 0xff000000, .6f); txt(LB + 15 * S, VB - 20 * S + 2 * S + S / 2, t, em_op ? 0xffffd54f : 0xffdfe5f0);
}

/* ---- tab Modifiers ---- */
static void mods_tab(int by) {
    int x = 10 * S, y = by + 2 * S, h = 12 * S; char b[64]; Obj *o = sc.sel >= 0 && sc.sel < sc.n ? &sc.o[sc.sel] : NULL;
    if (!o || o->shape == SH_EMPTY || o->shape == SH_LIGHT || o->shape == SH_CAMERA || o->shape == SH_BONE) { txt(x, y + 3 * S, "Select a mesh object (Cube, Sphere, Cone, Torus, imported mesh...). Modifier order: Skin > Mirror > Array > Subdivision.", C_DIM); y += 14 * S; ui_btn(B_ADDBONE, x, y, 70 * S, h, "Add Bone", 0); return; }
    txt(x, y + (h - 7 * S) / 2, "Subdivision", C_TXT); x += 62 * S; ui_btn(B_SUBM, x, y, 12 * S, h, "-", 0); snprintf(b, sizeof b, "%d", o->sub); txt(x + 17 * S, y + (h - 7 * S) / 2, b, o->sub ? C_ACC : C_DIM); ui_btn(B_SUBP, x + 26 * S, y, 12 * S, h, "+", 0); x += 52 * S;
    txt(x, y + (h - 7 * S) / 2, "Mirror", C_TXT); x += 36 * S; static const char *AX[3] = {"X", "Y", "Z"}; for (int i = 0; i < 3; i++) { ui_btn(B_MIRX + i, x, y, 16 * S, h, AX[i], (o->mir >> i) & 1); x += 18 * S; } x += 12 * S;
    txt(x, y + (h - 7 * S) / 2, "Array", C_TXT); x += 30 * S; ui_btn(B_ARRM, x, y, 12 * S, h, "-", 0); snprintf(b, sizeof b, "%d", o->arr > 1 ? o->arr : 1); txt(x + 16 * S, y + (h - 7 * S) / 2, b, o->arr > 1 ? C_ACC : C_DIM); ui_btn(B_ARRP, x + 28 * S, y, 12 * S, h, "+", 0); x += 46 * S;
    { int fw = 52 * S; static const char *FL[3] = {"X", "Y", "Z"}; for (int i = 0; i < 3; i++) { field_lbl(14 + i, x, y, fw, h, FL[i]); x += fw + 2 * S; } }
    x = 10 * S; y += h + 5 * S;
    ui_btn(B_MAPPLY, x, y, 96 * S, h, "Apply modifiers", 0); x += 100 * S;
    snprintf(b, sizeof b, "%s", dvalid[sc.sel] ? "Result shown in viewport (non-destructive)" : "No modifier active"); txt(x, y + (h - 7 * S) / 2, b, C_DIM);
    x = 10 * S; y += h + 5 * S;
    ui_btn(B_ADDBONE, x, y, 70 * S, h, "Add Bone", 0); x += 74 * S; ui_btn(B_BIND, x, y, 96 * S, h, "Bind to bones", o->bind > 0); x += 100 * S; ui_btn(B_UNBIND, x, y, 50 * S, h, "Unbind", 0); x += 58 * S;
    if (o->bind > 0 && o->bind <= MAXSK && SK[o->bind - 1].used) snprintf(b, sizeof b, "Skinned to %d bone(s): key the bones' rotation to deform this mesh", SK[o->bind - 1].nb); else snprintf(b, sizeof b, "Bones: Add > Bone, parent them in a chain, then Bind");
    txt(x, y + (h - 7 * S) / 2, b, C_DIM);
}

/* ---- tab Graph: duong cong keyframe cua doi tuong dang chon (Pos / Rot / Scale) ---- */
static void graph_range(int obj, float *lo, float *hi) {
    float mn = 1e9f, mx2 = -1e9f; for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj) for (int c = 0; c < 3; c++) { float v = sc.k[k].v[gr_grp * 3 + c]; if (v < mn) mn = v; if (v > mx2) mx2 = v; }
    for (int i = 0; i <= 64; i++) { float out[9]; if (anim_eval(obj, dur * i / 64.f, out)) for (int c = 0; c < 3; c++) { float v = out[gr_grp * 3 + c]; if (v < mn) mn = v; if (v > mx2) mx2 = v; } }
    if (mn > mx2) { mn = -1; mx2 = 1; } float pad = (mx2 - mn) * .12f + .05f; *lo = mn - pad; *hi = mx2 + pad;
}
static void graph_easing_panel(int px0, int y0, int px1, int y1) {
    char b[64]; gr_px0 = px0; gr_px1 = px1; fbrr(px0, y0, px1 - px0, y1 - y0, 3 * S, 0xff10131a);
    int k = gr_cur_key(); if (k < 0 || !gr_has_next(k)) { txt(px0 + 8 * S, y0 + 8 * S, "Easing: pick a key with a next key", C_DIM); return; }
    Key *K = &sc.k[k]; gr_pk = k; snprintf(b, sizeof b, "Easing after key at %.2fs: %s", K->t, IPN[K->ip]); { char t[96]; clip_text(t, sizeof t, b, px1 - px0 - 12 * S); txt(px0 + 6 * S, y0 + 4 * S, t, C_TXT); }
    int sq = y1 - y0 - 36 * S; if (sq > 96 * S) sq = 96 * S; if (sq < 40 * S) sq = 40 * S; int sx = px0 + 12 * S, sy = y0 + 18 * S; gr_sqx = sx; gr_sqy = sy; gr_sqs = sq;
    fbrr(sx, sy, sq, sq, 2 * S, 0xff0b0d11);
#define SQX(f) (sx + (int)((f) * sq))
#define SQY(v) (sy + sq - (int)(((v) + .25f) / 1.5f * sq))
    fbrect(sx, SQY(0.f), sq, 1, 0xff2a2f3a); fbrect(sx, SQY(1.f), sq, 1, 0xff2a2f3a); fbline(SQX(0.f), SQY(0.f), SQX(1.f), SQY(1.f), 1, 0xff2a2f3a);
    int eip = ip_eff(K), px = -1, py = 0;
    for (int i = 0; i <= 48; i++) { float f = i / 48.f, v = eip == 2 ? 0 : ease_f(eip, f, K->c); if (eip == 2 && i == 48) v = 1; int xx = SQX(f), yy = SQY(v); if (px >= 0) fbline(px, py, xx, yy, S > 1 ? 2 : 1, 0xffffd54f); px = xx; py = yy; }
    if (K->ip == 9) {
        int h1x = SQX(K->c[0]), h1y = SQY(K->c[1]), h2x = SQX(K->c[2]), h2y = SQY(K->c[3]);
        fbline(SQX(0.f), SQY(0.f), h1x, h1y, 1, 0xff8a93a6); fbline(SQX(1.f), SQY(1.f), h2x, h2y, 1, 0xff8a93a6);
        int r = 3 * S; fbrect(h1x - r, h1y - r, 2 * r + 1, 2 * r + 1, 0xff4cd45c); fbrect(h2x - r, h2y - r, 2 * r + 1, 2 * r + 1, 0xff4a8cf0);
    }
#undef SQX
#undef SQY
    int bx = sx + sq + 12 * S, bw = (px1 - 6 * S - bx - 4 * S) / 2, bh = 13 * S;
    for (int i = 0; i < NIP; i++) ui_btn(B_IP0 + i, bx + (i % 2) * (bw + 4 * S), y0 + 18 * S + (i / 2) * (bh + 2 * S), bw, bh, IPN[i], K->ip == i);
    if (K->ip == 9) txt(sx, sy + sq + 3 * S, "Drag the green / blue handles", C_DIM);
}
static void graph_tab(int by) {
    static const char *GN[3] = {"Position", "Rotation", "Scale"}; static const u32 AXC[3] = {0xffe5483f, 0xff4cd45c, 0xff4a8cf0}; char b[64];
    for (int g = 0; g < 3; g++) ui_btn(B_GRP + g, 8 * S, by + g * 15 * S, 56 * S, 13 * S, GN[g], gr_grp == g);
    const int GPW = 258 * S; gr_px0 = gr_px1 = 0; gr_sqs = 0; gr_pk = -1; int x0 = 92 * S, x1 = W - 16 * S - GPW - 8 * S, y0 = by, y1 = H - ST - 8 * S; gr_x0 = x0; gr_x1 = x1; gr_y0 = y0; gr_y1 = y1; gr_vmin = 0; gr_vmax = 1;
    fbrr(x0, y0, x1 - x0, y1 - y0, 3 * S, 0xff10131a); int obj = sc.sel;
    if (obj < 0 || !anim_has(obj)) { txt(x0 + 8 * S, y0 + 8 * S, "Select an object with keyframes (move it, then press K). Drag a point: value. Shift+drag: also time.", C_DIM); gr_vmin = 0; gr_vmax = 0; return; }
    float lo, hi; graph_range(obj, &lo, &hi); gr_vmin = lo; gr_vmax = hi; float span = hi - lo; if (span < 1e-6f) span = 1;
    for (int i = 0; i <= 4; i++) { int yy = y1 - (int)((float)i / 4 * (y1 - y0)); fbrect(x0, yy, x1 - x0, 1, i == 0 ? C_LINE : 0xff1a1e27); snprintf(b, sizeof b, "%.3g", lo + span * i / 4); fbtextf(x0 - text_w(b, S) - 4 * S, yy - 3 * S, b, S * 0.85f, C_DIM); }
    { int st = dur > 20 ? 5 : 1; for (int sec = 0; sec <= (int)dur; sec += st) { int xx = x0 + (int)(sec / dur * (x1 - x0)); fbrect(xx, y0, 1, y1 - y0, 0xff1a1e27); snprintf(b, sizeof b, "%ds", sec); fbtextf(xx + 2 * S, y1 - 9 * S, b, S * 0.85f, C_DIM); } }
    for (int c = 0; c < 3; c++) {
        int px = -1, py = 0; int N = (x1 - x0) / (2 * S); if (N < 8) N = 8;
        for (int i = 0; i <= N; i++) { float out[9]; if (!anim_eval(obj, dur * i / N, out)) break; int xx = x0 + (int)((float)i / N * (x1 - x0)), yy = y1 - (int)((out[gr_grp * 3 + c] - lo) / span * (y1 - y0)); if (yy < y0) yy = y0; if (yy > y1) yy = y1; if (px >= 0) fbline(px, py, xx, yy, S > 1 ? 2 : 1, AXC[c]); px = xx; py = yy; }
    }
    for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == obj) for (int c = 0; c < 3; c++) {
        int xx = x0 + (int)(sc.k[k].t / dur * (x1 - x0)), yy = y1 - (int)((sc.k[k].v[gr_grp * 3 + c] - lo) / span * (y1 - y0)); int cur = fabsf(sc.k[k].t - ptime) < .5f / fpsv, r = (cur ? 3 : 2) * S;
        fbrect(xx - r - 1, yy - r - 1, 2 * r + 3, 2 * r + 3, 0xff0b0d11); fbrect(xx - r, yy - r, 2 * r + 1, 2 * r + 1, cur ? 0xffffd54f : AXC[c]);
    }
    fbrect(x0 + (int)(ptime / dur * (x1 - x0)), y0, S, y1 - y0, 0xffff5252);
    graph_easing_panel(x1 + 8 * S, y0, W - 16 * S, y1);
    snprintf(b, sizeof b, "%s", sc.o[obj].name); { char t[64]; clip_text(t, sizeof t, b, 120 * S); fbrr_a(x0 + 6 * S, y0 + 4 * S, text_w(t, S) + 10 * S, 11 * S, 5 * S, 0xff000000, .5f); txt(x0 + 11 * S, y0 + 6 * S + S / 2, t, C_TXT); }
}
static int graph_hit(int x, int y, int *kk, int *cc) {
    if (btab != 6 || gr_x1 <= gr_x0 || sc.sel < 0 || !anim_has(sc.sel) || gr_vmax <= gr_vmin) return 0; float span = gr_vmax - gr_vmin; int best = 7 * S + 1; *kk = -1;
    for (int k = 0; k < sc.nk; k++) if (sc.k[k].obj == sc.sel) for (int c = 0; c < 3; c++) {
        int xx = gr_x0 + (int)(sc.k[k].t / dur * (gr_x1 - gr_x0)), yy = gr_y1 - (int)((sc.k[k].v[gr_grp * 3 + c] - gr_vmin) / span * (gr_y1 - gr_y0)); int d = abs(xx - x) + abs(yy - y); if (d < best) { best = d; *kk = k; *cc = c; }
    }
    return *kk >= 0;
}
static int graph_press(int x, int y) {
    if (btab == 6 && gr_px1 > gr_px0 && x >= gr_px0 && x < gr_px1 && y >= gr_y0 && y < gr_y1) {   /* bang easing: keo tay cam Bezier */
        if (gr_pk >= 0 && gr_pk < sc.nk && sc.k[gr_pk].ip == 9 && gr_sqs > 0) { Key *K = &sc.k[gr_pk];
            int h1x = gr_sqx + (int)(K->c[0] * gr_sqs), h1y = gr_sqy + gr_sqs - (int)((K->c[1] + .25f) / 1.5f * gr_sqs), h2x = gr_sqx + (int)(K->c[2] * gr_sqs), h2y = gr_sqy + gr_sqs - (int)((K->c[3] + .25f) / 1.5f * gr_sqs);
            int d1 = abs(x - h1x) + abs(y - h1y), d2 = abs(x - h2x) + abs(y - h2y), lim = 10 * S;
            if (d1 <= lim || d2 <= lim) { sc_push(); gr_sel = gr_pk; gr_hd = d1 <= d2 ? 1 : 2; gr_drag = -3; return 1; } }
        return 1;
    }
    if (btab != 6 || x < gr_x0 || x >= gr_x1 || y < gr_y0 || y >= gr_y1) return 0; int k, c;
    if (graph_hit(x, y, &k, &c)) { sc_push(); gr_sel = k; gr_drag = k; gr_dch = c; gr_moved = 0; ptime = sc.k[k].t; anim_apply(); return 1; }
    gr_drag = -2; ptime = qtime((x - gr_x0) / (float)(gr_x1 - gr_x0) * dur); anim_apply(); return 1;
}
static void graph_motion(int x, int y) {
    if (gr_drag == -3) {
        if (gr_pk < 0 || gr_pk >= sc.nk || gr_sqs <= 0) return; Key *K = &sc.k[gr_pk]; float f = (x - gr_sqx) / (float)gr_sqs, v = (gr_sqy + gr_sqs - y) / (float)gr_sqs * 1.5f - .25f;
        if (f < 0) f = 0; if (f > 1) f = 1; if (v < -.25f) v = -.25f; if (v > 1.25f) v = 1.25f; if (g_ctrl) { f = roundf(f / .05f) * .05f; v = roundf(v / .05f) * .05f; }
        if (gr_hd == 1) { K->c[0] = f; K->c[1] = v; } else { K->c[2] = f; K->c[3] = v; } anim_apply(); return;
    }
    if (gr_drag == -2) { ptime = qtime((x - gr_x0) / (float)(gr_x1 - gr_x0) * dur); anim_apply(); return; }
    if (gr_drag < 0 || gr_drag >= sc.nk || gr_vmax <= gr_vmin) return; Key *kk = &sc.k[gr_drag]; float span = gr_vmax - gr_vmin, v = gr_vmax - (y - gr_y0) / (float)(gr_y1 - gr_y0) * span;
    if (v < gr_vmin) v = gr_vmin; if (v > gr_vmax) v = gr_vmax; if (g_ctrl) v = roundf(v / .1f) * .1f; kk->v[gr_grp * 3 + gr_dch] = v; gr_moved = 1;
    if (g_shift) { float t = qtime((x - gr_x0) / (float)(gr_x1 - gr_x0) * dur), h = .5f / fpsv; int clash = 0; for (int q = 0; q < sc.nk; q++) if (q != gr_drag && sc.k[q].obj == kk->obj && fabsf(sc.k[q].t - t) < h) clash = 1; if (!clash) { kk->t = t; ptime = t; } }
    anim_apply();
}
