#!/bin/sh
# Host build of the OS + apps with sanitizers (no Pico SDK needed).
set -e
cd "$(dirname "$0")/.."
SRC="src/os.c src/gfx.c src/font_data.c src/app_time.c src/app_tools.c src/app_snake.c src/app_2048.c src/app_flap.c src/app_tilt.c src/app_settings.c
     src/app_docs.c src/app_photos.c src/app_logger.c src/ui_files.c src/fat.c src/blockdev.c src/jpeg.c src/png.c src/imgsink.c
     sim/hal_sim.c sim/sim_main.c"
FLAGS="-std=c11 -Wall -Wextra -Wno-unused-parameter -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
mkdir -p build
gcc $FLAGS $SRC -o build/sim -lm
echo "built build/sim"
