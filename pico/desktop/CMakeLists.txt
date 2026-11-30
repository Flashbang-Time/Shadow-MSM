# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.13)
if(NOT PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}")
endif()
if(NOT PICO_SDK_PATH)
    message(FATAL_ERROR "Set PICO_SDK_PATH to the pinned Pico SDK 1.5.1 checkout")
endif()
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(shadow_desktop C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()
add_executable(shadow_desktop main.c sdio_transport.c adc_probe.c adc_probe_stats.c
    ../../desktop/desktop_protocol.c ../../desktop/desktop_scene.c ../../desktop/desktop_io.c
    ../sdio_echo/common/card.c ../sdio_cmd5/common/probe.c ../../protocol/shadow_link.c
    ../usb_display/common/protocol.c ../usb_display/common/scene.c ../usb_display/firmware/usb_descriptors.c)
target_include_directories(shadow_desktop PRIVATE ../../desktop ../../protocol ../sdio_echo/common
    ../sdio_cmd5/common ../sdio_cmd5/firmware ../usb_display/common ../usb_display/firmware)
target_compile_definitions(shadow_desktop PRIVATE SHADOW_ECHO_CARD=1 SHADOW_DESKTOP=1
    PICO_STACK_SIZE=8192 PICO_CORE1_STACK_SIZE=4096
    "SMD_USB_PRODUCT=\"Shadow-MSM Linux Desktop\"")
target_compile_options(shadow_desktop PRIVATE -Wall -Wextra -Werror -fstack-usage)
target_link_libraries(shadow_desktop pico_stdlib pico_unique_id pico_multicore tinyusb_device hardware_pio hardware_irq hardware_adc hardware_dma hardware_clocks)
pico_set_binary_type(shadow_desktop copy_to_ram)
pico_enable_stdio_usb(shadow_desktop 0)
pico_enable_stdio_uart(shadow_desktop 0)
set(SMD_ELF2UF2_EXECUTABLE "" CACHE FILEPATH "Optional prebuilt SDK elf2uf2")
if(SMD_ELF2UF2_EXECUTABLE)
    add_executable(ELF2UF2 IMPORTED GLOBAL)
    set_target_properties(ELF2UF2 PROPERTIES IMPORTED_LOCATION "${SMD_ELF2UF2_EXECUTABLE}")
    set(ELF2UF2_FOUND 1)
endif()
pico_add_extra_outputs(shadow_desktop)
