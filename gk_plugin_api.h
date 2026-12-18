/* gk_plugin_api.h - ABI plugin của GK KeyFL Editor (C thuần, dùng được từ C và C++).
 *
 * Plugin là một thư viện dùng chung (.so) nằm trong thư mục plugins/. Editor nạp bằng dlopen, gọi
 * hàm   const GKPlugin *gk_plugin_entry(const GKHost *host)   rồi gọi các callback trong GKPlugin.
 * Plugin KHÔNG cần link với editor: mọi thứ đi qua bảng hàm GKHost (nên không cần -rdynamic).
 *
 * Plugin chỉ chạy khi bấm Run > Play (F5). Khi Stop, cảnh được hoàn lại đúng như trước lúc Play
 * (giống Unity), nên plugin thoải mái di chuyển / tạo / xoá đối tượng.
 */
#ifndef GK_PLUGIN_API_H
#define GK_PLUGIN_API_H
#ifdef __cplusplus
extern "C" {
#endif

#define GK_API_VERSION 1

/* loại dữ liệu cho obj_get / obj_set */
enum { GK_POS = 0, GK_ROT = 1 /* độ, thứ tự Ry*Rx*Rz */, GK_SCALE = 2, GK_WPOS = 3 /* vị trí thế giới (chỉ đọc) */ };

/* hình đối tượng (khớp với editor) */
enum { GK_SH_EMPTY, GK_SH_CUBE, GK_SH_SPHERE, GK_SH_PLANE, GK_SH_CYL, GK_SH_QUAD, GK_SH_CIRCLE, GK_SH_TRI, GK_SH_LIGHT, GK_SH_MESH, GK_SH_CAMERA, GK_SH_BONE };
#define GK_SHAPE_BIT(s) (1u << (s))

/* sự kiện chuột */
enum { GK_EV_DOWN = 1, GK_EV_UP, GK_EV_MOVE, GK_EV_WHEEL };
enum { GK_BTN_LEFT = 1, GK_BTN_RIGHT = 2 };
typedef struct {
    int type;          /* GK_EV_* */
    int x, y;          /* toạ độ điểm ảnh trong cửa sổ */
    int button;        /* GK_BTN_* (DOWN/UP); MOVE: bitmask các nút đang giữ */
    float wheel;       /* WHEEL: >0 lăn lên */
    int in_viewport;   /* 1 nếu con trỏ nằm trong khung nhìn 3D/2D */
    int shift, ctrl;
} GKMouse;

/* mã phím: chữ cái = ký tự thường ASCII ('a'..'z'), '0'..'9', ' ' = Space; phím đặc biệt: */
enum { GK_KEY_ENTER = 10, GK_KEY_ESC = 27, GK_KEY_TAB = 9, GK_KEY_LEFT = 128, GK_KEY_RIGHT, GK_KEY_UP, GK_KEY_DOWN, GK_KEY_PGUP, GK_KEY_PGDN, GK_KEY_SHIFT = 200, GK_KEY_CTRL = 201 };

typedef struct GKHost {
    unsigned size;                 /* sizeof(GKHost) của editor: kiểm tra trước khi dùng trường mới */
    int api_version;
    const char *editor_version;

    /* ---- log: hiện ở thanh trạng thái + tab Console ---- */
    void (*log)(const char *fmt, ...);

    /* ---- cảnh ---- */
    int (*obj_count)(void);
    int (*obj_find)(const char *name);                   /* -1 nếu không có */
    const char *(*obj_name)(int id);
    int (*obj_shape)(int id);
    int (*obj_add)(int shape, const char *name);         /* trả id mới hoặc -1 */
    int (*obj_delete)(int id);                           /* id các đối tượng sau đó giảm 1! */
    int (*obj_parent)(int id);
    int (*obj_set_parent)(int id, int parent);           /* parent phải có id nhỏ hơn id; -1 = gốc */
    void (*obj_get)(int id, int what, float out[3]);
    void (*obj_set)(int id, int what, const float v[3]);
    unsigned (*obj_color)(int id);                       /* ARGB */
    void (*obj_set_color)(int id, unsigned argb);
    int (*obj_active)(int id);
    void (*obj_set_active)(int id, int on);
    void (*obj_bounds)(int id, float mn[3], float mx[3]);/* hộp bao thế giới (AABB) */
    int (*selected)(void);
    void (*select)(int id);

    /* ---- nhập liệu ---- */
    int (*key_down)(int key);                            /* 1 nếu phím đang giữ */
    void (*mouse_pos)(int *x, int *y, int *buttons);

    /* ---- tia / chọn đối tượng (3D: tia phối cảnh; 2D: tia vuông góc) ---- */
    void (*ray)(int x, int y, float origin[3], float dir[3]);
    int (*ray_pick)(const float origin[3], const float dir[3], unsigned skip_shapes, float *t_hit);   /* id hoặc -1 */
    int (*ray_plane)(const float origin[3], const float dir[3], const float point[3], const float normal[3], float hit[3]);   /* 1 nếu cắt */
    void (*viewport)(int out[4]);                        /* x0,y0,x1,y1 */

    /* ---- camera (quỹ đạo; yaw/pitch tính bằng radian) ---- */
    void (*cam_get)(float *yaw, float *pitch, float *dist, float target[3]);
    void (*cam_set)(float yaw, float pitch, float dist, const float target[3]);

    /* ---- trạng thái ---- */
    float (*play_time)(void);                            /* giây kể từ lúc bấm Play */
    int (*is_2d)(void);
} GKHost;

typedef struct GKPlugin {
    int api_version;               /* = GK_API_VERSION */
    const char *name, *version, *author, *description;
    void (*on_load)(const GKHost *host);   /* ngay sau khi nạp (một lần) */
    void (*on_unload)(void);
    void (*on_play)(void);                 /* bấm Play: cảnh đã sao lưu, bắt đầu điều khiển */
    void (*on_stop)(void);                 /* trước khi cảnh được hoàn lại */
    void (*on_update)(float dt);           /* mỗi khung hình khi Play */
    int (*on_mouse)(const GKMouse *m);     /* trả 1 = đã xử lý (editor không xoay camera / phóng to) */
    int (*on_key)(int key, int down);      /* trả 1 = đã xử lý */
} GKPlugin;

typedef const GKPlugin *(*GKPluginEntry)(const GKHost *host);
#define GK_PLUGIN_ENTRY_SYMBOL "gk_plugin_entry"

#ifdef __cplusplus
}
#endif
#endif
