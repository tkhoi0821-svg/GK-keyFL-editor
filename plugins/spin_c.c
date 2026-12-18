/* Spin (C thuần) - ví dụ plugin viết bằng C, không cần C++.
 * Quay quanh trục Y mọi đối tượng có tên bắt đầu bằng "Spin" khi Play.
 * Build: cc -shared -fPIC -O2 -I.. spin_c.c -o spin_c.so
 */
#include "gk_plugin_api.h"
#include <string.h>

static const GKHost *host;

static void on_load(const GKHost *h) { host = h; }
static void on_update(float dt) {
    for (int i = 0; i < host->obj_count(); i++) {
        if (strncmp(host->obj_name(i), "Spin", 4) != 0) continue;
        float r[3]; host->obj_get(i, GK_ROT, r); r[1] += 90.f * dt; if (r[1] > 360.f) r[1] -= 360.f; host->obj_set(i, GK_ROT, r);
    }
}
static const GKPlugin plugin = {GK_API_VERSION, "Spin (C example)", "1.0", "GrayKazu", "Rotates objects named Spin* (pure C plugin)",
                                on_load, 0, 0, 0, on_update, 0, 0};

const GKPlugin *gk_plugin_entry(const GKHost *h) { return h && h->api_version == GK_API_VERSION ? &plugin : 0; }
