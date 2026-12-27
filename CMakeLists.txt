# frank-spectrum — A cycle-accurate ZX Spectrum for the FRANK RP2350 boards
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ./build.sh BOARD   (BOARD: M2 M1 PA PB NA NB FZ FN Z0 OP OL AF; FRANK_SDK may point at another frank-sdk)
cmake_minimum_required(VERSION 3.19)

set(FRANK_BOARD "M2" CACHE STRING "Board: M2 M1 PA PB NA NB FZ FN Z0 OP OL AF")
set(FRANK_VIDEO_OUT "hdmi" CACHE STRING "Video output: hdmi, vga (M1 M2 PB OP), composite (M2) or cvbs (PB's one pin)")
# VGA has to be the driver that asks for lines: HSTX's PWM, or the PIO where HSTX does not reach the pins
if(NOT DEFINED FRANK_VGA_BACKEND)
    if(FRANK_BOARD STREQUAL "M1")
        set(FRANK_VGA_BACKEND pio CACHE STRING "VGA back-end: hstx_pwm or pio")
    else()
        set(FRANK_VGA_BACKEND hstx_pwm CACHE STRING "VGA back-end: hstx_pwm or pio")
    endif()
endif()
if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
include(${FRANK_SDK}/cmake/board.cmake)
include(${FRANK_SDK_DIR}/pico_sdk_import.cmake)
if(FRANK_VIDEO_OUT STREQUAL "cvbs")     # its samples are made of clk_sys: 501 MHz is the nearest to 504 (frank-sdk's cvbs.c)
    set(FRANK_CPU_MHZ 501)
    set(FRANK_VREG VREG_VOLTAGE_1_65)
endif()

project(frank_spectrum C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(PICO_MBEDTLS_CONFIG_FILE "ssh_mbedtls.h")   # src/borrowed: SFTP's crypto
pico_sdk_init()

add_subdirectory(${FRANK_SDK_DIR} frank-sdk)
# HDMI from the PIO, on the boards whose pins HSTX does not reach (M1, Z0), takes rows of a picture, not lines
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND FRANK_HDMI_BACKEND STREQUAL "pio")
    set(SPECTRUM_PIO 1)
else()
    set(SPECTRUM_PIO 0)
endif()

file(READ ${CMAKE_CURRENT_LIST_DIR}/version.txt FW_VERSION)
string(STRIP "${FW_VERSION}" FW_VERSION)

# the Z80: z80-core/ORIGIN.md says which
if(NOT Z80_CORE)
    set(Z80_CORE ${CMAKE_CURRENT_LIST_DIR}/z80-core)
    if(NOT EXISTS ${Z80_CORE}/include/z80_core.h)
        set(Z80_CORE ${CMAKE_CURRENT_LIST_DIR}/../z80-core)
    endif()
endif()
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.c src/core/*.cpp src/media/*.c src/media/*.cpp src/borrowed/*.cpp src/net/*.c src/net/*.cpp)

file(GLOB BOARD_SOURCES CONFIGURE_DEPENDS src/frank/*.c src/ui/*.c)

# the second Z80, a General Sound's: the same sources with other options
list(FILTER CORE_SOURCES EXCLUDE REGEX "/src/core/gs\\.c$")
add_library(gs_z80 OBJECT ${Z80_CORE}/src/z80.c ${Z80_CORE}/src/z80_run_m33.S src/core/gs.c)
target_include_directories(gs_z80 PRIVATE src/core ${Z80_CORE}/include ${Z80_CORE}/src)
target_compile_definitions(gs_z80 PRIVATE Z80_CONFIG_H="gs_config.h")
target_compile_options(gs_z80 PRIVATE $<$<COMPILE_LANGUAGE:C>:-O2>)

add_executable(frank_spectrum ${BOARD_SOURCES} src/frank/roms.S ${CORE_SOURCES}
    ${Z80_CORE}/src/z80.c ${Z80_CORE}/src/z80_run_m33.S $<TARGET_OBJECTS:gs_z80>)
set_source_files_properties(src/frank/roms.S PROPERTIES OBJECT_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/roms/48.rom;${CMAKE_CURRENT_LIST_DIR}/roms/128.rom;${CMAKE_CURRENT_LIST_DIR}/roms/plus2.rom;${CMAKE_CURRENT_LIST_DIR}/roms/plus3.rom")
target_include_directories(frank_spectrum PRIVATE src/core src/media src/borrowed src/net src/ui src/ui/fonts src/frank roms ${Z80_CORE}/include ${Z80_CORE}/src)
target_compile_definitions(frank_spectrum PRIVATE VIDEO_PIO=${SPECTRUM_PIO})
target_compile_definitions(frank_spectrum PRIVATE FW_NAME="frank-spectrum" FW_VERSION="${FW_VERSION}" BOARD_ID="${FRANK_BOARD}"
    Z80_CONFIG_H="z80_config.h")
target_compile_options(frank_spectrum PRIVATE $<$<COMPILE_LANGUAGE:C>:-O2>)
target_link_libraries(frank_spectrum frank_video frank_audio frank_storage frank_input frank_rtc pico_mbedtls pico_rand)
frank_firmware(frank_spectrum NAME frank-spectrum)
