#!/usr/bin/env bash
# img.c 的离线验证：宿主机原生编译 -> 驱动落盘 -> 用生产解析器比对
#
# 纯 C：img_test_main.c（窗口替身 + USB 桩 + main）与 img.c 同编。
# 验证的是分块、描述字段、校验、预算与越界拒绝，不含 USB 与真实内存布局。
set -e
cd "$(dirname "$0")/../.."

EXE=tools/test/img_test
if command -v cc >/dev/null 2>&1; then CC=cc; else CC=gcc; fi

echo "== 编译 img.c（宿主机原生）=="
"$CC" -O1 -Wall -Wextra -DIMG_HOST_TEST -o "$EXE" \
      tools/test/img_test_main.c tools/fw/img.c
if [ -f "$EXE.exe" ]; then EXE="$EXE.exe"; fi
echo "  $EXE  $(wc -c < "$EXE") 字节"

echo "== 运行并比对 =="
python tools/test/img_check.py

echo "== UI 状态机/渲染宿主机测试 =="
UIEXE=tools/test/ui_host_test
if command -v clang >/dev/null 2>&1; then UICC=clang; else UICC="$CC"; fi
"$UICC" -DUI_HOST_TEST -I tools/fw -I tools/fw/ui -O1 -g -Wall -Wextra \
    tools/fw/logo_wide.c \
    tools/fw/ui/ui_anim.c tools/fw/ui/ui_gfx.c tools/fw/ui/ui_core.c \
    tools/fw/ui/ui_page_scope.c tools/fw/ui/ui_page_menu.c \
    tools/fw/ui/ui_page_siggen.c tools/fw/ui/ui_page_settings.c \
    tools/fw/ui/ui_page_about.c tools/test/ui_host_test.c -o "$UIEXE"
"$UIEXE"
rm -f "$UIEXE"
