cmake_minimum_required(VERSION 3.25)

# CMake fetch Catch2 library
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.12.0
)
FetchContent_MakeAvailable(Catch2)

# ymfm (BSD-3-Clause), the reference for the FM voices (10 decision 18); tests only. The repository
# has no CMakeLists.txt: the OPN sources are built here.
FetchContent_Declare(
    ymfm
    GIT_REPOSITORY https://github.com/aaronsgiles/ymfm.git
    GIT_TAG        81aec25ccbb98f4873a255f7551ac4dadac59b4a
)
FetchContent_MakeAvailable(ymfm)
add_library(ymfm_oracle STATIC
    ${ymfm_SOURCE_DIR}/src/ymfm_opn.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_adpcm.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_ssg.cpp
)
target_include_directories(ymfm_oracle SYSTEM PUBLIC ${ymfm_SOURCE_DIR}/src)
target_compile_options(ymfm_oracle PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)

# create the Virtual Console tests binary
add_executable(vctests
    libvc/test_memmap.cpp
    libvc/test_memory.cpp
    libvc/test_decoder.cpp
    libvc/test_console.cpp
    libvc/test_host_api.cpp
    libvc/test_bootrom.cpp
    libvc/test_syscalls.cpp
    libvc/test_sdk.cpp
    libvc/test_memcard_rom.cpp
    libvc/test_crc32.cpp
    libvc/test_cartridge.cpp
    libvc/test_video.cpp
    libvc/test_dma.cpp
    libvc/test_mpu.cpp
    libvc/test_mpu_float.cpp
    libvc/test_mpu_vectors.cpp
    libvc/test_input.cpp
    libvc/test_memcard.cpp
    libvc/test_inputs_rom.cpp
    libvc/test_audio.cpp
    libvc/test_audio_player.cpp
    libvc/test_audio_effects.cpp
    libvc/test_audio_fm.cpp
    libvc/test_audio_fm_ymfm.cpp
    libvc/test_audio_macro.cpp
    libvc/test_audio_fm_track.cpp
    libvc/test_audio_echo.cpp
    libvc/test_audio_mod.cpp
    libvc/test_audio_rom.cpp
    libvc/test_timing_fingerprint.cpp
    libvc/test_cpu/video_io.cpp
    libvc/test_cpu/dma.cpp
    libvc/test_cpu/mpu.cpp
    libvc/test_cpu/input_io.cpp
    libvc/test_cpu/audio_io.cpp
    libvc/test_cpu/memcard_io.cpp

    libvc/test_cpu/basic.cpp
    libvc/test_cpu/opcode-memory.cpp
    libvc/test_cpu/opcode-auipc-lui.cpp
    libvc/test_cpu/opcode-misc-mem.cpp
    libvc/test_cpu/branches.cpp
    libvc/test_cpu/opcodes_19.cpp
    libvc/test_cpu/opcodes_51.cpp
    libvc/test_cpu/opcodes-zba-zbb.cpp
    libvc/test_cpu/opcodes-csr.cpp
    libvc/test_cpu/idle.cpp
    libvc/test_cpu/opcodes-thread.cpp
    libvc/test_cpu/old-zones.cpp
    libvc/test_cpu/cartridge.cpp
    libvc/test_cpu/traps.cpp
    libvc/test_cpu/alignment.cpp
    libvc/test_cpu/privilege.cpp
    libvc/test_cpu/illegal.cpp
    libvc/test_cpu/canary.cpp
    libvc/test_cpu/interrupts.cpp

    host/test_audio_output.cpp
    host/test_frame_pacer.cpp
    host/test_input_codes.cpp
    host/test_shortcuts.cpp
    host/test_memcard_file.cpp
    ../core/host/src/memcard_file.cpp
)

# link targets
target_link_libraries(vctests PRIVATE vc Catch2::Catch2WithMain ymfm_oracle)

# include directories
target_include_directories(vctests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../core/console/src
        ${CMAKE_CURRENT_SOURCE_DIR}/../core/console/include
        ${CMAKE_CURRENT_SOURCE_DIR}/../core/host/src
        ${CMAKE_CURRENT_SOURCE_DIR}/libvc
)

