# Giấy phép bên thứ ba

| Thành phần | Giấy phép | Ghi chú |
|---|---|---|
| Mã nguồn GK KeyFL Editor | MIT | xem LICENSE |
| SDL3 | zlib | liên kết khi build có cửa sổ |
| Poppins Regular/Bold (nhúng trong `gk_fonts.h`) | SIL OFL 1.1 | © 2020 The Poppins Project Authors (https://github.com/itfoundry/Poppins). Không được bán riêng font. Kèm bản OFL khi phát hành. |
| `gk_font.h` (bộ rasterize TrueType) | MIT | lấy từ hub GK KeyFL |

Chữ có dấu tiếng Việt mà Poppins thiếu được vẽ bằng font hệ thống (Noto Sans / DejaVu / Roboto / Segoe UI) nếu tìm thấy; font hệ thống không được nhúng.
