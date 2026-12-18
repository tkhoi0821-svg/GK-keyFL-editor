// Drag & Drop - kéo thả đối tượng (và nhân vật) trong cảnh bằng chuột (plugin cho GK KeyFL Editor)
//
//   Chuột trái giữ + kéo   nhấc vật lên và kéo trên mặt phẳng ngang (vật nhấc nhẹ lên khỏi sàn)
//   Giữ Shift khi kéo      nâng / hạ vật theo chiều dọc màn hình
//   Giữ Ctrl khi kéo       hít vào lưới 0,5
//   Lăn chuột khi kéo      xoay vật quanh trục Y (15 độ mỗi nấc)
//   Thả chuột              vật rơi xuống sàn hoặc xếp lên trên khối bên dưới
//
// Chọn đúng "gốc" của nhóm: bấm vào tay/chân của nhân vật thì kéo cả nhân vật (leo lên cha cho tới
// khi cha là World hoặc không có cha). Mặt Plane (sàn) và Empty không bị chọn để kéo.
#include "gk_sdk.hpp"
#include <algorithm>
#include <cstring>
#include <vector>
#include <string>

using namespace gk;

namespace {
constexpr unsigned kNoPick = GK_SHAPE_BIT(GK_SH_PLANE) | GK_SHAPE_BIT(GK_SH_EMPTY);
const float kLift = 0.35f, kGrid = 0.5f, kFall = 26.f;
unsigned tint(unsigned c, float k) {   // trộn màu về phía trắng
    unsigned r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    r += (unsigned)((255 - r) * k); g += (unsigned)((255 - g) * k); b += (unsigned)((255 - b) * k);
    return 0xff000000u | r << 16 | g << 8 | b;
}
}  // namespace

class DragDrop : public Plugin {
public:
    const char *name() const override { return "Drag & Drop"; }
    const char *version() const override { return "1.0"; }
    const char *author() const override { return "GrayKazu"; }
    const char *description() const override { return "Mouse drag & drop with lift, snap, rotate and stacking"; }

    void onPlay() override { drag_ = fall_ = -1; clearHover(); log("Drag & Drop: left mouse drag, Shift = lift, Ctrl = snap, wheel = rotate"); }
    void onStop() override { clearHover(); drag_ = fall_ = -1; }

    bool onMouse(const GKMouse &m) override {
        if (m.type == GK_EV_DOWN && m.button == GK_BTN_LEFT && m.in_viewport) {
            Ray r = screenRay(m.x, m.y);
            Object hit = pick(r, kNoPick);
            if (!hit) return false;
            int root = rootOf(hit.id); if (root < 0) return false;
            clearHover(); drag_ = root; fall_ = -1; haveT_ = false;
            Object o = at(root); Vec3 w = o.worldPos(); baseY_ = w.y; lift_ = 0; vy_ = 0; lastY_ = m.y;
            Vec3 hp;   // điểm bấm trên mặt phẳng ngang đi qua vật -> nhớ độ lệch để không bị "nhảy" tâm vật tới con trỏ
            if (rayPlane(r, {0, w.y, 0}, {0, 1, 0}, hp)) off_ = {w.x - hp.x, 0, w.z - hp.z}; else off_ = {};
            return true;
        }
        if (drag_ >= 0) {
            if (m.type == GK_EV_MOVE) {
                Object o = at(drag_); Ray r = screenRay(m.x, m.y); Vec3 hp;
                if (m.shift) { baseY_ = std::max(-0.01f, baseY_ - (float)(m.y - lastY_) * 0.02f); }
                else if (rayPlane(r, {0, baseY_, 0}, {0, 1, 0}, hp)) {
                    Vec3 t{hp.x + off_.x, 0, hp.z + off_.z};
                    if (m.ctrl) { t.x = snap(t.x, kGrid); t.z = snap(t.z, kGrid); }
                    tx_ = t.x; tz_ = t.z; haveT_ = true;
                }
                lastY_ = m.y; applyPos(o, m.shift);
                return true;
            }
            if (m.type == GK_EV_WHEEL) {
                Object o = at(drag_); Vec3 rr = o.rot(); rr.y += (m.wheel > 0 ? 15.f : -15.f); o.setRot(rr); return true;
            }
            if (m.type == GK_EV_UP && m.button == GK_BTN_LEFT) { fall_ = drag_; drag_ = -1; vy_ = 0; return true; }
        }
        if (m.type == GK_EV_MOVE && drag_ < 0 && m.in_viewport) updateHover(m.x, m.y);
        return false;
    }

