#!/usr/bin/env bash
# GK KeyFL Editor - tu cai thu vien, build va chay tren Fedora.
# Bam dup GK-KeyFL-Editor.desktop (hoac: bash build-fedora.sh [--build-only] [--force] [tep.gkproj])
set -e
cd "$(dirname "$(readlink -f "$0")")"
HERE="$(pwd)"
trap 'rc=$?; if [ $rc -ne 0 ]; then echo; echo "Loi (ma $rc) - doc thong bao o tren."; read -rp "Nhan Enter de dong..." _ || true; fi' EXIT

BUILD_ONLY=0; FORCE=0; ARGS=()
for a in "$@"; do
    case "$a" in --build-only) BUILD_ONLY=1 ;; --force) FORCE=1 ;; *) ARGS+=("$a") ;; esac
done

[ -f gk_editor.c ] || { echo "Khong thay gk_editor.c trong thu muc nay."; exit 1; }

# Build lai khi NOI DUNG ma nguon doi (so sanh ma bam, khong dua vao gio sua file)
SRC_HASH="$(cat gk_editor.c gk_gpu.h gk_sky.h gk_model.h gk_edit.h gk_ui16.h gk_plugin.h gk_plugin_api.h stb_truetype.h stb_image.h 2>/dev/null | sha256sum | cut -d' ' -f1)"
OLD_HASH="$(cat .gk-build-hash 2>/dev/null || true)"
SRC_VER="GK KeyFL Editor $(grep -m1 '#define GK_VERSION' gk_editor.c | sed 's/.*"\(.*\)".*/\1/')"
BIN_VER="$(./gk-keyfl-editor --version 2>/dev/null | head -1 || true)"
echo ">> Thu muc: $HERE"
echo ">> Ma nguon: $SRC_VER   |   Ban da build: ${BIN_VER:-(chua co)}"
if [ "$FORCE" = 1 ] || [ ! -x gk-keyfl-editor ] || [ "$SRC_HASH" != "$OLD_HASH" ] || [ "$BIN_VER" != "$SRC_VER" ]; then
    need=()
    command -v gcc >/dev/null        || need+=(gcc)
    command -v pkg-config >/dev/null || need+=(pkgconf-pkg-config)
    pkg-config --exists sdl3 2>/dev/null || need+=(SDL3-devel)
    if [ ${#need[@]} -gt 0 ]; then
        echo ">> Cai: ${need[*]} (co the hoi mat khau)"
        sudo dnf install -y "${need[@]}" || { echo "Cai that bai (can Fedora co goi SDL3-devel)."; exit 1; }
    fi
    if [ ! -f stb_truetype.h ]; then
        echo ">> Tai stb_truetype.h..."
        curl -fsSL -o stb_truetype.h https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h || { rm -f stb_truetype.h; echo "   (khong tai duoc - se dung font chu khoi)"; }
        SRC_HASH="$(cat gk_editor.c gk_gpu.h gk_sky.h gk_model.h gk_edit.h gk_ui16.h gk_plugin.h gk_plugin_api.h stb_truetype.h stb_image.h 2>/dev/null | sha256sum | cut -d' ' -f1)"
    fi
    if [ ! -f stb_image.h ]; then
        echo ">> Tai stb_image.h (de nap texture)..."
        curl -fsSL -o stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h || { rm -f stb_image.h; echo "   (khong tai duoc - se khong co texture)"; }
        SRC_HASH="$(cat gk_editor.c gk_gpu.h gk_sky.h gk_model.h gk_edit.h gk_ui16.h gk_plugin.h gk_plugin_api.h stb_truetype.h stb_image.h 2>/dev/null | sha256sum | cut -d' ' -f1)"
    fi
    fc-list 2>/dev/null | grep -qi poppins || sudo dnf install -y google-poppins-fonts >/dev/null 2>&1 || true

    command -v ffmpeg >/dev/null || sudo dnf install -y ffmpeg-free || true   # xuat video MP4 (khong bat buoc)
    CFLAGS="-O2 -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-unused-variable"
    rm -f gk-keyfl-editor gk-keyfl-editor-headless .gk-build-hash   # bo ban cu de khong chay nham
    echo ">> Kiem thu loi..."
    gcc $CFLAGS -pthread -o gk-keyfl-editor-headless gk_editor.c -lm -ldl
    ./gk-keyfl-editor-headless --selftest
    echo ">> Build ban co cua so..."
    gcc $CFLAGS -DGK_SDL3 -pthread -o gk-keyfl-editor gk_editor.c $(pkg-config --cflags --libs sdl3) -lm -ldl
    echo "$SRC_HASH" > .gk-build-hash
else
    echo ">> Ma nguon khong doi, dung ban da build (them --force de build lai)."
fi
# Plugin C/C++ (plugins/*.cpp, *.c -> *.so). Loi plugin khong lam hong editor.
command -v g++ >/dev/null || sudo dnf install -y gcc-c++ >/dev/null 2>&1 || true
bash build-plugins.sh || echo ">> (mot so plugin build loi - editor van chay binh thuong)"
NEW_VER="$(./gk-keyfl-editor --version 2>/dev/null | head -1)"
echo ">> Phien ban dang chay: $NEW_VER"
[ "$NEW_VER" = "$SRC_VER" ] || { echo "Loi: ban build ($NEW_VER) khong khop ma nguon ($SRC_VER)."; exit 1; }

# Ban de dua len GitHub Releases cho Hub (ten phai co chu "linux", khong dau cach)
cp -f gk-keyfl-editor GK-keyFL-editor-linux-x86_64
chmod +x GK-keyFL-editor-linux-x86_64

# Tao muc trong menu ung dung (mo sau nay khong can terminal)
APPS="$HOME/.local/share/applications"; mkdir -p "$APPS"
cat > "$APPS/gk-keyfl-editor.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=GK KeyFL Editor
Comment=Scene editor for GK KeyFL
Exec="$HERE/gk-keyfl-editor"
Path=$HERE
Icon=applications-graphics
Terminal=false
Categories=Graphics;Development;
DESK
if [ -f gk-ide.py ]; then
cat > "$APPS/gk-keyfl-ide.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=GK IDE (browser)
Comment=Edit and build GK KeyFL Editor in the browser
Exec=python3 "$HERE/gk-ide.py"
Path=$HERE
Icon=applications-development
Terminal=true
Categories=Development;
DESK
fi

echo ">> Da tao: $HERE/GK-keyFL-editor-linux-x86_64  (dung file nay dua len Releases)"
[ "$BUILD_ONLY" = 1 ] && exit 0
echo ">> Dang mo editor..."
trap - EXIT
exec ./gk-keyfl-editor "${ARGS[@]}"
