/* gk_plugin.h - phần HOST của hệ plugin (đưa vào gk_editor.c). ABI cho plugin nằm ở gk_plugin_api.h.
 *
 * - Nạp mọi thư viện .so trong: $GK_PLUGINS (ngăn cách bằng ':'), <thư mục chạy editor>/plugins, ./plugins,
 *   <thư mục dự án>/plugins, ~/.gkplugins.
 * - Run > Play (F5): sao lưu cảnh, chạy plugin mỗi khung hình, chuyển chuột/phím cho plugin.
 *   Stop (F5 / Esc): hoàn lại đúng cảnh trước lúc Play.
 */
#include <dlfcn.h>
#include "gk_plugin_api.h"

static int in_view(int x, int y);

#define MAXPLG 14
typedef struct { GKPlugin pl; void *h; char path[420], file[64]; int on; } PlgSlot;
static PlgSlot plg[MAXPLG]; static int nplg;
static int g_play, plg_grab, plg_mx, plg_my, plg_mbtn, plg_wm_dirty = 1; static double play_t;
static Scene *play_snap; static unsigned char plg_keys[256];

static void plg_log(const char *f, ...) { char b[96]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); set_msg("%s", b); }
static void plg_world(void) { if (plg_wm_dirty) { world_all(); plg_wm_dirty = 0; } }
static int plg_ok(int id) { return id >= 0 && id < sc.n; }