# MPU encoding vectors shared with tools/n32mpu (11 step 8)
target_compile_definitions(vctests PRIVATE
    VC_MPU_VECTORS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mpu_encoding_vectors.txt"
    # MOD converted by n32pack, kept up to date by its TestModEffectsGolden (10 step 6)
    VC_MOD_EFFECTS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mod_effects.n32t")

# boot ROM image (built by the rombios target when Go and Python+Pillow are available)
if(TARGET rombios)
    target_compile_definitions(vctests PRIVATE VC_ROMBIOS_PATH="${VC_ROMBIOS_FILE}")
    add_dependencies(vctests rombios)
endif()
if(TARGET audio_rom)
    target_compile_definitions(vctests PRIVATE VC_AUDIO_ROM_PATH="${VC_AUDIO_ROM_FILE}")
    add_dependencies(vctests audio_rom)
endif()
if(TARGET inputs_rom)
    target_compile_definitions(vctests PRIVATE VC_INPUTS_ROM_PATH="${VC_INPUTS_ROM_FILE}")
    add_dependencies(vctests inputs_rom)
endif()

# memory card images formatted by n32card: formatMemcardImage must give the same bytes (13 3.9)
if(TARGET vc_n32card)
    set(VC_N32CARD_IMAGES_DIR ${CMAKE_CURRENT_BINARY_DIR}/memcard)
    set(VC_N32CARD_IMAGES
        ${VC_N32CARD_IMAGES_DIR}/n32card_16.n32m
        ${VC_N32CARD_IMAGES_DIR}/n32card_128.n32m)
    add_custom_command(
        OUTPUT ${VC_N32CARD_IMAGES}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${VC_N32CARD_IMAGES_DIR}
        COMMAND ${CMAKE_BINARY_DIR}/n32card format ${VC_N32CARD_IMAGES_DIR}/n32card_16.n32m
                --size 16 --serial AB12z --label "TEST CARD" --date 0
        COMMAND ${CMAKE_BINARY_DIR}/n32card format ${VC_N32CARD_IMAGES_DIR}/n32card_128.n32m
                --size 128 --serial AB12z --label "TEST CARD" --date 0
        # DEPENDS vc_n32card: a target dependency (works with both Ninja and Makefile
        # generators). The bare path ${CMAKE_BINARY_DIR}/n32card is produced by a custom
        # command in tools/, which the Makefile generator cannot find a rule for (L78).
        DEPENDS vc_n32card
        COMMENT "Formatting memory card images with n32card"
        VERBATIM
    )
    add_custom_target(vctests_memcard_images DEPENDS ${VC_N32CARD_IMAGES})
    add_dependencies(vctests vctests_memcard_images)
    target_compile_definitions(vctests PRIVATE VC_N32CARD_IMAGES_DIR="${VC_N32CARD_IMAGES_DIR}")

    # ROM memory card tests: n32card builds and checks the images (13 3.15)
    set(VC_MEMCARD_TMP_DIR ${CMAKE_CURRENT_BINARY_DIR}/memcard_tmp)
    file(MAKE_DIRECTORY ${VC_MEMCARD_TMP_DIR})
    target_compile_definitions(vctests PRIVATE
        VC_N32CARD_EXE="${CMAKE_BINARY_DIR}/n32card"
        VC_MEMCARD_TMP_DIR="${VC_MEMCARD_TMP_DIR}")
endif()

# boot ROM jingle: the committed rom/assets/jingle.n32t is a valid N32T and
# equals the output of rom/tools/make_jingle.py (14 3.2)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME rom_make_jingle
        COMMAND ${Python3_EXECUTABLE} -m unittest -v test_make_jingle
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/rom/tools)

    # boot ROM assets: rom/tools/make_assets.py converts the logo and the font
    # (14 3.3); needs Pillow, the same check as the ROM build (rom/CMakeLists.txt)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import PIL"
        RESULT_VARIABLE VC_TESTS_PILLOW_RESULT
        OUTPUT_QUIET ERROR_QUIET
    )
    if(VC_TESTS_PILLOW_RESULT EQUAL 0)
        add_test(NAME rom_make_assets
            COMMAND ${Python3_EXECUTABLE} -m unittest -v test_make_assets
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/rom/tools)

        # optional SDK font: sdk/tools/make_font.py converts the boot ROM font
        # to a 4 bpp text font (16 3.10); it imports make_assets, so Pillow too
        add_test(NAME sdk_make_font
            COMMAND ${Python3_EXECUTABLE} -m unittest -v test_make_font
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/sdk/tools)
        add_test(NAME sdk_font_up_to_date
            COMMAND ${Python3_EXECUTABLE} make_font.py --check
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/sdk/tools)
    endif()

    # SDK sine table: sdk/tools/make_sin.py writes sdk/lib/fx_sin.inc (16 3.16);
    # the committed file equals its output
    add_test(NAME sdk_make_sin
        COMMAND ${Python3_EXECUTABLE} -m unittest -v test_make_sin
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/sdk/tools)
    add_test(NAME sdk_make_sin_check
        COMMAND ${Python3_EXECUTABLE} make_sin.py --check
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/sdk/tools)
endif()

