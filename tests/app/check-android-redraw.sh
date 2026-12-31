#!/bin/sh
set -eu
mkdir -p "$1"
sh tools/launcher-fonts.sh "$1"
"${CXX:-c++}" -std=c++20 -O1 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
  -D__ANDROID__ -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DROMTOOL_NO_MAIN \
  -Iapp/jni -Iruntime/pica -Iruntime/pica/replay -Iromtool/src -Itools/linux/vulkan \
  -I"$1" tests/app/t_android_redraw.cpp app/linux/text.cpp app/linux/launcher.cpp \
  -Wl,--gc-sections -o "$1/check"
"$1/check"
