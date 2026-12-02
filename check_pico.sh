#!/bin/sh
# Syntax/type check of the Pico-only sources against API stubs (catches typos; the real build needs the Pico SDK + TinyUSB).
set -e
cd "$(dirname "$0")/.."
for f in hal_pico usb_msc usb_descriptors; do
  gcc -std=c11 -Wall -Wextra -fsyntax-only -Isim/pico_stubs -Isrc src/$f.c
  echo "$f.c: syntax ok against stubs"
done