# Catch2 tests auto-discovery
include(CTest)
include(Catch)
catch_discover_tests(vctests)

# cartridge checker: loads a cartridge in the emulator and prints its status
add_executable(vc_cartcheck cartcheck/cartcheck.cpp)
target_link_libraries(vc_cartcheck PRIVATE vc)
target_include_directories(vc_cartcheck
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../core/console/src
        ${CMAKE_CURRENT_SOURCE_DIR}/../core/console/include
)

# sample cartridge packed with n32asm and n32pack, then checked by the emulator
if(TARGET vc_n32asm AND TARGET vc_n32pack)
    set(VC_CART_SRC ${CMAKE_CURRENT_SOURCE_DIR}/cartridge)
    set(VC_CART_DIR ${CMAKE_CURRENT_BINARY_DIR}/cartridge)

    # the sources are copied next to the generated files: manifest and .include paths are relative
    foreach(VC_CART_FILE hello.s hello.json level1.tiles)
        configure_file(${VC_CART_SRC}/${VC_CART_FILE} ${VC_CART_DIR}/${VC_CART_FILE} COPYONLY)
    endforeach()

    add_custom_command(
        OUTPUT ${VC_CART_DIR}/assets.inc
        COMMAND ${VC_N32PACK_EXECUTABLE} -inc assets.inc hello.json
        WORKING_DIRECTORY ${VC_CART_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_CART_DIR}/hello.json
        COMMENT "Generating the sample cartridge assets.inc"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${VC_CART_DIR}/hello.rscv ${VC_CART_DIR}/hello.sym
        COMMAND ${VC_N32ASM_EXECUTABLE} hello.s -f rscv -o hello.rscv --sym hello.sym
        WORKING_DIRECTORY ${VC_CART_DIR}
        DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_CART_DIR}/hello.s ${VC_CART_DIR}/assets.inc
        COMMENT "Assembling the sample cartridge"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${VC_CART_DIR}/hello.n32
        COMMAND ${VC_N32PACK_EXECUTABLE} -o hello.n32 hello.json
        WORKING_DIRECTORY ${VC_CART_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_CART_DIR}/hello.json
                ${VC_CART_DIR}/hello.rscv ${VC_CART_DIR}/hello.sym ${VC_CART_DIR}/level1.tiles
        COMMENT "Packing the sample cartridge"
        VERBATIM
    )
    add_custom_target(sample_cartridge ALL DEPENDS ${VC_CART_DIR}/hello.n32)

    add_test(NAME cartridge_pack_valid
        COMMAND vc_cartcheck ${VC_CART_DIR}/hello.n32)
    set_tests_properties(cartridge_pack_valid PROPERTIES
        PASS_REGULAR_EXPRESSION "cartridge valid, 3 chunks indexed")
    add_test(NAME cartridge_check_rejects_rscv
        COMMAND vc_cartcheck ${VC_CART_DIR}/hello.rscv)
    set_tests_properties(cartridge_check_rejects_rscv PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cartridge_check_rejects_rscv_message
        COMMAND vc_cartcheck ${VC_CART_DIR}/hello.rscv)
    set_tests_properties(cartridge_check_rejects_rscv_message PROPERTIES
        PASS_REGULAR_EXPRESSION "cartridge invalid: error 1")

    # boot test games, run by vctests through the boot ROM (14 3.6, 3.8)
    set(VC_BOOT_SRC ${VC_CART_SRC}/boot)
    set(VC_BOOT_DIR ${VC_CART_DIR}/boot)
    set(VC_BOOT_CARTS)
    foreach(VC_BOOT_GAME entry crash sys mpuc module memcard)
        configure_file(${VC_BOOT_SRC}/${VC_BOOT_GAME}.s ${VC_BOOT_DIR}/${VC_BOOT_GAME}.s COPYONLY)
        configure_file(${VC_BOOT_SRC}/${VC_BOOT_GAME}.json ${VC_BOOT_DIR}/${VC_BOOT_GAME}.json COPYONLY)
        add_custom_command(
            OUTPUT ${VC_BOOT_DIR}/${VC_BOOT_GAME}.rscv ${VC_BOOT_DIR}/${VC_BOOT_GAME}.sym
            COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_BOOT_GAME}.s -I ${PROJECT_SOURCE_DIR}/sdk/include
                    -f rscv -o ${VC_BOOT_GAME}.rscv --sym ${VC_BOOT_GAME}.sym
            WORKING_DIRECTORY ${VC_BOOT_DIR}
            DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_BOOT_DIR}/${VC_BOOT_GAME}.s
                    ${PROJECT_SOURCE_DIR}/sdk/include/n32hw.inc ${PROJECT_SOURCE_DIR}/sdk/include/n32sys.inc
            COMMENT "Assembling the boot test game ${VC_BOOT_GAME}"
            VERBATIM
        )
        add_custom_command(
            OUTPUT ${VC_BOOT_DIR}/${VC_BOOT_GAME}.n32
            COMMAND ${VC_N32PACK_EXECUTABLE} -o ${VC_BOOT_GAME}.n32 ${VC_BOOT_GAME}.json
            WORKING_DIRECTORY ${VC_BOOT_DIR}
            DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_BOOT_DIR}/${VC_BOOT_GAME}.json
                    ${VC_BOOT_DIR}/${VC_BOOT_GAME}.rscv ${VC_BOOT_DIR}/${VC_BOOT_GAME}.sym
            COMMENT "Packing the boot test game ${VC_BOOT_GAME}"
            VERBATIM
        )
        list(APPEND VC_BOOT_CARTS ${VC_BOOT_DIR}/${VC_BOOT_GAME}.n32)
    endforeach()

    # code modules end to end (14 3.10): the main program exports its globals,
    # each module is assembled at the overlay starts of modgame.json, then n32pack
    set(VC_MODGAME_SECTIONS "text=0x01B00000,data=0x01500000,rodata=0x01300000,bss=0x01100000")
    set(VC_BOOT_ASM_DEPS vc_n32asm ${VC_N32ASM_EXECUTABLE}
        ${PROJECT_SOURCE_DIR}/sdk/include/n32hw.inc ${PROJECT_SOURCE_DIR}/sdk/include/n32sys.inc)
    foreach(VC_MODGAME_FILE modgame.s modgame_a.s modgame_b.s modgame.json)
        configure_file(${VC_BOOT_SRC}/${VC_MODGAME_FILE} ${VC_BOOT_DIR}/${VC_MODGAME_FILE} COPYONLY)
    endforeach()
    add_custom_command(
        OUTPUT ${VC_BOOT_DIR}/modgame.rscv ${VC_BOOT_DIR}/modgame.sym ${VC_BOOT_DIR}/modgame.inc
        COMMAND ${VC_N32ASM_EXECUTABLE} modgame.s -I ${PROJECT_SOURCE_DIR}/sdk/include
                -f rscv -o modgame.rscv --sym modgame.sym --export modgame.inc
        WORKING_DIRECTORY ${VC_BOOT_DIR}
        DEPENDS ${VC_BOOT_ASM_DEPS} ${VC_BOOT_DIR}/modgame.s
        COMMENT "Assembling the boot test game modgame"
        VERBATIM
    )
    foreach(VC_MODGAME_MODULE modgame_a modgame_b)
        add_custom_command(
            OUTPUT ${VC_BOOT_DIR}/${VC_MODGAME_MODULE}.rscv
            COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_MODGAME_MODULE}.s -I ${PROJECT_SOURCE_DIR}/sdk/include
                    -I ${VC_BOOT_DIR} -f rscv -o ${VC_MODGAME_MODULE}.rscv --sections ${VC_MODGAME_SECTIONS}
            WORKING_DIRECTORY ${VC_BOOT_DIR}
            DEPENDS ${VC_BOOT_ASM_DEPS} ${VC_BOOT_DIR}/${VC_MODGAME_MODULE}.s ${VC_BOOT_DIR}/modgame.inc
            COMMENT "Assembling the code module ${VC_MODGAME_MODULE}"
            VERBATIM
        )
    endforeach()
    add_custom_command(
        OUTPUT ${VC_BOOT_DIR}/modgame.n32
        COMMAND ${VC_N32PACK_EXECUTABLE} -o modgame.n32 modgame.json
        WORKING_DIRECTORY ${VC_BOOT_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_BOOT_DIR}/modgame.json
                ${VC_BOOT_DIR}/modgame.rscv ${VC_BOOT_DIR}/modgame.sym
                ${VC_BOOT_DIR}/modgame_a.rscv ${VC_BOOT_DIR}/modgame_b.rscv
        COMMENT "Packing the boot test game modgame"
        VERBATIM
    )
    list(APPEND VC_BOOT_CARTS ${VC_BOOT_DIR}/modgame.n32)

    # the overlay text start below the end of the main .text: n32pack refuses it
    file(READ ${VC_BOOT_SRC}/modgame.json VC_MODGAME_JSON)
    string(REPLACE "\"text\": \"0x01B00000\"" "\"text\": \"0x01A00004\"" VC_MODGAME_JSON "${VC_MODGAME_JSON}")
    file(WRITE ${VC_BOOT_DIR}/modgame_overrun.json "${VC_MODGAME_JSON}")
    add_test(NAME n32pack_rejects_overlay_overrun
        COMMAND ${VC_N32PACK_EXECUTABLE} -o modgame_overrun.n32 modgame_overrun.json
        WORKING_DIRECTORY ${VC_BOOT_DIR})
    set_tests_properties(n32pack_rejects_overlay_overrun PROPERTIES WILL_FAIL TRUE)
    add_test(NAME n32pack_rejects_overlay_overrun_message
        COMMAND ${VC_N32PACK_EXECUTABLE} -o modgame_overrun.n32 modgame_overrun.json
        WORKING_DIRECTORY ${VC_BOOT_DIR})
    set_tests_properties(n32pack_rejects_overlay_overrun_message PROPERTIES
        PASS_REGULAR_EXPRESSION "past its overlay start")

    add_custom_target(boot_test_games ALL DEPENDS ${VC_BOOT_CARTS})
    add_dependencies(vctests boot_test_games)
    target_compile_definitions(vctests PRIVATE VC_BOOT_GAMES_DIR="${VC_BOOT_DIR}")
