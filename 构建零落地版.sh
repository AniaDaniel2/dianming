#!/usr/bin/env bash
# 一键构建「零落地版」：交叉编译启动器 + 追加 HTML 载荷
# Ubuntu/Debian 需先装：sudo apt install gcc-mingw-w64-i686 mingw-w64-i686-dev
set -e
cd "$(dirname "$0")"

CC=${CC:-i686-w64-mingw32-gcc}
MINGW_INC=${MINGW_INC:-/usr/share/mingw-w64/include}
HTML=${HTML:-../点名表优化版.html}
OUT=${OUT:-../机电班级随机点名系统_零落地版.exe}

echo "[1/2] 编译启动器：$CC"
"$CC" -Os -s -mwindows -static -fno-ident \
    ${MINGW_INC:+-I"$MINGW_INC"} \
    零落地版启动器.c -o 启动器.exe \
    -lws2_32 -lshell32 -luser32 -lgdi32

echo "[2/2] 追加 HTML 载荷"
python3 追加载荷.py 启动器.exe "$HTML" "$OUT"

echo "完成：$OUT"
