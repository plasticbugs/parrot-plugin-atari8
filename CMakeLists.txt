# Atari 8-bit: Atari 400, 800, XL and XE games on the ColecoVision, with AltirraOS built in.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/ATARI8.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(atari_8_bit C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-08).
set(BUILD_EPOCH 1796688000)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(atari_8_bit src/main.c src/a8plat.c src/a8stubs.c src/a8files.c src/a8video.c src/a8view.c
               src/a8sound.c src/a8pcm.c src/a8play.c src/a8set.c src/a8input.c src/a8roms.c src/a8fuji.c src/a8clock.c src/a8fnio_local.c src/a8fnio_net.c
               ${PARROTCART_DIR}/lib/nescv/nescv.c ${PARROTCART_DIR}/lib/arcade/arclist.c ${PARROTCART_DIR}/lib/arcade/arcdac.c)
# a list every TV frame and both controllers; with samples the lists run back to back
parrotcart_frames(atari_8_bit CONTROLLER2 BACK_TO_BACK)

# atari800 (vendor/atari800, VENDORED.md): its own code, its warnings off.
# The code that runs all the time is built for speed (-O3, and
# -fno-data-sections so GCC reaches a file's variables from one base
# address: lib/README.md); the rest for size. Its palette, configuration
# file and clock cartridge are src/a8core.c's, and POKEY's sound isn't made.
file(GLOB a8_core vendor/atari800/src/*.c vendor/atari800/src/roms/*.c)
list(FILTER a8_core EXCLUDE REGEX "/(pokeysnd|mzpokeysnd|colours|colours_ntsc|colours_pal|colours_external|cfg|rtime)\\.c$")
target_sources(atari_8_bit PRIVATE ${a8_core} src/a8core.c)
target_include_directories(atari_8_bit PRIVATE vendor/atari800/src src)
target_compile_definitions(atari_8_bit PRIVATE HAVE_CONFIG_H NESCV_FAST_KEYS NESCV_MEMO_BITS=9 NESCV_PCM NESCV_BESIDE)
# (nothing prints a float: 2 KB of the pico-sdk's printf left out)
target_compile_definitions(atari_8_bit PRIVATE PICO_PRINTF_SUPPORT_FLOAT=0 PICO_PRINTF_SUPPORT_EXPONENTIAL=0)
# the card's writer's scratch (fsro.h) in the PSRAM, where main.c puts it
target_compile_definitions(atari_8_bit PRIVATE FSRO_WSCRATCH)
set(a8_hot antic cpu)
set(a8_warm gtia pia pokey)
foreach(f IN LISTS a8_core)
    get_filename_component(n ${f} NAME_WE)
    if(n IN_LIST a8_warm)
        set_source_files_properties(${f} PROPERTIES COMPILE_OPTIONS "-O2;-fno-data-sections;-w")
    elseif(n IN_LIST a8_hot)
        set_source_files_properties(${f} PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections;-w")
    else()
        set_source_files_properties(${f} PROPERTIES COMPILE_OPTIONS "-Os;-w")
    endif()
endforeach()
set_source_files_properties(${PARROTCART_DIR}/lib/nescv/nescv.c src/a8video.c PROPERTIES
    COMPILE_OPTIONS "-O3;-fno-data-sections")
set_source_files_properties(src/a8plat.c src/a8pcm.c PROPERTIES COMPILE_OPTIONS "-O2;-fno-data-sections")
set_source_files_properties(src/main.c src/a8core.c src/a8files.c src/a8roms.c src/a8fuji.c src/a8clock.c src/a8fnio_local.c src/a8fnio_net.c src/a8input.c src/a8view.c
    src/a8sound.c src/a8set.c src/a8play.c
    PROPERTIES COMPILE_OPTIONS "-Os")

# The features (docs/features.md): USB pads and keyboard through a powered
# hub, the PSRAM (the game is read into it) and the card. NET: the Wi-Fi
# adapter, for the FujiNet (a8fuji.c); -DA8_NET=OFF builds without it.
option(A8_NET "the Wi-Fi adapter, for the FujiNet" ON)
if(NOT A8_NET)
    cvcart_features(atari_8_bit PADS KEYBOARD PSRAM CARD)
else()      # (last: test/host's models build what the last call names)
    cvcart_features(atari_8_bit PADS KEYBOARD PSRAM CARD NET)
endif()

# The card's file system (fsro.c) built for size, as the kit builds its USB
# code (CVUSB_OPTIMIZE): the FujiNet writes to the card, and fsro's writing
# side at -O3 takes 7 KB more of the RAM. Reads are the card's speed either way.
set_property(SOURCE ${PARROTCART_SDK}/sdplayer/fsro.c TARGET_DIRECTORY atari_8_bit APPEND PROPERTY COMPILE_OPTIONS -Os)

# The plugin (docs/plugin-rules.md). HEAP: the core and fmemopen() use malloc.
cvcart_plugin(atari_8_bit ID parrotcart.atari8 NAME "Atari 8-bit" VERSION 0.2.8 BY "Parrot Cart"
              ICON src/icon.txt README README.md FILE ATARI8.CVP HEAP
              HOME /ATARI8 OPENS .xex .com .exe .atr .xfd .car .a52 .fuji FILE_ICON src/file_icon.txt)