    void onUpdate(float dt) override {
        if (drag_ >= 0) {   // nâng nhẹ vật khi đang kéo
            lift_ = lerp(lift_, kLift, 1.f - std::exp(-14.f * dt)); applyPos(at(drag_), false);
        } else if (fall_ >= 0) {   // thả: rơi xuống chỗ đỡ gần nhất bên dưới
            Object o = at(fall_); Vec3 p = o.pos(); float rest = restY(fall_);
            vy_ += kFall * dt; float y = p.y - vy_ * dt;
            if (y <= rest) { y = rest; fall_ = -1; }
            p.y = y; o.setPos(p);
        }
    }

private:
    int drag_ = -1, fall_ = -1, hoverRoot_ = -1, lastY_ = 0;
    float baseY_ = 0, lift_ = 0, vy_ = 0, tx_ = 0, tz_ = 0;
    bool haveT_ = false;
    Vec3 off_;
    std::vector<std::pair<int, unsigned>> tinted_;

    // gốc của nhóm: leo lên cha cho tới khi cha không có hoặc cha là "World"
    int rootOf(int id) const {
        for (int g = 0; id >= 0 && g < 64; g++) {
            int p = H->obj_parent(id);
            if (p < 0 || !std::strcmp(H->obj_name(p), "World")) return id;
            id = p;
        }
        return -1;
    }
    bool inSubtree(int id, int root) const { for (int g = 0; id >= 0 && g < 64; g++) { if (id == root) return true; id = H->obj_parent(id); } return false; }
    static Vec3 parentWorld(Object o) { Object p = o.parent(); return p ? p.worldPos() : Vec3{}; }

    // đặt vị trí cục bộ sao cho vị trí THẾ GIỚI = (tx_, baseY_+lift_, tz_) (giả sử cha chỉ tịnh tiến)
    void applyPos(Object o, bool) {
        Vec3 pw = parentWorld(o), cur = o.pos();
        float wx = haveT_ ? tx_ : cur.x + pw.x, wz = haveT_ ? tz_ : cur.z + pw.z;
        o.setPos({wx - pw.x, baseY_ + lift_ - pw.y, wz - pw.z});
    }
    // độ cao nghỉ: đáy vật chạm mặt đất (y=0) hoặc đỉnh khối nằm dưới (xếp chồng)
    float restY(int id) const {
        Object o = at(id); Vec3 mn, mx; o.bounds(mn, mx); Vec3 pw = parentWorld(o);
        float cx = (mn.x + mx.x) * .5f, cz = (mn.z + mx.z) * .5f, support = 0;
        for (int i = 0; i < count(); i++) {
            if (inSubtree(i, id) || !H->obj_active(i)) continue;
            int sh = H->obj_shape(i); if (sh == GK_SH_EMPTY || sh == GK_SH_LIGHT || sh == GK_SH_CAMERA || sh == GK_SH_BONE) continue;
            Vec3 bmn, bmx; at(i).bounds(bmn, bmx);
            if (sh == GK_SH_PLANE) { support = std::max(support, bmx.y); continue; }
            if (cx > bmn.x && cx < bmx.x && cz > bmn.z && cz < bmx.z && bmx.y <= mn.y + 0.5f) support = std::max(support, bmx.y);
        }
        float lift = o.pos().y - (mn.y - pw.y);   // khoảng từ đáy tới gốc cục bộ
        return (support - pw.y) + lift;
    }

    // làm sáng vật dưới con trỏ (cả nhóm) để biết kéo được
    void clearHover() { for (auto &t : tinted_) if (t.first >= 0 && t.first < count()) at(t.first).setColor(t.second); tinted_.clear(); hoverRoot_ = -1; }
    void updateHover(int x, int y) {
        Object hit = pick(screenRay(x, y), kNoPick); int root = hit ? rootOf(hit.id) : -1;
        if (root == hoverRoot_) return;
        clearHover(); if (root < 0) return; hoverRoot_ = root;
        for (int i = 0; i < count(); i++) if (inSubtree(i, root) && (GK_SHAPE_BIT(H->obj_shape(i)) & kNoPick) == 0) { Object o = at(i); tinted_.push_back({i, o.color()}); o.setColor(tint(o.color(), 0.30f)); }
    }
};

GK_PLUGIN(DragDrop)
