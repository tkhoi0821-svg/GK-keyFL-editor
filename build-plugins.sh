#!/usr/bin/env bash
# Build moi plugin trong plugins/ (*.cpp -> g++, *.c -> gcc) thanh plugins/*.so.   bash build-plugins.sh
# Viet plugin moi: xem gk_sdk.hpp (C++) hoac gk_plugin_api.h (C) va plugins/*.cpp lam mau.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
mkdir -p plugins; ok=0; fail=0; found=0
for f in plugins/*.cpp; do
    [ -f "$f" ] || continue; found=1
    command -v g++ >/dev/null || { echo "Thieu g++ (Fedora: sudo dnf install gcc-c++)"; exit 1; }
    if g++ -std=c++17 -O2 -Wall -shared -fPIC -fvisibility=hidden -I. -o "${f%.cpp}.so" "$f"; then echo "OK   ${f%.cpp}.so"; ok=$((ok+1)); else echo "LOI  $f"; fail=$((fail+1)); fi
done
for f in plugins/*.c; do
    [ -f "$f" ] || continue; found=1
    if gcc -O2 -Wall -shared -fPIC -I. -o "${f%.c}.so" "$f"; then echo "OK   ${f%.c}.so"; ok=$((ok+1)); else echo "LOI  $f"; fail=$((fail+1)); fi
done
[ "$found" = 1 ] || echo "Khong co plugins/*.cpp hoac plugins/*.c"
echo "Plugin: $ok build duoc, $fail loi.  Mo editor -> Plugin > Reload plugins, roi Run > Play (F5)."
[ "$fail" = 0 ]