/* ---------------- hàm host cho plugin ---------------- */
static int h_obj_count(void) { return sc.n; }
static int h_obj_find(const char *n) { if (n) for (int i = 0; i < sc.n; i++) if (!strcmp(sc.o[i].name, n)) return i; return -1; }
static const char *h_obj_name(int id) { return plg_ok(id) ? sc.o[id].name : ""; }
static int h_obj_shape(int id) { return plg_ok(id) ? sc.o[id].shape : -1; }
static int h_obj_add(int shape, const char *name) {
    if (sc.n >= MAXO || shape < 0 || shape >= SH_N || shape == SH_MESH) return -1;
    if (mode2d && !(shape == SH_EMPTY || shape == SH_QUAD || shape == SH_CIRCLE || shape == SH_TRI)) return -1;
    int k = sc.n++; obj_init(&sc.o[k], name && name[0] ? name : SHN[shape], -1, shape, 0, 0, 0, 1, 1, 1, PAL[(k * 3 + 4) % 16]);
    if (mode2d) sc.o[k].p[2] = k * .01f;
    plg_wm_dirty = 1; return k;
}
static int h_obj_delete(int k) {   /* như del_obj nhưng không đụng tới undo */
    if (!plg_ok(k)) return 0;
    for (int i = k; i < sc.n - 1; i++) sc.o[i] = sc.o[i + 1];
    { int w = 0; for (int r = 0; r < sc.nk; r++) { Key kk = sc.k[r]; if (kk.obj == k) continue; if (kk.obj > k) kk.obj--; sc.k[w++] = kk; } sc.nk = w; }
    sc.n--; for (int i = 0; i < sc.n; i++) { int pr = sc.o[i].parent; if (pr == k) sc.o[i].parent = -1; else if (pr > k) sc.o[i].parent = pr - 1; }
    sc.sel = sc.n ? (sc.sel > k ? sc.sel - 1 : sc.sel >= sc.n ? sc.n - 1 : sc.sel) : -1; plg_wm_dirty = 1; return 1;
}
static int h_obj_parent(int id) { return plg_ok(id) ? sc.o[id].parent : -1; }
static int h_obj_set_parent(int id, int p) { if (!plg_ok(id) || p >= id || p < -1) return 0; sc.o[id].parent = p; plg_wm_dirty = 1; return 1; }
static void h_obj_get(int id, int what, float *o) {
    o[0] = o[1] = o[2] = 0; if (!plg_ok(id)) return;
    if (what == GK_WPOS) { plg_world(); o[0] = wm[id].m[3]; o[1] = wm[id].m[7]; o[2] = wm[id].m[11]; return; }
    memcpy(o, what == GK_ROT ? sc.o[id].r : what == GK_SCALE ? sc.o[id].s : sc.o[id].p, 12);
}
static void h_obj_set(int id, int what, const float *v) {
    if (!plg_ok(id) || what < 0 || what > GK_SCALE) return;
    memcpy(what == GK_ROT ? sc.o[id].r : what == GK_SCALE ? sc.o[id].s : sc.o[id].p, v, 12); plg_wm_dirty = 1;
}
static unsigned h_obj_color(int id) { return plg_ok(id) ? sc.o[id].col : 0; }
static void h_obj_set_color(int id, unsigned c) { if (plg_ok(id)) sc.o[id].col = c | 0xff000000u; }
static int h_obj_active(int id) { return plg_ok(id) ? sc.o[id].active : 0; }
static void h_obj_set_active(int id, int on) { if (plg_ok(id)) { sc.o[id].active = on != 0; plg_wm_dirty = 1; } }
static const float *plg_local_bb(int i, float *tmp) {   /* hộp bao cục bộ (có đệm cho vật phẳng / không có hình) */
    int mh = mesh_of(&sc.o[i]); const float *b;
    if (MNV[mh] > 0) { b = mesh_bb(mh); memcpy(tmp, b, 24); } else { tmp[0] = tmp[1] = tmp[2] = -.3f; tmp[3] = tmp[4] = tmp[5] = .3f; }
    for (int k = 0; k < 3; k++) if (tmp[3 + k] - tmp[k] < 0.02f) { float c = (tmp[k] + tmp[3 + k]) * .5f; tmp[k] = c - .01f; tmp[3 + k] = c + .01f; }
    return tmp;
}
static void h_obj_bounds(int id, float *mn, float *mx) {
    mn[0] = mn[1] = mn[2] = mx[0] = mx[1] = mx[2] = 0; if (!plg_ok(id)) return; plg_world();
    float t[6]; const float *b = plg_local_bb(id, t); mn[0] = mn[1] = mn[2] = 1e30f; mx[0] = mx[1] = mx[2] = -1e30f;
    for (int c = 0; c < 8; c++) { float p[3] = {c & 1 ? b[3] : b[0], c & 2 ? b[4] : b[1], c & 4 ? b[5] : b[2]}, w[3]; m4_pt(&wm[id], p, w); for (int k = 0; k < 3; k++) { if (w[k] < mn[k]) mn[k] = w[k]; if (w[k] > mx[k]) mx[k] = w[k]; } }
}
static int h_selected(void) { return sc.sel; }
static void h_select(int id) { if (id < 0 || plg_ok(id)) sc.sel = id; }
static int h_key_down(int k) { return k >= 0 && k < 256 && plg_keys[k]; }
static void h_mouse_pos(int *x, int *y, int *b) { if (x) *x = plg_mx; if (y) *y = plg_my; if (b) *b = plg_mbtn; }
static void h_ray(int x, int y, float *o, float *d) {
    if (mode2d) { o[0] = c2x + (x - cam.cx) / cam.ppu; o[1] = c2y - (y - cam.cy) / cam.ppu; o[2] = 100; d[0] = d[1] = 0; d[2] = -1; return; }
    float kx = (x - cam.cx) / cam.fpx, ky = (y - cam.cy) / cam.fpx;
    d[0] = cam.fx + cam.rx * kx - cam.ux * ky; d[1] = cam.fy + cam.ry * kx - cam.uy * ky; d[2] = cam.fz + cam.rz * kx - cam.uz * ky;
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-12f; for (int k = 0; k < 3; k++) d[k] /= l;
    o[0] = cam.ex; o[1] = cam.ey; o[2] = cam.ez;
}
static int h_ray_pick(const float *o, const float *d, unsigned skip, float *thit) {
    plg_world(); int best = -1; float bt = 1e30f;
    for (int i = 0; i < sc.n; i++) {
        if (!vis[i] || (skip & (1u << sc.o[i].shape))) continue;
        M4 inv = m4_inv_aff(&wm[i]); float lo[3], ld[3], z[3] = {0, 0, 0}, ld0[3]; m4_pt(&inv, o, lo); m4_pt(&inv, d, ld); m4_pt(&inv, z, ld0); for (int k = 0; k < 3; k++) ld[k] -= ld0[k];
        float t6[6]; const float *b = plg_local_bb(i, t6); float t0 = 0, t1 = 1e30f; int hit = 1;
        for (int k = 0; k < 3; k++) {
            if (fabsf(ld[k]) < 1e-9f) { if (lo[k] < b[k] || lo[k] > b[3 + k]) { hit = 0; break; } continue; }
            float a = (b[k] - lo[k]) / ld[k], c = (b[3 + k] - lo[k]) / ld[k]; if (a > c) { float tt = a; a = c; c = tt; }
            if (a > t0) t0 = a; if (c < t1) t1 = c; if (t0 > t1) { hit = 0; break; }
        }
        if (hit && t0 < bt) { bt = t0; best = i; }
    }
    if (thit) *thit = best >= 0 ? bt : 0; return best;
}
static int h_ray_plane(const float *o, const float *d, const float *p, const float *n, float *hit) {
    float dn = d[0] * n[0] + d[1] * n[1] + d[2] * n[2]; if (fabsf(dn) < 1e-7f) return 0;
    float t = ((p[0] - o[0]) * n[0] + (p[1] - o[1]) * n[1] + (p[2] - o[2]) * n[2]) / dn; if (t < 0) return 0;
    for (int k = 0; k < 3; k++) hit[k] = o[k] + d[k] * t; return 1;
}
static void h_viewport(int *o) { o[0] = vp[0]; o[1] = vp[1]; o[2] = vp[2]; o[3] = vp[3]; }
static void h_cam_get(float *y, float *p, float *d, float *t) { if (y) *y = t_yaw; if (p) *p = t_pit; if (d) *d = t_dist; if (t) { t[0] = t_tx; t[1] = t_ty; t[2] = t_tz; } }
static void h_cam_set(float y, float p, float d, const float *t) {
    float np = p > 1.5f ? 1.5f : p < -1.5f ? -1.5f : p; if (y != t_yaw || np != t_pit) orb_vy = orb_vp = 0;   /* chỉ dập quán tính khi plugin thật sự đổi góc nhìn */
    t_yaw = y; t_pit = np; t_dist = d < .5f ? .5f : d > 200 ? 200 : d; if (t) { t_tx = t[0]; t_ty = t[1]; t_tz = t[2]; } cam_commit();
}
static float h_play_time(void) { return (float)play_t; }
static int h_is_2d(void) { return mode2d; }
static const GKHost g_host = {sizeof(GKHost), GK_API_VERSION, GK_VERSION, plg_log, h_obj_count, h_obj_find, h_obj_name, h_obj_shape, h_obj_add, h_obj_delete, h_obj_parent, h_obj_set_parent,
    h_obj_get, h_obj_set, h_obj_color, h_obj_set_color, h_obj_active, h_obj_set_active, h_obj_bounds, h_selected, h_select, h_key_down, h_mouse_pos, h_ray, h_ray_pick, h_ray_plane, h_viewport,
    h_cam_get, h_cam_set, h_play_time, h_is_2d};

