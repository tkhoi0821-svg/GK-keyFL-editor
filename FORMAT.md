# Định dạng .gkproj v1

Tất cả số nguyên little-endian. Một tệp = tiêu đề + dãy chunk, đọc tuần tự.

```
"GKPJ" | ver u8 (=1) | flags u8 (bit0 = có 4key) | 2 byte dự trữ | w u32 | h u32
[nếu bit0: salt u32 | check u32]
chunk*: type[4] | len u32 | payload[len]
```

- `META`: văn bản phiên bản phần mềm tạo ra tệp.
- `LAYR`: `vis u8 | name[32] | RLE`, RLE là các cặp `count u8 (1..255) | pixel u32 ARGB` cho w*h điểm ảnh. Thứ tự lớp: dưới lên trên.
- **Mọi chunk khác được giữ nguyên khi mở/lưu lại** (không cần sửa tệp hay trình đọc cũ). Dùng cho dữ liệu keyfl, nét bút, 3D, v.v.
  Nhúng ảnh/video: `gk-keyfl-editor --embed in.gkproj MEDI file.mp4 out.gkproj` (type 4 ký tự tuỳ chọn, ví dụ `MP4_`, `PNG_`).
- Tệp **tự chứa**: ảnh, mp4, vector nằm hẳn trong tệp, không tham chiếu ngoài.

## 4key (mật khẩu 4 ký tự, tuỳ chọn)
Bật bằng `GK_4KEY=abcd` hoặc `--key abcd`. Phần payload của mọi chunk được XOR với dòng khoá sinh từ (4key, salt ngẫu nhiên); `check` giúp báo sai khoá.
**Đây là khoá nhẹ chống mở nhầm, KHÔNG phải mã hoá mạnh**; không dùng để bảo vệ dữ liệu nhạy cảm. Có thể nâng lên mã hoá thật ở phiên bản sau.

## Chunk của editor cảnh (0.3.0)
Hai chunk văn bản UTF-8, mỗi dòng một bản ghi. Trình đọc cũ bỏ qua, editor giữ nguyên khi mở/lưu lại.
Với project tạo từ editor cảnh, `w`/`h` trong tiêu đề là 1 và chunk `LAYR` chỉ là chỗ giữ cho định dạng cũ; nội dung thật nằm ở `SCEN`.

- `TMPL`: `khoá=giá trị`: `template` (`3D-LPEP` hoặc `2D-ONPN`), và với 2D: `ratio`, `fps`, `resolution`.
- `SCEN`: dòng `cam|yaw|pitch|dist|tx|ty|tz|x2d|y2d|zoom2d` (camera) rồi mỗi đối tượng một dòng:
  `o|tên|cha|hình|bật|px|py|pz|rx|ry|rz|sx|sy|sz|màu|spec|emit|inten|range`
  - `cha`: chỉ số đối tượng cha (luôn nhỏ hơn chỉ số của chính nó) hoặc `-1`.
  - `hình`: 0 Empty, 1 Cube, 2 Sphere, 3 Plane, 4 Cylinder, 5 Quad, 6 Circle, 7 Triangle, 8 Light (đèn điểm, chỉ 3D), 9 Mesh (mesh nhập từ FBX, tham chiếu chunk `MESH`).
  - Bốn trường cuối là tuỳ chọn (tệp cũ chỉ có 14 trường vẫn đọc được): `spec` độ bóng phản chiếu 0..1, `emit` độ tự phát sáng 0..1, `inten`/`range` cường độ và bán kính của đèn điểm.
  - Ánh sáng (chỉ cảnh 3D): dòng `light|yaw|pitch|cường_độ|ambient|bóng|phản_chiếu|sương_mù` (góc tính bằng radian; ba cờ cuối là 0/1).
  - Hoạt ảnh nằm trong cùng chunk: dòng `anim|thời_lượng_giây|nội_suy` (nội_suy: 1 = Smooth, 0 = Linear; bản cũ không có trường này, coi như 1) rồi mỗi keyframe một dòng
    `k|đối_tượng|t|px|py|pz|rx|ry|rz|sx|sy|sz` (nội suy giữa hai keyframe kề: Linear = tuyến tính; Smooth = Hermite khối với đạo hàm Fritsch-Carlson, đạo hàm 0 ở keyframe đầu/cuối; ngoài đầu/cuối giữ nguyên giá trị). FPS lấy từ `fps` trong `TMPL` (mặc định 30).
  - Góc xoay tính bằng độ, thứ tự R = Ry·Rx·Rz; `màu` là ARGB thập lục phân; tên không chứa `|`.

