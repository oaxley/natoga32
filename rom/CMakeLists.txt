cmake_minimum_required(VERSION 3.25)

# Boot ROM: rom/boot.s assembled with n32asm into rombios.sys, next to vchost.
# Needs n32asm (built by tools/) and Python 3 with Pillow (to convert the assets).

find_package(Python3 COMPONENTS Interpreter)

set(VC_ROM_HAS_PILLOW FALSE)
if(Python3_Interpreter_FOUND)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import PIL"
        RESULT_VARIABLE VC_ROM_PILLOW_RESULT
        OUTPUT_QUIET ERROR_QUIET
    )
    if(VC_ROM_PILLOW_RESULT EQUAL 0)
        set(VC_ROM_HAS_PILLOW TRUE)
    endif()
endif()

if(NOT TARGET vc_n32asm)
    message(WARNING "n32asm not available: the boot ROM (rombios) will not be built")
    return()
endif()
if(NOT VC_ROM_HAS_PILLOW)
    message(WARNING "Python 3 with Pillow not found: the boot ROM (rombios) will not be built")
    return()
endif()

set(VC_ROMBIOS_FILE ${CMAKE_BINARY_DIR}/core/host/rombios.sys)
set(VC_ROMBIOS_FILE ${VC_ROMBIOS_FILE} PARENT_SCOPE)

set(VC_ROM_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/boot.s)
# boot.s includes the other ROM sources: any change rebuilds the image
file(GLOB VC_ROM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.s ${CMAKE_CURRENT_SOURCE_DIR}/*.inc)
set(VC_ROM_ASSET_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(VC_ROM_LOGO ${VC_ROM_ASSET_DIR}/logo.raw)
set(VC_ROM_FONT ${VC_ROM_ASSET_DIR}/font.raw)

# the source is assembled in place: the generated assets are found through
# -B (.incbin), the hardware constants through -I sdk/include (14 3.15)
set(VC_ROM_INCLUDE_DIR ${PROJECT_SOURCE_DIR}/sdk/include)
set(VC_ROM_HW_INC ${VC_ROM_INCLUDE_DIR}/n32hw.inc)
set(VC_ROM_SYS_INC ${VC_ROM_INCLUDE_DIR}/n32sys.inc)

# logo and font assets
add_custom_command(
    OUTPUT ${VC_ROM_LOGO} ${VC_ROM_FONT}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_assets.py
            ${CMAKE_CURRENT_SOURCE_DIR}/assets/playerone.png ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_assets.py
            ${CMAKE_CURRENT_SOURCE_DIR}/assets/playerone.png
    COMMENT "Converting the boot ROM assets"
    VERBATIM
)

# the ROM image
add_custom_command(
    OUTPUT ${VC_ROMBIOS_FILE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/core/host
    COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_ROM_SOURCE} -f rom -o ${VC_ROMBIOS_FILE} -I ${VC_ROM_INCLUDE_DIR} -B ${VC_ROM_ASSET_DIR}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_ROM_SOURCES} ${VC_ROM_HW_INC} ${VC_ROM_SYS_INC}
            ${VC_ROM_LOGO} ${VC_ROM_FONT}
    COMMENT "Assembling the boot ROM"
    VERBATIM
)

add_custom_target(rombios ALL DEPENDS ${VC_ROMBIOS_FILE})

# input test ROM: shows the input registers (12); run it with vchost --rombios inputs.sys
set(VC_INPUTS_ROM_FILE ${CMAKE_BINARY_DIR}/core/host/inputs.sys)
set(VC_INPUTS_ROM_FILE ${VC_INPUTS_ROM_FILE} PARENT_SCOPE)
set(VC_INPUTS_ROM_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/tests/inputs.s)
add_custom_command(
    OUTPUT ${VC_INPUTS_ROM_FILE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/core/host
    COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_INPUTS_ROM_SOURCE} -f rom -o ${VC_INPUTS_ROM_FILE} -I ${VC_ROM_INCLUDE_DIR} -B ${VC_ROM_ASSET_DIR}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_INPUTS_ROM_SOURCE} ${VC_ROM_HW_INC} ${VC_ROM_FONT}
    COMMENT "Assembling the input test ROM"
    VERBATIM
)
add_custom_target(inputs_rom ALL DEPENDS ${VC_INPUTS_ROM_FILE})

# audio test ROM: plays the first ATRK asset of a cartridge (10); run it with
# vchost --rombios audio.sys music.n32 (template: rom/tests/music.json)
set(VC_AUDIO_ROM_FILE ${CMAKE_BINARY_DIR}/core/host/audio.sys)
set(VC_AUDIO_ROM_FILE ${VC_AUDIO_ROM_FILE} PARENT_SCOPE)
set(VC_AUDIO_ROM_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/tests/audio.s)
add_custom_command(
    OUTPUT ${VC_AUDIO_ROM_FILE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/core/host
    COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_AUDIO_ROM_SOURCE} -f rom -o ${VC_AUDIO_ROM_FILE} -I ${VC_ROM_INCLUDE_DIR} -B ${VC_ROM_ASSET_DIR}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_AUDIO_ROM_SOURCE} ${VC_ROM_HW_INC} ${VC_ROM_FONT}
    COMMENT "Assembling the audio test ROM"
    VERBATIM
)
add_custom_target(audio_rom ALL DEPENDS ${VC_AUDIO_ROM_FILE})
