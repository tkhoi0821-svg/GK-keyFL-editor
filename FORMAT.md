# Định dạng .gkproj v2

Số nguyên little-endian. Tệp = tiêu đề + dãy chunk, đọc tuần tự.

```
"GKPJ" | ver u8 (=2) | flags u8 (bit0 = có 4key) | 2 byte dự trữ | 0 u32 | 0 u32
[nếu bit0: salt u32 | check u32]
chunk*: type[4] | len u32 | payload[len]
```

- `META`: văn bản phiên bản phần mềm tạo ra tệp.
- `SCEN`: cảnh. `mode u8 | yaw,pitch,dist,zoom2d,cx2d,cy2d f32 | target 3xf32 | thời lượng f32 | số đối tượng u32`, rồi mỗi đối tượng:
  `name[24] | kind u8 (0 CUBE,1 SPHERE,2 PLANE,3 QUAD,4 DISC) | visible u8 | số key u8 | 0 | màu u32 ARGB | pos 3f | rot 3f (độ) | scale 3f | key*(t f32, pos, rot, scale)`.
- **Mọi chunk khác được giữ nguyên khi mở/lưu lại.** Dùng cho ảnh, video, mô hình, dữ liệu keyfl... mà không phải sửa trình đọc cũ.
  Nhúng tệp: `gk-keyfl-editor --embed in.gkproj MEDI file.mp4 out.gkproj` (type 4 ký tự tuỳ chọn).
- Tệp **tự chứa**, không tham chiếu ra ngoài. Tệp v1 (bản vẽ cũ) được nhận biết nhưng không mở (báo "OLD PAINT FILE").

## 4key (mật khẩu 4 ký tự, tuỳ chọn)
`GK_4KEY=abcd` hoặc `--key abcd`. Payload mọi chunk được XOR với dòng khoá sinh từ (4key, salt ngẫu nhiên); `check` báo sai khoá.
**Đây là khoá nhẹ chống mở nhầm, KHÔNG phải mã hoá mạnh.**