## Chunk `MESH` (0.8.0, nhị phân little-endian)
Thư viện mesh nhập từ FBX, nhúng hẳn trong tệp: `count u32` rồi mỗi mesh `tên[32] | nv u32 | nt u32 | float v[nv*3] | u32 idx[nt*3]`. Tối đa 512 mesh. Đối tượng hình 9 (Mesh) trỏ tới mesh theo thứ tự trong chunk này. Trình đọc cũ bỏ qua chunk, editor giữ nguyên khi mở/lưu lại.

## Chunk `TEXI`, `MUV_`, `MSLT` (0.10.0, nhị phân little-endian; trình đọc cũ bỏ qua)
- `TEXI`: `count u32`, mỗi ảnh `tên[64] | n u32 | n byte ảnh gốc (png/jpg/bmp/tga)`. Thứ tự = chỉ số texture.
- `MUV_`: `count u32`, mỗi mục `chỉ_số_mesh u32 | nt u32 | float uv[nt*6]` (u,v của 3 góc từng tam giác; v tính từ dưới lên như FBX).
- `MSLT`: `count u32`, mỗi mục `chỉ_số_mesh u32 | ns u32 | {màu ARGB u32, texture i32 (-1 = không)} × ns | có_ts u32 | u8 ô[nt] nếu có_ts`. Ô vật liệu của từng tam giác (mặc định ô 0); màu cuối = màu ô × màu đối tượng, nhân với texel nếu có texture.


## Chunk `MNRM` (0.12.0)
`count u32`, mỗi mục `chỉ_số_mesh u32 | ns u32 | i32 × ns`: normal map của từng ô vật liệu, giá trị = chỉ số texture trong `TEXI` + 1 (0 = không có).

## Mở rộng 0.16.0
- Dòng `o|...` trong `SCEN` có thêm 7 trường cuối (bản cũ bỏ qua): `|sub|mir|arr|aoffx|aoffy|aoffz|bind` — Subdivision (0-3), Mirror (bit 1=X, 2=Y, 4=Z), số bản Array, khoảng cách Array, id skin (0 = không).
- Hình `shape` mới: 10 = Camera (nhìn theo +Z cục bộ), 11 = Bone (từ gốc đến (0, `range`, 0)).
- Chunk `SKN_` (nhị phân little-endian): `count u32`, mỗi skin `id u32 | nb u32 | nv u32 | tên_xương[nb][32] | float rinv[nb*16] (nghịch đảo ma trận thế giới của xương lúc bind) | u8 wi[nv*4] | float ww[nv*4]`. Xương tham chiếu theo tên.

## Mở rộng 0.21.0
- Dòng `fx|on|ssao|bloom|ssr|shafts|autoexp|look|ev` trong `SCEN` (cài đặt dựng hình siêu thực; `look` 0..3, `ev` là số stop). Tệp cũ không có dòng này thì dùng mặc định (bật hết, look 0, ev 0). Trình đọc cũ bỏ qua dòng lạ.
- 0.22.0: dòng `o|...` thêm trường cuối `metal` (0..1; thiếu = 0); dòng `fx|` thêm trường cuối `dof` (0/1; thiếu = 0).
- 0.23.0: dòng `o|...` thêm ba trường cuối `phys` (0 tắt, 1 động, 2 tĩnh), `bounce` (0..1), `mass` (0.05..500); thiếu = 0, 0.4, 1.
- 0.24.0: dòng `o|...` thêm trường cuối `water` (0/1; thiếu = 0).
- 0.25.0: trường `water` của `o|` nay là chế độ vật liệu đặc biệt: 0 thường, 1 nước, 2 lá cây (lay theo gió). Mesh cây/cỏ lưu như mọi mesh (kèm UV: uv.y là hệ số lay, và 16 khe vật liệu).
- 0.26.0: `water` = 3 là vật liệu địa hình theo điểm ảnh (mesh tên bắt đầu bằng "Terrain", lưới vuông N x N); 2 lá cây dùng uv.x làm độ sáng tối trong tán và uv.y làm hệ số lay.
