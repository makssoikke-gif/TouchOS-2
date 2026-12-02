cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico CACHE STRING "Board type")   # generic RP2040 board definition; pins come from src/board.h
include(pico_sdk_import.cmake)

project(touchos C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# The Waveshare board has 16 MB of flash (the "pico" board definition assumes 2 MB).
# Layout (see src/board.h): firmware < 1 MB | settings sector at 1 MB | FAT volume (8 MB) at 2 MB.
add_compile_definitions(PICO_FLASH_SIZE_BYTES=16777216)

pico_sdk_init()

if (NOT TARGET tinyusb_device)
    message(FATAL_ERROR "TinyUSB not found. In the Pico SDK run: git submodule update --init lib/tinyusb")
endif()

add_executable(touchos
    src/main.c
    src/hal_pico.c
    src/usb_msc.c
    src/usb_descriptors.c
    src/os.c
    src/gfx.c
    src/font_data.c
    src/blockdev.c
    src/fat.c
    src/ui_files.c
    src/jpeg.c
    src/png.c
    src/imgsink.c
    src/app_time.c
    src/app_tools.c
    src/app_snake.c
    src/app_2048.c
    src/app_flap.c
    src/app_tilt.c
    src/app_docs.c
    src/app_photos.c
    src/app_logger.c
    src/app_settings.c
)

target_include_directories(touchos PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)   # tusb_config.h
target_compile_options(touchos PRIVATE -Wall -Wextra -Wno-unused-parameter)

target_link_libraries(touchos
    pico_stdlib
    pico_unique_id
    hardware_spi
    hardware_i2c
    hardware_dma
    hardware_pwm
    hardware_adc
    hardware_flash
    hardware_sync
    tinyusb_device
    m
)

pico_enable_stdio_usb(touchos 0)    # the USB port is a mass-storage drive, not a serial console
pico_enable_stdio_uart(touchos 0)
pico_add_extra_outputs(touchos)     # touchos.uf2
