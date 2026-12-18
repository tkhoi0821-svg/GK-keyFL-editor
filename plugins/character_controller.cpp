// Character Controller - điều khiển nhân vật bằng C++ (plugin cho GK KeyFL Editor)
//
//   W/A/S/D hoặc phím mũi tên  đi (theo hướng camera)      Shift  chạy
//   Space                      nhảy                         R      về chỗ xuất phát
//   Q / E                      xoay camera quanh nhân vật   (chuột phải kéo / lăn chuột: như editor)
//
// Nếu cảnh có đối tượng tên "Player" thì điều khiển nó; nếu không, plugin tự dựng một nhân vật
// khối (thân, đầu, tay, chân) và vung tay/chân khi đi. Có va chạm với các khối khác, đứng được
// lên trên khối thấp, rơi khi bước ra khỏi mép. Kéo-thả nhân vật bằng chuột (plugin Drag & Drop)
// cũng hoạt động: nhân vật tạm nhường điều khiển rồi rơi xuống từ chỗ được thả.
#include "gk_sdk.hpp"
#include <vector>
#include <string>

using namespace gk;

namespace {
const float kRadius = 0.30f, kHeight = 1.60f, kStep = 0.35f, kGravity = 22.f, kJump = 7.5f;
constexpr unsigned kSolidSkip = GK_SHAPE_BIT(GK_SH_PLANE) | GK_SHAPE_BIT(GK_SH_EMPTY) | GK_SHAPE_BIT(GK_SH_LIGHT) | GK_SHAPE_BIT(GK_SH_CAMERA) | GK_SHAPE_BIT(GK_SH_BONE);

float wrapDeg(float a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; }
}  // namespace

class CharacterController : public Plugin {
public:
    const char *name() const override { return "Character Controller"; }
    const char *version() const override { return "1.0"; }
    const char *author() const override { return "GrayKazu"; }
    const char *description() const override { return "WASD / Space / Shift character with collision and follow camera"; }

    void onPlay() override {
        active_ = false;
        if (is2D()) { log("Character Controller: 3D scenes only"); return; }
        root_ = find("Player").id;
        if (root_ < 0) buildHumanoid();
        if (root_ < 0) return;
        hipL_ = find("Player HipL").id; hipR_ = find("Player HipR").id; shL_ = find("Player ShoulderL").id; shR_ = find("Player ShoulderR").id;
        Object r = at(root_); Vec3 p = r.pos();
        spawn_ = p; last_ = p; yaw_ = r.rot().y; vel_ = {}; vy_ = 0; grounded_ = true; phase_ = 0; suspend_ = 0; active_ = true;
        log("Character Controller: WASD move, Shift run, Space jump, Q/E turn camera");
    }
    void onStop() override { active_ = false; root_ = -1; }

    bool onKey(int key, bool down) override {
        if (!active_) return false;
        if (down && key == ' ') jumpQueued_ = true;
        if (down && key == 'r') { respawn_ = true; return true; }
        return key == ' ' || key == 'w' || key == 'a' || key == 's' || key == 'd' || key == 'q' || key == 'e' || (key >= GK_KEY_LEFT && key <= GK_KEY_DOWN) || key == GK_KEY_SHIFT;
    }

