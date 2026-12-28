#!/bin/sh
set -eu
mkdir -p "$1"
"${CXX:-c++}" -std=c++20 -O1 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
  -D__ANDROID__ -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DOKARINA_VK_DISPLAY -DROMTOOL_NO_MAIN \
  -Iapp/jni -Iruntime/pica -Iruntime/pica/replay -Iromtool/src -Itools/linux/vulkan \
  tests/app/t_android_redraw.cpp app/linux/text.cpp -Wl,--gc-sections -o "$1/check"
"$1/check"