/* ---------------- nạp / gỡ plugin ---------------- */
static void plg_play(int on);
static void plg_unload_all(void) {
    if (g_play) plg_play(0);
    for (int i = 0; i < nplg; i++) { if (plg[i].pl.on_unload) plg[i].pl.on_unload(); if (plg[i].h) dlclose(plg[i].h); }
    memset(plg, 0, sizeof plg); nplg = 0;
}
static int plg_load_file(const char *path, const char *file) {
    if (nplg >= MAXPLG) return 0;
    for (int i = 0; i < nplg; i++) if (!strcmp(plg[i].file, file)) return 0;   /* trùng tên: cái đầu tiên thắng */
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL); if (!h) { fprintf(stderr, "[plugin] %s: %s\n", file, dlerror()); set_msg("PLUGIN FAILED: %.40s", file); return 0; }
    GKPluginEntry en = (GKPluginEntry)dlsym(h, GK_PLUGIN_ENTRY_SYMBOL);
    const GKPlugin *d = en ? en(&g_host) : NULL;
    if (!d || d->api_version != GK_API_VERSION) { fprintf(stderr, "[plugin] %s: thieu gk_plugin_entry hoac sai api_version\n", file); set_msg("PLUGIN REJECTED: %.40s", file); dlclose(h); return 0; }
    PlgSlot *s = &plg[nplg++]; memset(s, 0, sizeof *s); s->pl = *d; s->h = h; s->on = 1; snprintf(s->path, sizeof s->path, "%s", path); snprintf(s->file, sizeof s->file, "%.63s", file);
    if (!s->pl.name) s->pl.name = s->file;
    if (s->pl.on_load) s->pl.on_load(&g_host);
    return 1;
}
static int plg_load_dir(const char *dir) {
    DIR *d = opendir(dir); if (!d) return 0; struct dirent *e; char names[64][64]; int nn = 0, n = 0;
    while ((e = readdir(d)) && nn < 64) { size_t l = strlen(e->d_name); if (l > 3 && l < 64 && !strcmp(e->d_name + l - 3, ".so")) snprintf(names[nn++], 64, "%s", e->d_name); }
    closedir(d); qsort(names, nn, 64, (int (*)(const void *, const void *))strcmp);
    for (int i = 0; i < nn; i++) { char p[560]; snprintf(p, sizeof p, "%.400s/%s", dir, names[i]); n += plg_load_file(p, names[i]); }
    return n;
}
static int plg_load_all(void) {
    plg_unload_all(); char dirs[8][420]; int nd = 0;
    const char *ev = getenv("GK_PLUGINS");
    if (ev) { char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", ev); for (char *t = strtok(tmp, ":"); t && nd < 8; t = strtok(NULL, ":")) snprintf(dirs[nd++], 420, "%.419s", t); }
    { char ex[400]; ssize_t n = readlink("/proc/self/exe", ex, sizeof ex - 12); if (n > 0 && nd < 8) { ex[n] = 0; char *sl = strrchr(ex, '/'); if (sl) { *sl = 0; snprintf(dirs[nd++], 420, "%.400s/plugins", ex); } } }
    if (nd < 8) snprintf(dirs[nd++], 420, "./plugins");
    if (nd < 8) { char pd[440]; proj_dir(pd, sizeof pd); snprintf(dirs[nd++], 420, "%.400s/plugins", pd); }
    { const char *hm = getenv("HOME"); if (hm && nd < 8) snprintf(dirs[nd++], 420, "%.400s/.gkplugins", hm); }
    char seen[8][PATH_MAX]; int ns = 0, total = 0;
    for (int i = 0; i < nd; i++) { char rp[PATH_MAX]; if (!realpath(dirs[i], rp)) continue; int dup = 0; for (int j = 0; j < ns; j++) if (!strcmp(seen[j], rp)) dup = 1; if (dup) continue; snprintf(seen[ns++], PATH_MAX, "%s", rp); total += plg_load_dir(rp); }
    return total;
}
static int plg_count(void) { return nplg; }
static void plg_label(int i, char *b, int n) { snprintf(b, (size_t)n, "[%c] %.30s", plg[i].on ? 'x' : ' ', plg[i].pl.name); }

/* ---------------- chế độ Play ---------------- */
static void plg_play(int on) {
    if ((on != 0) == g_play) return;
    if (on) {
        if (g_edit_obj >= 0) { set_msg("EXIT EDIT MODE (TAB) BEFORE PLAY"); return; }
        play_snap = malloc(sizeof *play_snap); if (!play_snap) return; *play_snap = sc; sc.sel = -1;   /* ẩn gizmo; chọn lại sau khi Stop */
        g_play = 1; play_t = 0; plg_grab = 0; plg_mbtn = 0; memset(plg_keys, 0, sizeof plg_keys); fly_keys = 0; cam_drag = 0; giz_axis = -1; plg_wm_dirty = 1; plg_world();
        for (int i = 0; i < nplg; i++) if (plg[i].on && plg[i].pl.on_play) plg[i].pl.on_play();
        set_msg(nplg ? "PLAY: F5 / ESC TO STOP (SCENE RESTORES ON STOP)" : "PLAY: NO PLUGINS FOUND (RUN: make plugins)");
    } else {
        for (int i = 0; i < nplg; i++) if (plg[i].on && plg[i].pl.on_stop) plg[i].pl.on_stop();
        g_play = 0; if (play_snap) { sc = *play_snap; free(play_snap); play_snap = NULL; }
        memset(plg_keys, 0, sizeof plg_keys); plg_grab = 0; plg_mbtn = 0; plg_wm_dirty = 1; world_all(); plg_wm_dirty = 0; g_gen++; vp_force = 1; set_msg("STOPPED: SCENE RESTORED");
    }
}
static void plg_update(float dt) {
    if (!g_play) return; play_t += dt;
    for (int i = 0; i < nplg; i++) if (plg[i].on && plg[i].pl.on_update) plg[i].pl.on_update(dt);
    plg_wm_dirty = 1; plg_world();
}
/* phím: trả 1 nếu có plugin xử lý */
static int plg_key_event(int code, int down) {
    if (code <= 0 || code > 255) return 0;
    plg_keys[code] = (unsigned char)down; int used = 0;
    for (int i = 0; i < nplg; i++) if (plg[i].on && plg[i].pl.on_key && plg[i].pl.on_key(code, down)) used = 1;
    return used;
}
/* chuột: trả 1 nếu plugin đã xử lý (editor bỏ qua sự kiện) */
static int plg_mouse_event(int type, int x, int y, int button, float wheel, int shift, int ctrl) {
    if (!g_play) return 0;
    int inv = in_view(x, y); plg_mx = x; plg_my = y;
    if (type == GK_EV_DOWN) plg_mbtn |= button; else if (type == GK_EV_UP) plg_mbtn &= ~button;
    GKMouse m = {type, x, y, type == GK_EV_MOVE ? plg_mbtn : button, wheel, inv, shift, ctrl}; int used = 0;
    if (type == GK_EV_DOWN && !inv) return 0;   /* bấm ngoài khung nhìn: để editor (menu, bảng) xử lý */
    for (int i = 0; i < nplg; i++) if (plg[i].on && plg[i].pl.on_mouse && plg[i].pl.on_mouse(&m)) used = 1;
    if (type == GK_EV_DOWN) { if (used) plg_grab |= button; return used; }
    if (type == GK_EV_UP) { int g = (plg_grab & button) != 0; plg_grab &= ~button; return g || used; }
    if (type == GK_EV_MOVE) return plg_grab != 0;
    return used && inv;
}
/* Run/Plugin menu */
static int plg_act(int id) {
    if (id == B_RUNP) { plg_play(!g_play); return 1; }
    if (id == B_PLGRL) { int n = plg_load_all(); set_msg("RELOADED %d PLUGIN(S)", n); return 1; }
    if (id >= B_PLG0 && id < B_PLG0 + MAXPLG) { int i = id - B_PLG0; if (i < nplg) { if (g_play) set_msg("STOP PLAY BEFORE TOGGLING PLUGINS"); else { plg[i].on ^= 1; set_msg("%s: %s", plg[i].pl.name, plg[i].on ? "ON" : "OFF"); } } return 1; }
    return 0;
}