endif()

# demo cartridges (demos/), booted by vctests through the boot ROM
if(TARGET demos)
    add_dependencies(vctests demos)
    target_compile_definitions(vctests PRIVATE VC_DEMOS_DIR="${VC_DEMOS_DIR}")
endif()

# SDK test programs (16 5.3): each tests/sdk/test_<name>.s is assembled with
# sdk_test.inc, then loaded by vctests straight into a Console (sdk_loader.h);
# n32pack is not needed
if(TARGET vc_n32asm)
    set(VC_SDK_TESTS_DIR ${CMAKE_CURRENT_BINARY_DIR}/sdk_tests)
    file(GLOB VC_SDK_INCLUDES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/sdk/include/*.inc)
    file(GLOB VC_SDK_LIB_SOURCES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/sdk/lib/*.s
        ${PROJECT_SOURCE_DIR}/sdk/lib/*.inc)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/sdk/sdk_test.inc ${VC_SDK_TESTS_DIR}/sdk_test.inc COPYONLY)
    set(VC_SDK_TEST_OUTPUTS)
    function(vc_add_sdk_test name)
        configure_file(${CMAKE_CURRENT_SOURCE_DIR}/sdk/test_${name}.s ${VC_SDK_TESTS_DIR}/test_${name}.s COPYONLY)
        add_custom_command(
            OUTPUT ${VC_SDK_TESTS_DIR}/test_${name}.rscv ${VC_SDK_TESTS_DIR}/test_${name}.sym
            COMMAND ${VC_N32ASM_EXECUTABLE} test_${name}.s -I ${PROJECT_SOURCE_DIR}/sdk/include
                    -I ${PROJECT_SOURCE_DIR}/sdk/lib -I ${VC_SDK_TESTS_DIR}
                    -f rscv -o test_${name}.rscv --sym test_${name}.sym
            WORKING_DIRECTORY ${VC_SDK_TESTS_DIR}
            DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_SDK_TESTS_DIR}/test_${name}.s
                    ${VC_SDK_TESTS_DIR}/sdk_test.inc ${VC_SDK_INCLUDES} ${VC_SDK_LIB_SOURCES}
            COMMENT "Assembling the SDK test program test_${name}"
            VERBATIM
        )
        set(VC_SDK_TEST_OUTPUTS ${VC_SDK_TEST_OUTPUTS}
            ${VC_SDK_TESTS_DIR}/test_${name}.rscv ${VC_SDK_TESTS_DIR}/test_${name}.sym PARENT_SCOPE)
    endfunction()
    vc_add_sdk_test(harness)
    vc_add_sdk_test(harness_fail)
    vc_add_sdk_test(debug)
    vc_add_sdk_test(debug_ndebug)
    vc_add_sdk_test(mem)
    vc_add_sdk_test(fmt)
    vc_add_sdk_test(text)
    vc_add_sdk_test(fixed)
    vc_add_sdk_test(rand)
    vc_add_sdk_test(time)
    vc_add_sdk_test(thread)
    vc_add_sdk_test(input)
    vc_add_sdk_test(input_race)
    vc_add_sdk_test(oam)
    vc_add_sdk_test(oam_ndebug)
    vc_add_sdk_test(asset)
    vc_add_sdk_test(asset_nocart)
    add_custom_target(sdk_test_programs ALL DEPENDS ${VC_SDK_TEST_OUTPUTS})
    add_dependencies(vctests sdk_test_programs)
    target_compile_definitions(vctests PRIVATE VC_SDK_TESTS_DIR="${VC_SDK_TESTS_DIR}")
endif()

# vchost headless runs (no SDL call when --frames is given)
if(TARGET vchost)
    add_test(NAME vchost_missing_rom
        COMMAND vchost --rombios /nonexistent/rom.sys --frames 1)
    set_tests_properties(vchost_missing_rom PROPERTIES WILL_FAIL TRUE)
    add_test(NAME vchost_missing_rom_message
        COMMAND vchost --rombios /nonexistent/rom.sys --frames 1)
    set_tests_properties(vchost_missing_rom_message PROPERTIES
        PASS_REGULAR_EXPRESSION "Failed to load ROM")
    add_test(NAME vchost_negative_frames
        COMMAND vchost --frames -1)
    set_tests_properties(vchost_negative_frames PROPERTIES WILL_FAIL TRUE)
    add_test(NAME vchost_negative_frames_message
        COMMAND vchost --frames -1)
    set_tests_properties(vchost_negative_frames_message PROPERTIES
        PASS_REGULAR_EXPRESSION "--frames must be >= 0")

    # a zero-filled ROM traps at 0x100 without a handler: the console stops in error
    set(VC_BAD_ROM_CMD "head -c 260 /dev/zero > $0 && exec $<TARGET_FILE:vchost> --rombios $0 --frames 1")
    add_test(NAME vchost_headless_console_error
        COMMAND /bin/sh -c "${VC_BAD_ROM_CMD}" trap_rom_exit.sys)
    set_tests_properties(vchost_headless_console_error PROPERTIES WILL_FAIL TRUE)
    add_test(NAME vchost_headless_console_error_message
        COMMAND /bin/sh -c "${VC_BAD_ROM_CMD}" trap_rom_message.sys)
    set_tests_properties(vchost_headless_console_error_message PROPERTIES
        PASS_REGULAR_EXPRESSION "Console error: CPU halted due to exception")

    if(TARGET rombios)
        add_test(NAME vchost_headless
            COMMAND vchost --rombios ${VC_ROMBIOS_FILE} --frames 5)
        # headless runs open no audio device; --no-audio is accepted with them (10 3.14)
        add_test(NAME vchost_headless_no_audio
            COMMAND vchost --rombios ${VC_ROMBIOS_FILE} --no-audio --frames 5)
        add_test(NAME vchost_headless_superscalar
            COMMAND vchost --rombios ${VC_ROMBIOS_FILE} --superscalar --frames 5)

        add_test(NAME vchost_missing_cartridge
            COMMAND vchost --rombios ${VC_ROMBIOS_FILE} /nonexistent/game.n32 --frames 1)
        set_tests_properties(vchost_missing_cartridge PROPERTIES WILL_FAIL TRUE)
        add_test(NAME vchost_missing_cartridge_message
            COMMAND vchost --rombios ${VC_ROMBIOS_FILE} /nonexistent/game.n32 --frames 1)
        set_tests_properties(vchost_missing_cartridge_message PROPERTIES
            PASS_REGULAR_EXPRESSION "Failed to load cartridge")

        # an invalid cartridge does not stop the console: the ROM reads CART_STATUS
        set(VC_BAD_CART_CMD "head -c 64 /dev/zero > $0 && exec $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} $0 --frames 5")
        add_test(NAME vchost_invalid_cartridge_boots
            COMMAND /bin/sh -c "${VC_BAD_CART_CMD}" bad_cart.n32)

        # memory card (13 3.10): a missing file is created, formatted, at the size asked
        set(VC_MEMCARD_CREATE_CMD "rm -f $0 && $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} --memcard $0 --frames 5 && test $(stat -c %s $0) -eq 16777216")
        add_test(NAME vchost_memcard_created
            COMMAND /bin/sh -c "${VC_MEMCARD_CREATE_CMD}" memcard_created.n32m)
        set(VC_MEMCARD_SIZE_CMD "rm -f $0 && $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} --memcard $0 --memcard-size 32 --frames 5 && test $(stat -c %s $0) -eq 33554432")
        add_test(NAME vchost_memcard_size_32
            COMMAND /bin/sh -c "${VC_MEMCARD_SIZE_CMD}" memcard_size_32.n32m)
        set(VC_MEMCARD_BAD_SIZE_CMD "rm -f $0 && exec $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} --memcard $0 --memcard-size 20 --frames 1")
        add_test(NAME vchost_memcard_bad_size_option
            COMMAND /bin/sh -c "${VC_MEMCARD_BAD_SIZE_CMD}" memcard_bad_size.n32m)
        set_tests_properties(vchost_memcard_bad_size_option PROPERTIES WILL_FAIL TRUE)
        add_test(NAME vchost_memcard_bad_size_option_message
            COMMAND /bin/sh -c "${VC_MEMCARD_BAD_SIZE_CMD}" memcard_bad_size_msg.n32m)
        set_tests_properties(vchost_memcard_bad_size_option_message PROPERTIES
            PASS_REGULAR_EXPRESSION "--memcard-size must be 16, 32, 64 or 128")
        set(VC_MEMCARD_RO_MISSING_CMD "rm -f $0 && exec $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} --memcard $0 --memcard-readonly --frames 1")
        add_test(NAME vchost_memcard_readonly_missing
            COMMAND /bin/sh -c "${VC_MEMCARD_RO_MISSING_CMD}" memcard_ro_missing.n32m)
        set_tests_properties(vchost_memcard_readonly_missing PROPERTIES WILL_FAIL TRUE)
        add_test(NAME vchost_memcard_readonly_missing_message
            COMMAND /bin/sh -c "${VC_MEMCARD_RO_MISSING_CMD}" memcard_ro_missing_msg.n32m)
        set_tests_properties(vchost_memcard_readonly_missing_message PROPERTIES
            PASS_REGULAR_EXPRESSION "cannot create a read-only card")
        set(VC_MEMCARD_BAD_FILE_CMD "head -c 100 /dev/zero > $0 && exec $<TARGET_FILE:vchost> --rombios ${VC_ROMBIOS_FILE} --memcard $0 --frames 1")
        add_test(NAME vchost_memcard_bad_file
            COMMAND /bin/sh -c "${VC_MEMCARD_BAD_FILE_CMD}" memcard_bad_file.n32m)
        set_tests_properties(vchost_memcard_bad_file PROPERTIES WILL_FAIL TRUE)

        # run by name through PATH from another directory: the default ROM
        # is still found next to the executable
        get_filename_component(VC_VCHOST_DIR ${VC_ROMBIOS_FILE} DIRECTORY)
        add_test(NAME vchost_default_rom_via_path
            COMMAND /bin/sh -c "exec vchost --frames 1")
        set_tests_properties(vchost_default_rom_via_path PROPERTIES
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
            ENVIRONMENT "PATH=${VC_VCHOST_DIR}:/usr/bin:/bin")
    endif()
endif()

# the generated hardware constants must match sdk/n32hw.json (05 3.9)
if(TARGET vc_n32hwgen)
    add_test(NAME hw_constants_up_to_date
        COMMAND ${CMAKE_BINARY_DIR}/n32hwgen -check -root ${PROJECT_SOURCE_DIR})
endif()

# n32mpu assembles its sample; n32asm reads the include file it writes (11 3.13)
if(TARGET vc_n32mpu AND TARGET vc_n32asm)
    set(VC_MPU_SAMPLE_DIR ${CMAKE_CURRENT_BINARY_DIR}/mpu)
    file(MAKE_DIRECTORY ${VC_MPU_SAMPLE_DIR})
    file(WRITE ${VC_MPU_SAMPLE_DIR}/use_labels.s
        ".include \"dot.inc\"\n.text\n    li a0, start\n    li a1, vec_a_DMA\n    li a2, vec_b_DMA\n")
    add_test(NAME n32mpu_sample
        COMMAND ${VC_N32MPU_EXECUTABLE} -o dot.mpuc -inc dot.inc ${PROJECT_SOURCE_DIR}/tools/n32mpu/testdata/dot.s
        WORKING_DIRECTORY ${VC_MPU_SAMPLE_DIR})
    add_test(NAME n32mpu_sample_disasm
        COMMAND ${VC_N32MPU_EXECUTABLE} -d dot.mpuc
        WORKING_DIRECTORY ${VC_MPU_SAMPLE_DIR})
    add_test(NAME n32mpu_inc_read_by_n32asm
        COMMAND ${VC_N32ASM_EXECUTABLE} use_labels.s -o use_labels.rscv
        WORKING_DIRECTORY ${VC_MPU_SAMPLE_DIR})
    set_tests_properties(n32mpu_sample_disasm n32mpu_inc_read_by_n32asm PROPERTIES DEPENDS n32mpu_sample)
    # the MPUC payload packed as an asset (11 step 9), and the cartridge checked by the emulator
    if(TARGET vc_n32pack AND TARGET sample_cartridge)
        configure_file(${CMAKE_CURRENT_SOURCE_DIR}/mpu/mpu.json ${VC_MPU_SAMPLE_DIR}/mpu.json COPYONLY)
        add_test(NAME n32mpu_pack
            COMMAND ${VC_N32PACK_EXECUTABLE} -o mpu.n32 mpu.json
            WORKING_DIRECTORY ${VC_MPU_SAMPLE_DIR})
        add_test(NAME n32mpu_pack_valid
            COMMAND vc_cartcheck ${VC_MPU_SAMPLE_DIR}/mpu.n32)
        set_tests_properties(n32mpu_pack PROPERTIES DEPENDS n32mpu_sample)
        set_tests_properties(n32mpu_pack_valid PROPERTIES DEPENDS n32mpu_pack
            PASS_REGULAR_EXPRESSION "cartridge valid, 2 chunks indexed")
    endif()
    set_tests_properties(n32mpu_sample_disasm PROPERTIES PASS_REGULAR_EXPRESSION "fmac f0, f1, f2  x:\\(r0\\)\\+, f1  y:\\(r4\\)\\+, f2")
endif()

# the audio note table must match tools/n32notetab (10 3.7, 3.8)
if(TARGET vc_n32notetab)
    add_test(NAME note_table_up_to_date
        COMMAND ${CMAKE_BINARY_DIR}/n32notetab -check -root ${PROJECT_SOURCE_DIR})
endif()

# the MPU sin table and its vectors must match tools/n32sintab (11 3.5.1)
if(TARGET vc_n32sintab)
    add_test(NAME mpu_sin_table_up_to_date
        COMMAND ${CMAKE_BINARY_DIR}/n32sintab -check -root ${PROJECT_SOURCE_DIR})
endif()
if(TARGET vc_n32asm)
    configure_file(${PROJECT_SOURCE_DIR}/sdk/include/n32hw.inc ${CMAKE_CURRENT_BINARY_DIR}/sdk/n32hw.inc COPYONLY)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/sdk/hw_include_twice.s ${CMAKE_CURRENT_BINARY_DIR}/sdk/hw_include_twice.s COPYONLY)
    add_test(NAME hw_include_twice
        COMMAND ${VC_N32ASM_EXECUTABLE} hw_include_twice.s -o hw_include_twice.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # n32sdk.inc included twice, then n32hw.inc: the guards make it a no-op (16 3.1)
    add_test(NAME sdk_n32sdk_inc_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sdk/inc_twice.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -o inc_twice.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/debug.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_debug_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/debug.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o debug_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/mem.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_mem_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/mem.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o mem_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/fmt.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_fmt_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/fmt.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o fmt_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/text.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_text_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/text.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o text_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/time.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_time_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/time.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o time_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/thread.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_thread_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/thread.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o thread_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/input.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_input_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/input.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o input_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/fixed.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_fixed_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/fixed.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o fixed_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/rand.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_rand_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/rand.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o rand_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/oam.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_oam_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/oam.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o oam_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
    # sdk/lib/asset.s assembled alone: it includes what it needs (16 3.1)
    add_test(NAME sdk_asset_alone
        COMMAND ${VC_N32ASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/sdk/lib/asset.s
                -I ${PROJECT_SOURCE_DIR}/sdk/include -I ${PROJECT_SOURCE_DIR}/sdk/lib -o asset_alone.rscv
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdk)
endif()