    void onUpdate(float dt) override {
        if (!active_ || root_ < 0) return;
        Object me = at(root_);
        Vec3 pos = me.pos();
        if (respawn_) { respawn_ = false; pos = spawn_; vy_ = 0; vel_ = {}; me.setPos(pos); last_ = pos; }

        // Ai đó khác (vd. Drag & Drop) vừa dời nhân vật -> nhường điều khiển một lúc rồi rơi tiếp từ chỗ mới
        if ((pos - last_).len() > 1e-4f) { suspend_ = 0.35f; vy_ = 0; vel_ = {}; }
        if (suspend_ > 0) { suspend_ -= dt; last_ = pos; animate(dt, 0, true); follow(pos, dt); return; }

        // --- hướng nhập theo camera ---
        Cam cam = camera();
        Vec3 fwd{-std::sin(cam.yaw), 0, -std::cos(cam.yaw)}, right{std::cos(cam.yaw), 0, -std::sin(cam.yaw)};
        float ix = (keyDown('d') || keyDown(GK_KEY_RIGHT) ? 1.f : 0.f) - (keyDown('a') || keyDown(GK_KEY_LEFT) ? 1.f : 0.f);
        float iz = (keyDown('w') || keyDown(GK_KEY_UP) ? 1.f : 0.f) - (keyDown('s') || keyDown(GK_KEY_DOWN) ? 1.f : 0.f);
        Vec3 want = (right * ix + fwd * iz).norm();
        float speed = keyDown(GK_KEY_SHIFT) ? 6.0f : 3.2f;
        float k = 1.f - std::exp(-12.f * dt);   // làm mượt tăng/giảm tốc
        vel_.x = lerp(vel_.x, want.x * speed, k); vel_.z = lerp(vel_.z, want.z * speed, k);

        // --- di chuyển từng trục, chặn bởi các khối ---
        std::vector<Box> boxes = collectBoxes();
        Vec3 np = pos; np.x += vel_.x * dt;
        if (blocked(np, boxes)) { np.x = pos.x; vel_.x = 0; }
        np.z += vel_.z * dt;
        if (blocked(np, boxes)) { np.z = pos.z; vel_.z = 0; }

        // --- nhảy / trọng lực ---
        float ground = groundAt(np, boxes);
        if (jumpQueued_ && grounded_) { vy_ = kJump; grounded_ = false; }
        jumpQueued_ = false;
        vy_ -= kGravity * dt; np.y += vy_ * dt;
        if (np.y <= ground) { np.y = ground; if (vy_ < 0) vy_ = 0; grounded_ = true; } else grounded_ = np.y - ground < 0.02f && vy_ <= 0;
        if (np.y < -30) { np = spawn_; vy_ = 0; }   // rơi khỏi thế giới -> về chỗ cũ

        // --- xoay mặt theo hướng đi ---
        float sp = Vec3{vel_.x, 0, vel_.z}.len();
        if (sp > 0.2f) { float target = std::atan2(vel_.x, vel_.z) * RAD2DEG; yaw_ += wrapDeg(target - yaw_) * (1.f - std::exp(-14.f * dt)); }
        Vec3 r = me.rot(); r.y = yaw_; me.setRot(r);
        me.setPos(np); last_ = np;

        animate(dt, sp, !grounded_);
        // Q/E xoay camera quanh nhân vật
        if (keyDown('q') || keyDown('e')) { cam.yaw += ((keyDown('q') ? 1.f : 0.f) - (keyDown('e') ? 1.f : 0.f)) * 1.8f * dt; setCamera(cam); }
        follow(np, dt);
    }

private:
    struct Box { Vec3 mn, mx; };
    int root_ = -1, hipL_ = -1, hipR_ = -1, shL_ = -1, shR_ = -1;
    bool active_ = false, grounded_ = true, jumpQueued_ = false, respawn_ = false;
    Vec3 spawn_, last_, vel_;
    float yaw_ = 0, vy_ = 0, phase_ = 0, suspend_ = 0;

    bool inSubtree(int id) const { for (int g = 0; id >= 0 && g < 64; g++) { if (id == root_) return true; id = H->obj_parent(id); } return false; }

