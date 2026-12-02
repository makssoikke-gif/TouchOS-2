#!/bin/sh
# Calculator logic tests (host).
set -e
cd "$(dirname "$0")/.."
mkdir -p build
gcc -std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -g -fsanitize=address,undefined \
  sim/test_logic.c src/os.c src/gfx.c src/font_data.c src/app_time.c src/app_snake.c src/app_2048.c \
  src/app_flap.c src/app_tilt.c src/app_settings.c src/app_docs.c src/app_photos.c src/app_logger.c src/ui_files.c \
  src/fat.c src/blockdev.c src/jpeg.c src/png.c src/imgsink.c sim/hal_sim.c -o build/test_logic -lm
./build/test_logic
