# GK KeyFL Editor

Trình soạn cảnh 3D/2D kiểu Unity viết bằng C thuần (lõi không cần thư viện; cửa sổ dùng SDL3, vẽ cảnh bằng GPU OpenGL 3.3 hoặc rasterizer phần mềm). Là phần "tải riêng" của hub [GK KeyFL](https://github.com/tkhoi0821-svg): hub đọc GitHub Releases của kho này.

## Mới ở 0.28.0: nâng cấp 2D
- **5 hình 2D mới**: Star, Hexagon, Ring, Heart, Arrow (menu `+` / Add, hoặc đổi bằng mũi tên ở mục Shape). Mã hình `12..16`, nối sau Bone nên dự án cũ vẫn mở bình thường.
- **Alpha** (độ trong suốt 0..1) và **Shade** (đổ bóng gradient dọc 0..1, sáng ở trên, tối ở dưới) cho mọi đối tượng 2D, ở mục FILL của Inspector. Tệp: dòng `o|...` thêm hai trường cuối `alpha|grad` (thiếu thì mặc định 1 và 0).
- Thử nhanh không cần giao diện: `GK_2DDEMO=1 ./gk-keyfl-editor-headless --snap out.ppm 1280 720 --2d`.

## Mới ở 0.27.0: đá tảng, sương thung lũng, bóng mây, chói nắng
- **Add > Rocks**: đá tảng méo (cầu bị nhiễu hai tầng, đáy dẹt, chôn một phần xuống đất, kích thước theo phân bố lệch: nhiều đá nhỏ, ít đá lớn) rải trên sườn dốc và ven bờ nước; một mesh gộp (tối đa 150 tảng, khoảng 260 tam giác mỗi tảng). Vật liệu (`water = 5`) dùng chung đá có vỉa và vết nứt của địa hình, thêm **rêu** ở mặt hướng lên và gồ ghề vi mô theo điểm ảnh.
- **Sương theo độ cao + sương thung lũng**: mật độ sương giảm theo độ cao dọc tia nhìn (công thức tích phân có sẵn, không bước tia), nên nhìn từ cao xuống thì xa trong hơn, nhìn từ thấp thì mờ hơn; khi cảnh có Water thì thêm một lớp sương mỏng ngay trên mực nước (đáy lớp = mực nước) cho cảm giác hơi nước ở hồ và vịnh. Cảnh không có Water giữ nguyên độ mờ như trước.
- **Bóng mây trôi**: mảng tối mềm trên mặt đất theo độ phủ mây (nút - / + ở mục Clouds của tab Lighting; 0% thì không có bóng mây), trôi theo giờ trên timeline; chỉ giảm nắng trực tiếp tối đa 45%, ánh sáng bầu trời giữ nguyên nên cảnh không đen.
- **Chói nắng ống kính** (bật cùng nút Sun rays): quầng sáng nhỏ gọn + 6 tia + bốn bóng ma tròn dọc đường qua tâm ảnh; tự mờ đi khi mặt trời bị vật che (lấy mẫu năm điểm quanh mặt trời trong ảnh). Cộng thêm vào cả vùng trời nên thấy được quanh mặt trời.
- Tệp: `water` của `o|` nhận 0..5 (thêm 5 = đá tảng).

## Mới ở 0.26.0: nâng cấp siêu thực cho địa hình, nước, cây cỏ
- **Sửa lỗi gốc về ánh sáng**: vật bị co giãn không đều (địa hình, sàn, cột, mọi vật có Scale khác nhau theo trục) trước đây dùng ma trận pháp tuyến sai nên sườn dốc bị tối và đổi màu; nay dùng ma trận nghịch đảo chuyển vị. Ảnh hưởng đến mọi cảnh ở chế độ GPU (cả khi tắt Realism).
- **Địa hình**: lưới 193 x 193 (khoảng 74.000 tam giác), nhiễu 5 tầng có bẻ miền + **xói mòn thuỷ lực** (130.000 giọt nước lăn xuống dốc, đào thung lũng, bồi chân dốc) + trượt đất ở chỗ quá dốc nên có sống núi, khe suối, chân đồi tự nhiên. Vật liệu tính **theo từng điểm ảnh** (cờ `water = 3`): cỏ hai tông có mảng cỏ khô, đất, cát (ướt và sẫm ở mép nước), đá có **vỉa địa tầng và vết nứt**, tuyết đọng trên chỗ ít dốc; độ nhám đổi theo vật liệu, thêm gồ ghề vi mô bằng nhiễu (mờ dần khi ra xa). Không còn kiểu tô theo tam giác; 16 khe vật liệu cũ vẫn giữ cho CPU và GPU thường.
- **Nước thành một lớp riêng trong suốt** (sau khi đã có ảnh phần đặc): khúc xạ nhìn xuyên xuống đáy, hấp thụ theo độ dày nước (đỏ tắt nhanh nhất nên nước nông xanh ngọc, nước sâu xanh thẫm), **caustics** nhấp nháy trên đáy, **bọt vỡ ven bờ** và quanh chân vật đứng trong nước, phản chiếu bầu trời + vật xung quanh (SSR) theo Fresnel, bóng của vật đổ lên nước, chói mặt trời, sương mù theo khoảng cách. Màu của vật Water là màu nước sâu. Nước vẫn bấm chọn được (ghi id riêng).
- **Cây**: lá rộng gồm hàng trăm lá nhỏ hình thoi đặt hướng ra ngoài (ánh sáng chạy quanh tán như một khối, tối sâu bên trong, sáng ở ngoài rìa), thân nghiêng nhẹ có hai cành; thông gồm 7 tầng cành răng cưa buông thấp. Lá có truyền sáng (ngược sáng thì ửng), 6% cây lá rộng ngả vàng thu.
- **Cỏ**: mỗi lá cong hai đoạn thon dần, tối ở gốc sáng ở ngọn, cỏ khô ở chỗ cao, thỉnh thoảng có hoa.
- **Thêm**: ánh nắng nảy lên từ mặt đất vào phía bóng của vật (ấm, theo góc mặt trời).
- Gỡ lỗi: `GK_IDSTAT=1` (in số điểm ảnh theo từng vật trong id-buffer khi chụp), `GK_TERRSTAT=1` (thống kê độ dốc địa hình), `GK_SNAPDIST / GK_SNAPPIT / GK_SNAPTY` (khoảng cách, góc nghiêng, độ cao điểm nhìn khi chụp `--terrain`).
- Lưu ý tệp: `water` của `o|` nay nhận 0..3 (0 thường, 1 nước, 2 lá cây, 3 địa hình); các dự án 0.24 và 0.25 vẫn đọc được (địa hình cũ vẫn dùng khe màu, thêm lại bằng Add > Terrain để có vật liệu mới).

## Mới ở 0.25.0: cây và cỏ
- **Add > Trees** và **Add > Grass** (cần có Terrain; không có thì báo "ADD A TERRAIN FIRST"): rải cây thông (thân + ba tầng nón), cây lá rộng (thân + hai tán tròn) và bụi cỏ (4 đến 6 lá, thỉnh thoảng có hoa) lên địa hình đang chọn hoặc địa hình đầu tiên. Mỗi lần là **một mesh gộp** (vài trăm cây, vài nghìn bụi cỏ) nên nhẹ cho cả CPU lẫn GPU; mỗi lần bấm ra một cách rải khác.
- Quy tắc đặt: cây mọc thành mảng rừng theo nhiễu mật độ, thông ở chỗ cao, cây lá rộng ở chỗ thấp; không mọc dưới mực nước (lấy theo vật Water nếu có), không mọc trên bãi cát, đá dốc hay đỉnh tuyết; cỏ chỉ ở đất cỏ, chỗ cao nhiều cỏ khô hơn.
- **Gió**: cây và cỏ có cờ `water = 2` (vật liệu lá); shader lay đỉnh theo giờ trên timeline, ngọn lay nhiều, gốc đứng yên (hệ số lấy từ uv.y của đỉnh). Chạy ở GPU (cả có và không Realism); bóng đổ chưa lay theo.
- Đỉnh của mesh nằm trong không gian thế giới nên vật đặt ở (0,0,0); nếu dời hay co giãn Terrain thì cây/cỏ không đi theo (xoá rồi rải lại).
- Thử không cần giao diện: `--terrain 3` (địa hình + nước + cây + cỏ), `--sel <chỉ số>` (chọn vật), `--time <giây>` (đặt giờ timeline).

## Mới ở 0.24.0: địa hình và nước
- **Add > Terrain** (menu `+` ở Hierarchy hoặc menu Edit): sinh địa hình đảo theo thủ tục, mỗi lần bấm ra một địa hình khác. Lưới 97x97 (khoảng 18.000 tam giác), nhiễu fbm có bẻ miền cộng đỉnh núi dạng sống núi, viền hạ sát mặt đất. Màu theo độ cao và độ dốc qua 16 khe vật liệu (cát, ba lớp cỏ, rừng, đá, tuyết), không cần texture. Kích thước thật chỉnh bằng Scale của vật (mặc định 30 x 6 x 30); nếu Ground chồng lên thì ẩn hoặc xoá Ground.
- **Add > Water** (và nút **Water** trên hàng Physics khi chọn một Plane): sóng gợn phân tích (sáu sóng lớn tán sắc theo nước sâu + ba gợn nhỏ, tự mờ dần theo khoảng cách để hết lóe), Fresnel, phản chiếu bầu trời + phản chiếu vật xung quanh (SSR), điểm chói mặt trời. Sóng chuyển động theo giờ trên timeline (bấm Play). Nước là mặt phẳng đục có màu `Color` (không có khúc xạ nhìn xuống đáy). Chỉ có ở GPU Realism; CPU và Path trace vẽ như Plane thường. Thêm Water khi đã có Terrain thì tự đặt mực nước ở khoảng 19% chiều cao địa hình.
- **Vật lý trên địa hình**: địa hình (Static) va chạm theo đúng bề mặt tam giác, vật Dynamic rơi lên đồi, trượt theo dốc đến chỗ phẳng (cần địa hình không xoay; nếu xoay thì coi như một hộp). Selftest kiểm tra: lưới hợp lệ, pháp tuyến hướng lên, bóng rơi nằm đúng trên bề mặt.
- Tệp: dòng `o|...` thêm trường cuối `water` (0/1). Mesh địa hình lưu như mọi mesh khác (kể cả khe vật liệu).
- Thử nhanh không cần giao diện: `--terrain 1` (địa hình + nước, ẩn Ground, lùi camera), `--terrain 2` (chỉ nước trong cảnh mẫu); `GK_FXMASK` (1 tắt SSR, 2 tắt AO, 4 tắt tia sáng, 8 tắt bloom) để gỡ lỗi hậu kỳ.

## Mới ở 0.23.0: vật lý thân cứng
- Chọn một vật, mục **PHYSICS** ở Inspector: **Off / Dynamic / Static**, kèm **Bounce** (độ nảy 0..1) và **Mass** (khối lượng, chỉ vật Dynamic). Bấm **Play** là các vật Dynamic rơi, nảy, trượt, chồng lên nhau và va vào vật Static; bấm **Stop** là cảnh trở về đúng như trước khi chạy. Lưu dự án lúc đang chạy vẫn ghi vị trí ban đầu.
- Collider tự suy ra từ hình: Sphere = cầu, Plane = mặt phẳng vô hạn theo hướng "lên" của nó (đặt nghiêng được thành dốc), còn Cube / Cylinder / Mesh = hộp bao theo trục thế giới (hộp không xoay khi rơi). Chưa có xoay thân cứng, khớp nối, ragdoll.
- Bộ giải: xung lực tuần tự, 6 vòng lặp, tối đa 8 bước con mỗi khung (dt/180 s), ma sát Coulomb, ngưỡng nảy để vật nghỉ không rung, vật gần đứng yên 0.35 s thì ngủ. Phát cùng lúc với hoạt họa (vật Dynamic lấy vị trí từ vật lý, không từ keyframe).
- Tệp: dòng `o|...` thêm 3 trường cuối `phys|bounce|mass` (thiếu = Off, 0.4, 1). Thử nhanh không cần giao diện: `--phys-demo <giây>` (Ground tĩnh, các khối còn lại thả từ trên cao).
- Selftest có thêm kiểm tra: bóng nằm yên đúng độ cao 0.5 trên sàn, hộp xếp chồng đúng 1.5, lưu/đọc trường vật lý.

## Mới ở 0.22.0
- **Metal** (ô thứ ba ở mục MATERIAL của Inspector, 0..1): kim loại không có khuếch tán, màu phản chiếu = màu gốc của vật, nên kết hợp với `Spec` cao cho kim loại bóng, `Spec` thấp cho kim loại mờ. Chỉ tác dụng ở chế độ GPU có Realism (CPU/Path trace bỏ qua); lưu trong dự án (trường cuối của dòng `o|`).
- **Depth of field** (nút ở tab Lighting): lấy nét vào vật đang chọn, không chọn thì vào khoảng cách cỡ cảnh; mờ nhoè tính theo độ sâu thật, vật nét phía trước không bị tràn màu nền. Chỉ chạy khi đứng yên (khi kéo/xoay bị tắt cho mượt) và được gom mẫu theo thời gian nên hết hạt dần. `GK_DOFA` chỉnh khẩu độ để thử.
- Sửa: tuỳ chọn dòng lệnh `--fx/--look/--dof` giờ áp sau khi cảnh nạp xong (trước đó bị cảnh mới ghi đè).

## Mới ở 0.21.0: dựng hình siêu thực (chế độ GPU)
Bật/tắt bằng nút **Realism** ở tab *Lighting* (hoặc `--fx 0/1`, `GK_FX=0` để tắt hẳn). Mã ở `gk_fx.h`; thiếu tính năng GL thì tự về đường GPU cũ.
- **PBR thật**: BRDF GGX + Smith + Fresnel (có tính độ nhám), `Spec` là độ bóng; thêm biến thiên vi mô theo toạ độ thế giới để bề mặt trơn không còn "nhựa".
- **Ánh sáng bầu trời thật (IBL)**: bầu trời Sky/Sun height được nén thành SH9 (ánh sáng khuếch tán) + bản đồ môi trường có mip (phản chiếu theo độ nhám); đổi Sun height / preset là cả cảnh đổi màu theo. Màu nắng và màu sương lấy từ bầu trời.
- **Bóng mềm PCSS** (bản đồ bóng 2048², tìm vật cản rồi lọc theo độ rộng vùng nửa tối): bóng sắc ở chân vật, mềm dần khi xa vật cản. Có thêm **bóng tiếp xúc** trong không gian màn hình.
- **AO theo đường chân trời** chỉ áp lên ánh sáng gián tiếp (không làm tối phần nắng trực tiếp), màu theo albedo (bounce giả).
- **Phản chiếu trong màn hình (SSR)** cho bề mặt bóng (`Spec` cao), phần bầu trời đã có trong IBL nên không bị cộng đôi.
- **Phơi sáng tự động trên GPU** (không đọc ngược về CPU), **bloom** 5 mức, **tia sáng mặt trời** (god rays) xuyên qua khe giữa các vật, **ACES + look** (Cinematic / Natural / Vivid / Neutral), sRGB chuẩn, dither chống sọc màu. Chỉnh **EV** bằng nút - / +.
- **Gom mẫu khi đứng yên (siêu lấy mẫu theo thời gian)**: dừng thao tác thì editor tự vẽ thêm tối đa 24 khung lệch dưới điểm ảnh rồi lấy trung bình: mép sạch hơn MSAA, AO/bóng hết nhiễu, hội tụ dần như path tracing nhưng chỉ tốn vài khung. Đang kéo/xoay thì chạy bản nhẹ (không SSR, ít mẫu AO) để giữ mượt.
- **Tối ưu**: lượt vẽ trước ghi độ sâu nên lượt PBR nặng chỉ tô đúng điểm ảnh nhìn thấy (không vẽ thừa); giải MSAA ở HDR bằng nén bức xạ đảo được (không loá/răng cưa ở highlight); AO/bloom lọc theo độ sâu; độ phân giải bóng tăng gấp đôi.
- Biến môi trường: `GK_FXN=n` (số khung gom mẫu khi xuất ảnh/video, mặc định 12), `GK_FXDEBUG=1` (in lỗi GL từng lượt), `GK_FXLOW=1` (ép bản nhẹ).
- Cài đặt Realism lưu trong dự án (dòng `fx|...` trong `SCEN`, xem FORMAT.md).
- Chưa có (so với engine game): TAA theo chuyển động, DoF, motion blur, mây thể tích trong cảnh (mây vẫn chỉ ở nền trời), GI thật (dùng path tracer cho việc đó).

## Mới ở 0.18.3
- Sửa mây bị nhiễu khi xoay nhanh: lưới mây mịn hơn (1/3 thay vì 1/5), nhiều bước hơn và bỏ jitter ngẫu nhiên khi đang chuyển động nên hình ổn định, không còn lốm đốm.

## Mới ở 0.18.2
- **Đo thật rồi sửa đúng chỗ nghẽn**: bầu trời + mây tính bằng CPU chiếm phần lớn thời gian mỗi khung. Khi đang xoay/kéo, trời tính theo lưới thưa 4x4 rồi nội suy, mây dựng ở chất lượng thấp (nhanh hơn ~6 lần); đứng yên vẽ đủ chi tiết như cũ (`GK_SKYHQ=1` để luôn full chất lượng).
- **Đường nhanh khi chỉ xoay camera**: không vẽ lại các bảng UI, chỉ vẽ lại khung 3D và chỉ tải phần khung 3D lên màn hình (`GK_NOFAST=1` để tắt).
- **Chế độ đo**: `GK_SPIN=1 ./gk-keyfl-editor` tự xoay camera và in mỗi giây: FPS, thời gian ui_draw / viewport / sky / 3D / upload. Gửi mình dòng này nếu vẫn lag.

## Mới ở 0.18.1
- **Hết vỡ hạt khi xoay nhanh ở GPU**: giảm độ phân giải thích ứng chỉ còn cho rasterizer CPU; GPU luôn vẽ đủ nét.
- **240 FPS thật**: tắt vsync, giữ nhịp đúng 240 khung/giây (`GK_FPS=144` để đổi, `GK_VSYNC=1` để bật vsync); thanh trạng thái hiện FPS đo thực tế.
- Ghép ảnh GPU chạy đa luồng; khi đang xoay không chép bộ đệm khung nhìn.

## Mới ở 0.19.0: bay camera kiểu Unity
- **Giữ chuột phải** + **W/A/S/D** = tới / trái / lùi / phải theo hướng nhìn, **Q/E** = xuống / lên, **Shift** = nhanh gấp 3.
- Giữ chuột phải rồi **lăn chuột** = đổi tốc độ bay (x0.1 .. x20). Phải GIỮ chuột phải mới bay (giống Unity); thả chuột phải thì W/E/R/... trở lại là phím tắt công cụ như cũ.
- Mây nay là cubemap dựng dần (xoay camera tới đâu cũng nét).

## Mới ở 0.18.0: bầu trời + mây siêu thực
- **Khí quyển vật lý** (`gk_sky.h`): tán xạ Rayleigh + Mie + ozone. Màu trời, quầng sáng quanh mặt trời, hoàng hôn, chạng vạng đều tự ra theo **Sun height**; tự chỉnh phơi sáng + tone map ACES + dither (hết sọc màu).
- **Mây tích 3D thể tích**: ray-march, đáy phẳng / đỉnh bồng, tán xạ nhiều lần, viền bạc, mây nhuộm đỏ/cam lúc hoàng hôn, mây ti kéo sợi ở trên cao, trôi theo thời gian phát. Nút **Clouds** 0-100% đổi độ phủ.
- Preset: **Day** (trời trong), **Sunset** (bụi nhiều, nút tự hạ mặt trời thấp), **Night** (Mặt Trăng, sao, Ngân Hà, mây dưới trăng), **Overcast** (mây phủ xám). Sương mù của cảnh giờ lấy màu chân trời của trời.
- Hiệu năng: mây dựng ở độ phân giải thấp, có bộ nhớ đệm (đứng yên / sửa vật thể không dựng lại), đa luồng, tự giảm chất lượng khi kéo/xoay. Xuất PNG/video dùng chất lượng cao.
- Dòng lệnh thử nhanh: `--sky 0..3 --clouds 0..100 --sun yaw độ_cao`.

## Mới ở 0.17.0
- **Giảm lag mạnh tay cho mô hình nặng** (bộ dựng CPU; hình ra giống hệt trước, đã so từng điểm ảnh):
  - *Loại mặt sau cho mesh kín*: lần đầu gặp một mesh ≥ 1500 tam giác, editor hàn các đỉnh trùng vị trí, kiểm tra mỗi cạnh có đúng một cạnh đối ngược (mesh kín, hướng nhất quán) rồi xác định chiều ngoài theo dấu thể tích từng mảnh. Tam giác quay lưng camera bị bỏ trước khi tính pháp tuyến / cắt / tô — gần một nửa việc. Tự tắt khi: mesh hở, có texture cắt alpha (lá cây...), camera nằm trong hộp bao của vật, đang ở Edit Mode, hoặc mesh đang skin. Mesh > 1 triệu tam giác không phân tích (tránh tốn RAM).
  - *Bỏ tam giác nhỏ hơn một điểm ảnh* (không phủ tâm điểm ảnh nào) ngay sau khi chiếu.
  - *Độ phân giải thích ứng khi kéo/xoay*: thay vì chỉ 1/2, tự chọn 1/2, 1/3 hoặc 1/4 theo thời gian dựng của khung nét (>22 ms → 1/2, >55 ms → 1/3, >110 ms → 1/4) và tinh chỉnh để bám ~16 ms; thanh trạng thái hiện `(1/3)`… Dừng kéo là nét lại ngay.
  - Đo thử bằng `./gk-keyfl-editor-headless --bench --heavy N --snap x 1280 720` (thêm N torus Subdivision 2): N=16 từ 73 → 36 ms/khung, N=48 từ 153 → 67 ms/khung (1 luồng). Đặt `GK_NOCULL=1` để tắt hai kiểu loại bỏ khi cần so sánh.
- **Easing theo từng keyframe + tay cầm Bezier** (tab *Graph*, bảng bên phải): chọn một keyframe (bấm điểm trên đường cong, hoặc để đầu phát ngay sau key) rồi chọn kiểu chuyển động cho đoạn *từ key đó tới key kế*: Auto (theo nút Smooth/Linear chung), Linear, Constant (giữ giá trị rồi nhảy), Smooth, Ease In, Ease Out, Ease In-Out, Bounce, Back (vọt nhẹ rồi về) và **Bezier**. Với Bezier, kéo hai tay cầm xanh lá / xanh dương trong ô xem trước (giống `cubic-bezier` của CSS; giữ Ctrl để hít bước 0,05). Easing áp dụng cho cả Position/Rotation/Scale của đoạn đó, hoàn tác được, lưu trong dự án (dòng `k|...` có thêm `|kiểu|x1|y1|x2|y2`; tệp cũ mở bình thường, mọi đoạn là Auto).
- **Tự lưu dự phòng**: mỗi 60 giây, nếu cảnh đã thay đổi, editor ghi `<tên>.autosave.gkproj` cạnh tệp dự án (không đè tệp chính). Mất điện / treo máy thì mở tệp này để lấy lại.
- Mở dự án bằng dòng lệnh mà có bản autosave mới hơn thì thanh trạng thái báo; bấm tệp `.autosave.gkproj` trong tab Asset để mở.
- Sửa cảnh báo biên dịch ở nút tốc độ phát.

## Mới ở 0.16.0: các tính năng kiểu Blender
- **Edit Mode** (`Tab` hoặc nút *Edit*): sửa trực tiếp mesh. Chọn đỉnh / cạnh / mặt (`1` `2` `3`, Shift+click để thêm, `A` chọn tất cả). `G` `S` `R` di chuyển / co giãn / xoay (gõ `X` `Y` `Z` để khoá trục, giữ Ctrl để snap), `E` extrude (kéo dọc pháp tuyến), `I` inset, `B` bevel đỉnh (kéo sang phải để tăng độ rộng), `X` xoá. Click / Enter xác nhận, Esc / chuột phải huỷ, Ctrl+Z / Ctrl+Y hoàn tác trong Edit Mode. Cube, Sphere, Plane, Cylinder tự chuyển thành Mesh khi vào Edit Mode. Mesh được hàn đỉnh trùng vị trí khi vào (UV và vật liệu giữ nguyên).
- **Primitive mới**: Cone, Torus (menu Add), Camera, Bone.
- **Modifier không phá huỷ** (tab *Modifiers*): Subdivision (0-3 mức, kiểu Loop), Mirror X/Y/Z, Array (số bản + khoảng cách XYZ). Thứ tự áp dụng: Skin > Mirror > Array > Subdivision. *Apply modifiers* nướng kết quả thành mesh thật.
- **Chế độ hiển thị** (`Z`): Wireframe / Solid / Material. **Camera view** (`C`): nhìn qua đối tượng Camera. **Split** (`V`): chia đôi khung, bên phải xem thêm Top / Front / Right / Camera (chỉ để xem, bấm vào đó vẫn chọn được đối tượng).
- **Graph Editor** (tab *Graph*): đường cong keyframe của đối tượng đang chọn theo nhóm Position / Rotation / Scale. Kéo điểm để đổi giá trị, Shift+kéo để đổi cả thời gian, bấm vào nền để tua. Tab *KeyFLame* chính là Dope Sheet.
- **Armature**: *Add Bone* (nối thành chuỗi bằng Parent), chọn mesh rồi *Bind to bones* (tự tính trọng số theo khoảng cách, tối đa 4 xương / đỉnh); xoay xương (hoặc đặt keyframe cho xương) thì mesh biến dạng theo.
- **Sky** (tab *Lighting*): bầu trời theo hướng nhìn với 4 preset (Day, Sunset, Night có sao, Overcast), đĩa mặt trời + quầng sáng đi theo hướng đèn mặt trời, bật/tắt được. Lưu trong tệp (`light|...`). **Mây** (nút Clouds - / + trong tab Lighting, 0–100%): mây thủ tục trôi nhẹ theo thời gian phát, tô màu theo preset. Path tracer dùng chính bầu trời này làm ánh sáng môi trường (màu và hướng sáng theo preset, màu nắng theo độ cao mặt trời); mây chỉ là nền.
- Phím đổi: `Tab` giờ là Edit Mode; chọn đối tượng kế / trước là `]` / `[`.
- Chưa có (so với Blender): bevel theo cạnh, edge loop / knife, vertex weight tự vẽ, tay cầm Bezier trong Graph Editor, chia 4 khung độc lập có thao tác riêng, UV khi Subdivision (UV được nội suy; texture vẫn giữ).

## Mới ở 0.15.0: gizmo mới, snap, kéo keyframe
- **Phát lại**: nút Loop / Once / PingPong và nút tốc độ 0.25x–2x trên thanh KeyFLame.
- **Góc nhìn nhanh**: phím **1** trước, **2** phải, **3** trên, **4** phối cảnh (camera lướt tới).
- **Thao tác nhanh**: **Tab** / Shift+Tab chọn đối tượng kế / trước, **H** ẩn/hiện, **Ctrl+C / Ctrl+V** sao chép / dán tư thế (vị trí, xoay, co giãn).
- **Auto key** (nút "Auto" ở thanh KeyFLame, phím **A**): bật thì viền viewport đỏ; kéo gizmo, kéo ô số hoặc đẩy bằng phím mũi tên đều tự ghi keyframe tại vị trí đầu phát.
- **Đường đi chuyển động**: đối tượng đang chọn có từ 2 keyframe trở lên thì viewport vẽ đường đi nét đứt, chấm tại mỗi keyframe.
- **Phím mới**: mũi tên đẩy đối tượng (Shift ×4, Ctrl tinh), PgUp/PgDn lên xuống; `,` `.` lùi/tiến một khung hình; Home/End về đầu/cuối timeline.
- **Bảng "What's new"**: tự hiện khi mở editor (bấm bất kỳ đâu để đóng), mở lại bằng Help > What's new.
- **Gizmo ba trục mới** (W / E / R): *Move* có mũi tên, ô tâm kéo theo mặt phẳng màn hình và ba ô mặt phẳng XY/XZ/YZ; *Rotate* là ba vòng xoay (nửa gần sáng, nửa xa mờ), kéo dọc vòng để xoay đúng hướng; *Scale* có đầu hình khối, kéo ô tâm để co giãn đều. Rê chuột vào tay nắm thì sáng lên.
- **Snap khi kéo gizmo**: giữ **Ctrl** để hít vào bước (xoay 15°, di chuyển 0,25, co giãn 0,1). Khi kéo có khung hiển thị giá trị Pos/Rot/Scale ngay trong viewport.
- **Kéo keyframe trên timeline**: nhấn giữ hình thoi rồi kéo sang thời điểm khác (hít theo khung hình, không đè lên key khác của cùng đối tượng; Ctrl+Z hoàn tác).
- **Chú thích nút**: rê chuột giữ yên nửa giây trên nút thanh công cụ / timeline để xem tên và phím tắt.

## Nâng cấp path tracer
- **Ánh sáng bầu trời thật**: tia thoát ra ngoài lấy màu từ bản đồ môi trường dựng từ mô hình khí quyển của Sky (Day / Sunset / Night / Overcast), thanh Ambient chỉ chỉnh độ sáng. Màu nắng đổi theo preset (hoàng hôn ngả cam).
- **Vật liệu**: highlight GGX + Fresnel thay cho Blinn giả, phản chiếu gián tiếp lấy mẫu theo GGX, năng lượng diffuse/spec cân bằng.
- **Ít nhiễu hơn**: hash PCG thay cho hash tuyến tính cũ (hết vân), mẫu pixel/hướng bật đầu dùng dãy R2 xoay riêng từng pixel nên hội tụ nhanh hơn, Russian roulette, 4 lần nảy, kẹp riêng phần ánh sáng gián tiếp để bớt chấm sáng mà không cắt highlight.

- **Mượt khi thao tác (kiểu Unity)**: đang kéo/xoay/phát hoạt ảnh thì khung 3D vẽ bằng raster GPU, dừng tay mới path trace tích luỹ (`GK_PT_LIVE=1` để path trace cả lúc kéo). BVH dựng ở luồng nền nên không đứng hình (cảnh ~270 nghìn tam giác tốn ~0,36 s mỗi lần đổi, trước đây chặn cả giao diện). Đang tích luỹ mẫu thì bỏ vẽ raster/bóng thừa, tự nhồi nhiều mẫu mỗi khung theo ngân sách ~12 ms, số lượt khử nhiễu giảm dần khi đủ mẫu.
- **Mây nhẹ hơn ~4,7 lần**: cubemap mây giảm 1024² → 512² (mây mềm nên gần như không khác, sai lệch <1/255 ở đỉnh đầu), ô dựng 32 px để mỗi khung chỉ gánh ~10 ms. Dựng đầy đủ từ 32,8 s xuống 7,0 s trên 1 nhân (đa nhân chia thêm). Muốn nét hơn: biên dịch với `-DCM_R=768 -DCM_T=48`.
- **Kéo nắng / ± Cloud rồi xoay camera không còn lag**: cubemap mây cũ được giữ làm bản dự phòng; trong lúc dựng bản mới, ô nào chưa xong lấy từ bản cũ nên xoay camera chỉ tốn vài lần đọc texel, mây cập nhật dần từng ô sau khi thả tay (đang kéo thì mây giữ nguyên, bầu trời vẫn đổi theo). Lần đầu bật mây (chưa có bản cũ) dùng buffer thô rẻ. LUT khí quyển (sk_build) chạy đa luồng.
- **Tone mapping ACES** (như Unity) cho path trace: tương phản và vùng sáng tự nhiên hơn. `GK_TONEMAP=0` để tắt.

## Mới ở 0.14.0: mượt hơn và có chuyển động
- **Camera mượt**: xoay / di chuyển / zoom đều lướt theo đích (không giật từng nấc). Thả chuột khi đang xoay thì camera còn **quán tính** rồi dừng êm. **Frame** (F) và **Reset view** (0) lướt tới thay vì nhảy; nhập FBX cũng lướt tới mô hình. Cảnh 2D: lăn chuột **zoom quanh con trỏ**; touchpad lăn nhẹ thì zoom nhẹ.
- **Hoạt ảnh keyframe cong**: nút **Smooth / Linear** ở thanh KeyFLame (phím **M**). Smooth dùng nội suy khối kiểu Fritsch-Carlson (vận tốc liên tục, không vọt lố, vào/ra êm ở hai đầu); Linear là kiểu cũ. Lựa chọn được lưu trong dự án (`anim|thời_lượng|nội_suy`); dự án cũ mở ra mặc định Smooth. Trên timeline có thêm thanh nối các keyframe của mỗi đối tượng.
- **Giao diện có chuyển động**: nút đổi màu mềm khi rê chuột / nhấn / bật, menu thả xuống mờ dần và trượt nhẹ, hộp thoại Create project mờ + phóng nhẹ khi mở/đóng, tab trượt viền chọn và nội dung mờ vào, hàng Hierarchy sáng dần khi chọn, công tắc Active trượt, ô số đổi viền mềm, thông báo ở thanh trạng thái trượt/mờ, nhãn Playing có chấm nhấp nháy.
- Mọi hiệu ứng chỉ chạy trong cửa sổ; khi không có cửa sổ (`--snap`, `--anim`, `--video`, `--selftest`) kết quả vẫn y như trước. Khi đứng yên editor vẫn không vẽ lại (không tốn CPU).

## Mới ở 0.13.0: khử nhiễu và xuất video
- **Khử nhiễu path trace** (mặc định bật; phím **N** hoặc Win → Denoise path trace; `GK_DENOISE=0` để tắt). Ít mẫu thì lọc mạnh, càng nhiều mẫu lọc càng nhẹ. Đổi lại, chi tiết bóng/phản chiếu nhỏ có thể hơi mờ khi còn ít mẫu.
- **Xuất video MP4**: File → Export video (MP4), ghi cạnh tệp `.gkproj`; dòng lệnh `--video out.mp4 [rộng cao] project.gkproj`. Cần `ffmpeg`. Có `libx264` thì dùng, không thì dùng `mpeg4`. Cửa sổ đứng cho đến khi xuất xong.

## Mới ở 0.12.0: bóng đèn điểm và normal map
- **Bóng đèn điểm** ở chế độ GPU: 4 đèn đầu tiên đổ bóng (bật/tắt bằng nút Shadows). Path trace đổ bóng cho cả 8 đèn. CPU chưa có.
- **Normal map** ở cả 3 chế độ: lấy theo liên kết `NormalMap` (hoặc `Bump` trỏ tới ảnh tên *normal*/*nrm*) trong FBX, nếu không có thì đoán theo tên (`x_baseColor` → `x_normal`). Dùng chuẩn OpenGL (xanh lá = +V); ảnh chuẩn DirectX sẽ bị lồi/lõm ngược. Lưu trong chunk `MNRM`. Model nhập từ bản cũ phải nhập lại.

## Mới ở 0.11.0: GPU và path tracing
Bấm nút trên thanh công cụ, phím **P**, hoặc Win → Render để đổi chế độ khung 3D:

| Chế độ | Mô tả |
|---|---|
| **CPU** | rasterizer phần mềm như cũ |
| **GPU** | OpenGL 3.3: cùng kiểu ánh sáng/bóng/texture với CPU, MSAA 4x |
| **Path trace** | bóng mềm, ánh sáng dội, đèn điểm có đổ bóng; hình nhiễu lúc đầu rồi mịn dần khi đứng yên (tối đa 512 mẫu) |

- Nếu một khung 3D mất hơn ~22 ms, lúc kéo/xoay/zoom/phát hoạt ảnh khung 3D vẽ ở nửa độ phân giải (hơi răng cưa), đứng yên thì nét lại. Góc dưới phải hiện chế độ đang chạy và số ms mỗi khung.
- Khi mở cửa sổ, editor tự chọn GPU nếu có; nếu chỉ có OpenGL giả lập (llvmpipe) hoặc không có OpenGL thì dùng CPU.
- Ép chế độ: `--render cpu|gpu|pt` hoặc `GK_RENDER=...`. Số mẫu khi xuất PNG/hoạt ảnh bằng path trace: `GK_SPP` (mặc định 64).
- Chỉ khung 3D dùng GPU; giao diện và cảnh 2D vẫn vẽ bằng CPU.
- Giới hạn của path trace: kéo/sửa vật thể phải dựng lại BVH (cảnh nhiều tam giác sẽ khựng); texture trong chế độ này là 512×512; xuất hoạt ảnh làm cửa sổ đứng đến khi xong.
- Không cần thêm thư viện lúc build (hàm OpenGL được nạp lúc chạy). Mã nằm trong `gk_gpu.h`.

## Giao diện (0.10.0)
Giao diện dạng thẻ bo góc có khoảng cách (Hierarchy, khung nhìn, Inspector, bảng dưới), icon theo loại đối tượng, công tắc, ô chọn có mũi tên.

Mở lên là hộp thoại **Create project** (mẫu **3D-LPEP** hoặc **2D-ONPN**, tên, thư mục lưu). Sau đó vào không gian làm việc:

| Khu vực | Nội dung |
|---|---|
| Menu | File (New / Open / Save / Export PNG / **Import FBX...** / **Import ZIP...** / **Export animation (PNGs)**) / Edit / Tool / Win / Run / Plugin / Help (Run, Plugin: sắp có) |
| Toolbar | công cụ Move / Rotate / Scale, Undo / Redo, Frame, Reset view |
| Hierarchy (trái) | cây đối tượng (cha/con), bật/tắt, `+` thêm đối tượng, `-` xoá |
| Khung nhìn (giữa) | cảnh 3D (camera quỹ đạo) hoặc 2D (trực giao), chọn bằng chuột, gizmo kéo trục |
| Inspector (phải) | tên, Active, Position / Rotation / Scale (kéo hoặc bấm để gõ số), hình (gồm Mesh nhập từ FBX), màu, cha |
| Bảng dưới | **Console**, **KeyFLame** (timeline hoạt ảnh keyframe), **Task manager**, **Asset** (tệp `.gkproj`/`.png`/`.fbx` cùng thư mục, bấm để mở/nhập), **Lighting** (ánh sáng 3D) |

**Điều khiển:** chuột trái chọn / kéo gizmo; chuột phải kéo để xoay (3D, giữ Shift để di chuyển) hoặc di chuyển (2D); lăn chuột để thu phóng.

| Phím | Việc | Phím | Việc |
|---|---|---|---|
| W / E / R | di chuyển / xoay / co giãn | Ctrl+Z, Ctrl+Y | hoàn tác / làm lại |
| F | nhìn vào đối tượng đang chọn | Ctrl+S / O / N | lưu / mở / mới |
| 0 | đặt lại camera | Ctrl+D, Delete | nhân đôi / xoá |
| Ctrl+E | xuất PNG khung nhìn | M | đổi nội suy Smooth / Linear |

**KeyFLame (hoạt ảnh):** chọn đối tượng, kéo đầu phát (bấm/kéo trên thước thời gian, tự hít vào keyframe), chỉnh Position/Rotation/Scale rồi bấm **+ Key** (phím `K`) để ghi keyframe; **- Key** xoá keyframe tại đầu phát; **Play/Pause** (phím cách), **Stop**, **Length** đổi thời lượng. FPS lấy từ mẫu (2D-ONPN) hoặc 30. Khi đầu phát đổi, các đối tượng có keyframe tự theo hoạt ảnh. Keyframe được hoàn tác/làm lại cùng cảnh và lưu trong `SCEN`.

**Đồ họa 3D:** tô bóng từng điểm ảnh (Phong: khuếch tán + phản chiếu), pháp tuyến mượt cho Sphere/Cylinder, ánh sáng bán cầu (trời/đất), sàn caro, sương mù theo khoảng cách, bóng đổ bằng shadow map lọc PCF (mép mềm, đổ lên cả sàn lẫn các vật khác, vật che bóng cho nhau), làm mịn mép đối tượng, la bàn trục ở góc khung nhìn. **Đèn điểm:** `+` → Light (hoặc Edit → Add Light) thêm đèn có màu, `Power` (cường độ) và `Range` (bán kính, hiện thành vòng khi chọn); tối đa 8 đèn cùng lúc, ánh sáng giảm dần theo khoảng cách, có phản chiếu (bóng đèn điểm: xem mục 0.12.0). **Vật liệu:** mỗi đối tượng có `Spec` (độ bóng) và `Glow` (tự phát sáng). Đèn và Empty bấm chọn được ngay trong khung nhìn. Tab **Lighting** chỉnh hướng và độ cao mặt trời, cường độ, ánh sáng nền, bật/tắt bóng, phản chiếu, sương mù (lưu cùng cảnh). Cảnh 2D vẽ phẳng, không dùng ánh sáng.

Chữ dùng font TrueType (ưu tiên Poppins) qua `stb_truetype.h`, gõ được tiếng Việt có dấu; không tìm thấy font thì dùng font khối 5x7.

**Nhập mô hình (FBX / ZIP):** File → Import FBX... hoặc Import ZIP..., kéo thả tệp vào cửa sổ, bấm tệp `.fbx`/`.zip` trong tab Asset, hoặc `gk-keyfl-editor --import model.zip`.
- **ZIP**: tự tìm tệp `.fbx` bên trong (nhiều tệp thì lấy tệp lớn nhất) và lấy texture ngay trong ZIP, bất kể cấu trúc thư mục lồng nhau kiểu Sketchfab (`source/…/model.fbx`, `textures/…`).
- **FBX trên đĩa**: texture được tìm theo tên tệp (không phân biệt hoa thường, chấp nhận đường dẫn Windows `C:\...\tex.png` cũ trong FBX) trong thư mục của FBX rồi lan dần lên tối đa 3 thư mục cha; nhiều tệp trùng tên thì lấy tệp gần FBX nhất / khớp đuôi đường dẫn. Cũng đọc ảnh nhúng trong FBX nhị phân.
- **Texture**: ảnh png/jpg/bmp/tga được gắn theo vật liệu (ảnh màu chính: DiffuseColor / baseColor), UV theo từng góc tam giác, nhiều vật liệu trên một mesh, mipmap, cắt theo kênh alpha cho lá/lưới. Ảnh gốc được nhúng vào `.gkproj` (chunk `TEXI`) nên tệp vẫn tự chứa; ảnh lớn hơn 1024 px được thu nhỏ để vẽ (512 px khi quá 32 ảnh). Bỏ qua specular/roughness map và độ trong suốt của vật liệu.
- Cây đối tượng FBX dựng lại thành Hierarchy (cha/con, vị trí/xoay/co giãn); mỗi mesh là một đối tượng hình **Mesh** với pháp tuyến mượt. Giới hạn: 1024 đối tượng, 512 mesh, 1,5 triệu tam giác mỗi mesh, 256 texture. Thanh trạng thái báo `TEX x/y` (nạp được / cần), `TRUNCATED`, `SOME MESHES TOO BIG`. Danh sách Hierarchy cuộn bằng con lăn chuột.

**Hiệu năng với mô hình nặng (0.10.0):** khung 3D không còn vẽ lại khi đứng yên (và khi chỉ rê chuột trên các bảng); bản đồ bóng được giữ lại khi xoay camera; tô bóng mỗi điểm ảnh đúng một lần (lượt độ sâu rồi mới tô) và chạy song song theo số lõi CPU (đặt `GK_THREADS=n` để ép số luồng); bỏ qua đối tượng/tam giác nằm ngoài khung nhìn. Đo thử: `gk-keyfl-editor-headless --import model.zip --bench --snap x 1280 720`.

**Xuất hoạt ảnh (0.9.0):** File → Export animation (PNGs) ghi chuỗi `tên_0000.png`, `tên_0001.png`... cạnh tệp `.gkproj`, đúng FPS và thời lượng của KeyFLame, lấy đúng khung nhìn hiện tại (tối đa 3600 khung), xong đầu phát về lại chỗ cũ. Dòng lệnh, không cần cửa sổ: `gk-keyfl-editor --anim out/frame [rộng cao] project.gkproj`. Ghép thành video bằng `ffmpeg -framerate 30 -i out/frame_%04d.png out.mp4`.

## Build
```
make                 # cần SDL3 dev (pkg-config sdl3)  -> ./gk-keyfl-editor
make headless test   # không cần thư viện, chạy kiểm thử lõi + cảnh + định dạng
```
**Fedora:** bấm đúp `GK-KeyFL-Editor.desktop` (lần đầu: chuột phải → Properties → Permissions → tick "Is executable"). Nó tự cài thư viện, build, tạo `GK-keyFL-editor-linux-x86_64`, tạo mục menu ứng dụng rồi mở editor. Hoặc `bash build-fedora.sh [--build-only]`.
Cần `stb_truetype.h` cạnh `gk_editor.c` (có sẵn trong kho).

## IDE trên trình duyệt
Bấm đúp `GK-IDE.desktop` (hoặc `python3 gk-ide.py`): mở trình soạn code trong trình duyệt cho thư mục này (cây file, tab, tô màu C, Ctrl+S, nút Build / Run editor, bảng Output). Chỉ nghe ở `127.0.0.1` với mã phiên ngẫu nhiên và chỉ truy cập file trong thư mục dự án; cần Python 3 (có sẵn trên Fedora). Build trong IDE cần các thư viện đã cài từ lần chạy `GK-KeyFL-Editor.desktop`.

## Tệp
`.gkproj` v1, xem [FORMAT.md](FORMAT.md). Cảnh nằm trong chunk `SCEN`, mẫu trong `TMPL`. Canvas 2D theo độ phân giải mẫu chỉ lưu thông số; xuất PNG lấy đúng khung nhìn.

Ghi chú: mẫu 3D-LPEP và 2D-ONPN dùng chung lõi cảnh. Chưa có đèn chiếu (spot), specular map, skin/animation của FBX, script, ở phiên bản này; hoạt ảnh chỉ nội suy tuyến tính. Lõi vẽ pixel cũ (lớp, bút, đổ màu, xuất PNG theo lớp) vẫn còn trong mã để kiểm thử định dạng.

## Phát hành cho hub
Tag = phiên bản (`v0.10.0`). Đính file `GK-keyFL-editor-linux-x86_64` (có chữ `linux`, hub nhận ra) vào release, hoặc dùng workflow `.github/workflows/release.yml`. File build dùng SDL3 của máy nên máy chạy cần cài SDL3. Windows/Android: chưa có.

## Trạng thái
Đã chạy thật (headless): dựng cảnh, vẽ 3D/2D, chọn đối tượng, hoàn tác, keyframe, lưu/mở cảnh, tạo project, định dạng tệp, 4key, vẽ giao diện ra ảnh (`--snap out.ppm 1280 720 [--2d | --newdlg | --newdlg2d | --menu 0..7 | --tab 0..4 | --sun độ_hướng độ_cao]`). **Chưa biên dịch/chạy với SDL3 thật** (`run_sdl`, chuột/bàn phím, hộp thoại chọn thư mục) và chưa thử `.desktop` trên KDE/GNOME thật.
