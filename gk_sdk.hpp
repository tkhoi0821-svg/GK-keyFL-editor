// gk_sdk.hpp - SDK C++ (header-only, C++17) để viết plugin cho GK KeyFL Editor.
//
//   #include "gk_sdk.hpp"
//   struct MyPlugin : gk::Plugin {
//       const char *name() const override { return "My plugin"; }
//       void onUpdate(float dt) override { gk::Object o = gk::find("Cube"); o.setPos(o.pos() + gk::Vec3{dt, 0, 0}); }
//   };
//   GK_PLUGIN(MyPlugin)
//
// Build:  g++ -std=c++17 -O2 -shared -fPIC -I.. my_plugin.cpp -o my_plugin.so   (hoặc `make plugins`)
#pragma once
#include "gk_plugin_api.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace gk {

inline const GKHost *H = nullptr;   // bảng hàm của editor (được gán trước onLoad)

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float k) const { return {x * k, y * k, z * k}; }
    Vec3 &operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
    float len() const { return std::sqrt(x * x + y * y + z * z); }
    float lenXZ() const { return std::sqrt(x * x + z * z); }
    Vec3 norm() const { float l = len(); return l > 1e-9f ? Vec3{x / l, y / l, z / l} : Vec3{}; }
    const float *data() const { return &x; }
};
inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float snap(float v, float step) { return step > 0 ? std::round(v / step) * step : v; }
constexpr float RAD2DEG = 57.29578f, DEG2RAD = 0.0174533f;

inline void log(const char *fmt, ...) {
    char b[160]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); H->log("%s", b);
}

// ---------- đối tượng (tham chiếu theo id; id đổi nếu xoá đối tượng đứng trước) ----------
struct Object {
    int id = -1;
    bool valid() const { return id >= 0 && id < H->obj_count(); }
    explicit operator bool() const { return valid(); }
    const char *name() const { return H->obj_name(id); }
    int shape() const { return H->obj_shape(id); }
    Vec3 get(int what) const { Vec3 v; H->obj_get(id, what, &v.x); return v; }
    void set(int what, Vec3 v) const { H->obj_set(id, what, &v.x); }
    Vec3 pos() const { return get(GK_POS); }
    Vec3 rot() const { return get(GK_ROT); }
    Vec3 scale() const { return get(GK_SCALE); }
    Vec3 worldPos() const { return get(GK_WPOS); }
    void setPos(Vec3 v) const { set(GK_POS, v); }
    void setRot(Vec3 v) const { set(GK_ROT, v); }
    void setScale(Vec3 v) const { set(GK_SCALE, v); }
    unsigned color() const { return H->obj_color(id); }
    void setColor(unsigned argb) const { H->obj_set_color(id, argb); }
    bool active() const { return H->obj_active(id) != 0; }
    void setActive(bool on) const { H->obj_set_active(id, on); }
    Object parent() const { return {H->obj_parent(id)}; }
    void setParent(Object p) const { H->obj_set_parent(id, p.id); }
    void bounds(Vec3 &mn, Vec3 &mx) const { H->obj_bounds(id, &mn.x, &mx.x); }
};
inline int count() { return H->obj_count(); }
inline Object find(const char *name) { return {H->obj_find(name)}; }
inline Object at(int i) { return {i}; }
inline Object add(int shape, const char *name) { return {H->obj_add(shape, name)}; }
inline Object selected() { return {H->selected()}; }

// ---------- nhập liệu / tia / camera ----------
inline bool keyDown(int key) { return H->key_down(key) != 0; }
struct Ray { Vec3 o, d; };
inline Ray screenRay(int x, int y) { Ray r; H->ray(x, y, &r.o.x, &r.d.x); return r; }
inline Object pick(const Ray &r, unsigned skipShapes = 0, float *t = nullptr) { float tt; int id = H->ray_pick(&r.o.x, &r.d.x, skipShapes, t ? t : &tt); return {id}; }
inline bool rayPlane(const Ray &r, Vec3 point, Vec3 normal, Vec3 &hit) { return H->ray_plane(&r.o.x, &r.d.x, &point.x, &normal.x, &hit.x) != 0; }
struct Cam { float yaw, pitch, dist; Vec3 target; };
inline Cam camera() { Cam c; H->cam_get(&c.yaw, &c.pitch, &c.dist, &c.target.x); return c; }
inline void setCamera(const Cam &c) { H->cam_set(c.yaw, c.pitch, c.dist, &c.target.x); }
inline float time() { return H->play_time(); }
inline bool is2D() { return H->is_2d() != 0; }

// ---------- lớp cơ sở của plugin ----------
class Plugin {
public:
    virtual ~Plugin() {}
    virtual const char *name() const = 0;
    virtual const char *version() const { return "1.0"; }
    virtual const char *author() const { return ""; }
    virtual const char *description() const { return ""; }
    virtual void onLoad() {}
    virtual void onUnload() {}
    virtual void onPlay() {}
    virtual void onStop() {}
    virtual void onUpdate(float /*dt*/) {}
    virtual bool onMouse(const GKMouse &) { return false; }
    virtual bool onKey(int /*key*/, bool /*down*/) { return false; }
};

namespace detail {
inline Plugin *inst = nullptr;
inline GKPlugin desc;
inline void load(const GKHost *) { inst->onLoad(); }
inline void unload() { inst->onUnload(); }
inline void play() { inst->onPlay(); }
inline void stop() { inst->onStop(); }
inline void update(float dt) { inst->onUpdate(dt); }
inline int mouse(const GKMouse *m) { return inst->onMouse(*m) ? 1 : 0; }
inline int key(int k, int d) { return inst->onKey(k, d != 0) ? 1 : 0; }
template <class T> const GKPlugin *entry(const GKHost *host) {
    if (!host || host->api_version != GK_API_VERSION) return nullptr;
    static T instance; inst = &instance; H = host;
    desc = GKPlugin{GK_API_VERSION, inst->name(), inst->version(), inst->author(), inst->description(), load, unload, play, stop, update, mouse, key};
    return &desc;
}
}  // namespace detail
}  // namespace gk

#define GK_PLUGIN(Class) \
    extern "C" __attribute__((visibility("default"))) const GKPlugin *gk_plugin_entry(const GKHost *host) { return gk::detail::entry<Class>(host); }
