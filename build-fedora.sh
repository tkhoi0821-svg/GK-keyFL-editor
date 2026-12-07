#!/usr/bin/env bash
# GK KeyFL Editor - tu cai thu vien, build va chay tren Fedora.
# Dat file nay cung thu muc voi gk_editor.c roi chay:  bash build-fedora.sh
set -e
cd "$(dirname "$(readlink -f "$0")")"

[ -f gk_editor.c ] || { echo "Khong thay gk_editor.c trong thu muc nay."; exit 1; }

need=()
command -v gcc >/dev/null        || need+=(gcc)
command -v pkg-config >/dev/null || need+=(pkgconf-pkg-config)
pkg-config --exists sdl3 2>/dev/null || need+=(SDL3-devel)
if [ ${#need[@]} -gt 0 ]; then
    echo ">> Cai: ${need[*]}"
    sudo dnf install -y "${need[@]}" || { echo "Cai that bai (can Fedora co goi SDL3-devel)."; exit 1; }
fi

# Font that: can stb_truetype.h (tu tai neu thieu) va font Poppins (tuy chon, khong co thi dung font he thong)
if [ ! -f stb_truetype.h ]; then
    echo ">> Tai stb_truetype.h..."
    curl -fsSL -o stb_truetype.h https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h || { rm -f stb_truetype.h; echo "   (khong tai duoc - se dung font chu khoi)"; }
fi
fc-list 2>/dev/null | grep -qi poppins || sudo dnf install -y google-poppins-fonts >/dev/null 2>&1 || true

CFLAGS="-O2 -Wall -Wno-misleading-indentation -Wno-unused-function"

echo ">> Kiem thu loi..."
gcc $CFLAGS -o gk-keyfl-editor-headless gk_editor.c -lm
./gk-keyfl-editor-headless --selftest

echo ">> Build ban co cua so..."
gcc $CFLAGS -DGK_SDL3 -o gk-keyfl-editor gk_editor.c $(pkg-config --cflags --libs sdl3) -lm

# Ban de dua len GitHub Releases cho Hub (ten phai co chu "linux", khong dau cach)
cp -f gk-keyfl-editor GK-keyFL-editor-linux-x86_64
chmod +x GK-keyFL-editor-linux-x86_64
echo ">> Da tao: $(pwd)/GK-keyFL-editor-linux-x86_64  (dung file nay dua len Releases)"

[ "${1:-}" = "--build-only" ] && exit 0
echo ">> Dang chay editor..."
exec ./gk-keyfl-editor "$@"
