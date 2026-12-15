cmake_minimum_required(VERSION 3.25)

# library name
set(VC_NAME "vc")

# source files
set(VC_SOURCES
    src/core/audio/audio.cpp
    src/core/audio/fm_operator.cpp
    src/core/audio/fm_voice.cpp
    src/core/audio/macro.cpp
    src/core/audio/player.cpp
    src/core/audio/sample_voice.cpp
    src/core/audio/track.cpp
    src/core/cartridge/cartridge.cpp
    src/core/cpu/cpu.cpp
    src/core/cpu/cpu_thread.cpp
    src/core/crc32.cpp
    src/core/dma/dma.cpp
    src/core/input/input.cpp
    src/core/memcard/format.cpp
    src/core/memcard/memcard.cpp
    src/core/memory/memory.cpp
    src/core/mpu/mpu.cpp
    src/core/mpu/mpu_decode.cpp
    src/core/mpu/mpu_float.cpp
    src/core/scheduler.cpp
    src/core/video/video.cpp
    src/core/video/video_compose.cpp
    src/console.cpp
    src/vc.cpp
)

set(VC_HEADERS
    include/vc/vc.h
    include/vc/events.h
    include/vc/exceptions.h
    include/vc/hw.h
    include/vc/types.h

    src/core/audio/audio.h
    src/core/audio/fm_operator.h
    src/core/audio/fm_tables.h
    src/core/audio/fm_voice.h
    src/core/audio/macro.h
    src/core/audio/note_table.h
    src/core/audio/player.h
    src/core/audio/sample_voice.h
    src/core/audio/track.h
    src/core/cartridge/cartridge.h
    src/core/constants.h
    src/core/cpu/cpu.h
    src/core/cpu/cpu_thread.h
    src/core/cpu/csr.h
    src/core/cpu/decoders.h
    src/core/cpu/helpers.h
    src/core/crc32.h
    src/core/dma/dma.h
    src/core/input/input.h
    src/core/memcard/format.h
    src/core/memcard/memcard.h
    src/core/memory/memory.h
    src/core/memory/zones.h
    src/core/mpu/mpu.h
    src/core/mpu/mpu_decode.h
    src/core/mpu/mpu_float.h
    src/core/mpu/mpu_sin_table.h
    src/core/video/video.h
    src/console.h
)

# library target
if(VC_BUILD_SHARED)
    add_library(${VC_NAME} SHARED ${VC_SOURCES} ${VC_HEADERS})
else()
    add_library(${VC_NAME} STATIC ${VC_SOURCES} ${VC_HEADERS})
endif()


target_include_directories(${VC_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# enable position-independent code for shared library
set_target_properties(${VC_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)

# Installation
install(TARGETS ${VC_NAME}
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
)

install(DIRECTORY include/${VC_NAME}
    DESTINATION include
)

# MPU: bit-exact float results on every host (11 3.4); no fma contraction chosen by the compiler
set_source_files_properties(src/core/mpu/mpu.cpp src/core/mpu/mpu_float.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