    std::vector<Box> collectBoxes() const {
        std::vector<Box> v;
        for (int i = 0; i < count(); i++) {
            if (inSubtree(i) || (GK_SHAPE_BIT(H->obj_shape(i)) & kSolidSkip) || !H->obj_active(i)) continue;
            Box b; H->obj_bounds(i, &b.mn.x, &b.mx.x); v.push_back(b);
        }
        return v;
    }
    // Có va chạm ngang với khối nào cao hơn bậc có thể bước lên không?
    bool blocked(const Vec3 &p, const std::vector<Box> &boxes) const {
        for (const Box &b : boxes) {
            if (b.mx.y <= p.y + kStep || b.mn.y >= p.y + kHeight) continue;
            if (p.x + kRadius > b.mn.x && p.x - kRadius < b.mx.x && p.z + kRadius > b.mn.z && p.z - kRadius < b.mx.z) return true;
        }
        return false;
    }
    // Mặt đứng được cao nhất bên dưới chân (mặt đất y=0 hoặc đỉnh khối thấp)
    float groundAt(const Vec3 &p, const std::vector<Box> &boxes) const {
        float g = 0;
        for (const Box &b : boxes) {
            if (p.x + kRadius * .6f > b.mn.x && p.x - kRadius * .6f < b.mx.x && p.z + kRadius * .6f > b.mn.z && p.z - kRadius * .6f < b.mx.z && b.mx.y <= p.y + kStep && b.mx.y > g) g = b.mx.y;
        }
        return g;
    }
    void follow(const Vec3 &p, float dt) {
        Cam c = camera(); float k = 1.f - std::exp(-8.f * dt);
        c.target = {lerp(c.target.x, p.x, k), lerp(c.target.y, p.y + 1.0f, k), lerp(c.target.z, p.z, k)}; setCamera(c);
    }
    void animate(float dt, float speed, bool air) {
        float amp = clampf(speed / 3.2f, 0, 1.4f) * 42.f;
        phase_ += speed * dt * 2.6f;
        float sw = std::sin(phase_) * amp;
        setX(hipL_, air ? 25.f : sw); setX(hipR_, air ? -15.f : -sw);
        setX(shL_, air ? -150.f : -sw); setX(shR_, air ? -150.f : sw);
    }
    static void setX(int id, float deg) { if (id < 0) return; Object o = at(id); Vec3 r = o.rot(); r.x = deg; o.setRot(r); }

    // --- dựng nhân vật khối: gốc "Player" ở chân; khớp hông/vai là Empty để vung quanh đúng trục ---
    int part(int shape, const char *nm, int parent, Vec3 p, Vec3 s, unsigned col) {
        Object o = add(shape, nm); if (!o) return -1;
        o.setPos(p); o.setScale(s); o.setColor(col); if (parent >= 0) o.setParent(at(parent));
        return o.id;
    }
    void buildHumanoid() {
        Object ground = find("Ground"); (void)ground;
        int r = part(GK_SH_EMPTY, "Player", -1, {-3.f, 0.f, 3.f}, {1, 1, 1}, 0xffffffff); if (r < 0) return;
        const unsigned skin = 0xfff2c7a0, shirt = 0xff3f7fd9, pants = 0xff2b3a55, hair = 0xff3b2a20;
        part(GK_SH_CUBE, "Player Torso", r, {0, 0.88f, 0}, {0.52f, 0.62f, 0.28f}, shirt);
        part(GK_SH_SPHERE, "Player Head", r, {0, 1.38f, 0}, {0.36f, 0.36f, 0.36f}, skin);
        part(GK_SH_CUBE, "Player Hair", r, {0, 1.50f, -0.04f}, {0.36f, 0.14f, 0.34f}, hair);
        part(GK_SH_CUBE, "Player Nose", r, {0, 1.37f, 0.19f}, {0.07f, 0.07f, 0.09f}, 0xffe0a070);   // mũi: chỉ hướng nhìn (+Z cục bộ)
        for (int side = 0; side < 2; side++) {
            float sx = side ? 0.15f : -0.15f; const char *hip = side ? "Player HipR" : "Player HipL", *leg = side ? "Player LegR" : "Player LegL";
            int h = part(GK_SH_EMPTY, hip, r, {sx, 0.57f, 0}, {1, 1, 1}, 0xffffffff);
            part(GK_SH_CUBE, leg, h, {0, -0.285f, 0}, {0.2f, 0.57f, 0.22f}, pants);
            float ax = side ? 0.37f : -0.37f; const char *sh = side ? "Player ShoulderR" : "Player ShoulderL", *arm = side ? "Player ArmR" : "Player ArmL";
            int s = part(GK_SH_EMPTY, sh, r, {ax, 1.15f, 0}, {1, 1, 1}, 0xffffffff);
            part(GK_SH_CUBE, arm, s, {0, -0.28f, 0}, {0.14f, 0.56f, 0.16f}, skin);
        }
        root_ = r;
    }
};

GK_PLUGIN(CharacterController)
