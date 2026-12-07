# GK KeyFL Editor

Editor cảnh **2D-3D** viết bằng C thuần (lõi không cần thư viện; cửa sổ dùng SDL3). Là phần "tải riêng" của hub GK KeyFL: hub đọc GitHub Releases của kho này.

**Tính năng 0.3.0:** bộ vẽ 3D có khử răng cưa (SSAA 2×2), bóng đổ (shadow map), tô mượt và highlight bóng; giao diện dùng font Poppins như hub, nút bo góc mịn, gizmo mũi tên. Trước đó: cảnh nhiều đối tượng (CUBE, SPHERE, PLANE, QUAD, DISC), chế độ 3D phối cảnh (xoay/kéo/thu phóng) và 2D trực giao, gizmo kéo theo trục X/Y/Z, bảng Hierarchy + Inspector (kéo số để sửa vị trí/xoay/tỉ lệ), màu, nhân bản/xoá, **timeline keyframe** (vị trí/xoay/tỉ lệ, phát/dừng), hoàn tác/làm lại, lưu/mở `.gkproj`, xuất PNG khung nhìn, 4key tuỳ chọn, nhúng media (`--embed`). Vẽ tay là tính năng phụ, sẽ thêm sau như một loại lớp 2D.

## Build
```
make                 # cần SDL3 dev (pkg-config sdl3)  -> ./gk-keyfl-editor
make headless test   # không cần thư viện, kiểm thử lõi + định dạng + bộ vẽ 3D
```
## Dùng
`./gk-keyfl-editor [tệp.gkproj]` (mặc định `untitled.gkproj`).

| Thao tác | Việc |
|---|---|
| chuột trái vào vật | chọn; kéo để di chuyển trong mặt phẳng màn hình |
| kéo chấm màu ở đầu trục | di chuyển theo trục X (đỏ) / Y (xanh lá) / Z (xanh dương) |
| chuột phải kéo (3D) / giữa kéo | xoay camera / di chuyển camera |
| lăn chuột | thu phóng |
| kéo ô số trong Inspector | sửa giá trị |
| K / nút KEY, DKEY | ghi / xoá keyframe tại thời điểm hiện tại |
| kéo trên thanh timeline | chuyển thời gian; Space = phát/dừng |
| 2 / 3, F | chế độ 2D / 3D, về khung mặc định |
| Delete, Ctrl+D | xoá, nhân bản |
| Ctrl+Z / Y / S / O / N / E | hoàn tác / làm lại / lưu / mở / mới / xuất PNG |

Xem [FORMAT.md](FORMAT.md) cho định dạng tệp.

Khi kéo/xoay/phát animation, bộ vẽ tự hạ xuống 1×1 cho mượt, rồi vẽ lại 2×2 khi dừng.

## Phát hành cho hub
Tag = phiên bản (`v0.3.0`). Đính kèm file build có chữ `linux` trong tên, ví dụ `GK-keyFL-editor-linux-x86_64`. Repo phải public.

## Trạng thái
Đã chạy thật (headless): bộ vẽ 3D, chọn vật, keyframe, hoàn tác, lưu/mở, 4key, giữ chunk lạ, xuất PNG, vẽ giao diện ra ảnh. **Chưa biên dịch/chạy với SDL3 thật** (`run_sdl`).
Chưa có: nhãn giao diện tiếng Việt (tên đối tượng có dấu vẫn hiển thị nhờ font hệ thống), nhập số bằng bàn phím, đường cong easing, nạp mô hình .obj, ảnh/chữ 2D, bản Windows/Android.
