cmake_minimum_required(VERSION 3.25)

# Go tools: the n32asm assembler, the n32mpu MPU assembler, the n32pack cartridge packer and the n32card
# memory card tool, built next to the top-level build directory. Each is rebuilt whenever one of its Go
# sources changes.
# n32asmlib is the front end shared by the assemblers (11 3.13); go.work links
# the modules, and each assembler's go.mod also points at ../n32asmlib.

find_program(VC_GO_EXECUTABLE go)

if(NOT VC_GO_EXECUTABLE)
    message(WARNING "Go not found: n32asm, n32mpu, n32pack and n32card will not be built")
    return()
endif()

set(VC_N32ASM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32asm)
set(VC_N32ASM_EXECUTABLE ${CMAKE_BINARY_DIR}/n32asm)
set(VC_N32ASMLIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32asmlib)
set(VC_N32PACK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32pack)
set(VC_N32PACK_EXECUTABLE ${CMAKE_BINARY_DIR}/n32pack)

# n32asm
file(GLOB_RECURSE VC_N32ASM_SOURCES CONFIGURE_DEPENDS
    ${VC_N32ASM_DIR}/*.go
    ${VC_N32ASM_DIR}/go.mod
    ${VC_N32ASM_DIR}/go.sum
    ${VC_N32ASMLIB_DIR}/*.go
    ${VC_N32ASMLIB_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32ASM_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32ASM_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32ASM_DIR}
    DEPENDS ${VC_N32ASM_SOURCES}
    COMMENT "Building n32asm"
    VERBATIM
)
add_custom_target(vc_n32asm ALL DEPENDS ${VC_N32ASM_EXECUTABLE})

# n32pack
file(GLOB_RECURSE VC_N32PACK_SOURCES CONFIGURE_DEPENDS
    ${VC_N32PACK_DIR}/*.go
    ${VC_N32PACK_DIR}/go.mod
    ${VC_N32PACK_DIR}/go.sum
)
add_custom_command(
    OUTPUT ${VC_N32PACK_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32PACK_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32PACK_DIR}
    DEPENDS ${VC_N32PACK_SOURCES}
    COMMENT "Building n32pack"
    VERBATIM
)
add_custom_target(vc_n32pack ALL DEPENDS ${VC_N32PACK_EXECUTABLE})

# n32card: the memory card tool (13 3.17)
set(VC_N32CARD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32card)
set(VC_N32CARD_EXECUTABLE ${CMAKE_BINARY_DIR}/n32card)
file(GLOB_RECURSE VC_N32CARD_SOURCES CONFIGURE_DEPENDS
    ${VC_N32CARD_DIR}/*.go
    ${VC_N32CARD_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32CARD_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32CARD_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32CARD_DIR}
    DEPENDS ${VC_N32CARD_SOURCES}
    COMMENT "Building n32card"
    VERBATIM
)
add_custom_target(vc_n32card ALL DEPENDS ${VC_N32CARD_EXECUTABLE})

# n32mpu: the MPU assembler (11 3.13), on the same front end n32asmlib
set(VC_N32MPU_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32mpu)
set(VC_N32MPU_EXECUTABLE ${CMAKE_BINARY_DIR}/n32mpu)
file(GLOB_RECURSE VC_N32MPU_SOURCES CONFIGURE_DEPENDS
    ${VC_N32MPU_DIR}/*.go
    ${VC_N32MPU_DIR}/go.mod
    ${VC_N32ASMLIB_DIR}/*.go
    ${VC_N32ASMLIB_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32MPU_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32MPU_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32MPU_DIR}
    DEPENDS ${VC_N32MPU_SOURCES}
    COMMENT "Building n32mpu"
    VERBATIM
)
add_custom_target(vc_n32mpu ALL DEPENDS ${VC_N32MPU_EXECUTABLE})

set(VC_N32ASM_EXECUTABLE ${VC_N32ASM_EXECUTABLE} PARENT_SCOPE)
set(VC_N32MPU_EXECUTABLE ${VC_N32MPU_EXECUTABLE} PARENT_SCOPE)
set(VC_N32PACK_EXECUTABLE ${VC_N32PACK_EXECUTABLE} PARENT_SCOPE)

# n32hwgen: writes the hardware constants from sdk/n32hw.json (05 3.9).
# The generated files are committed, so the C++ build does not run it; the
# ctest hw_constants_up_to_date checks that they match the JSON
set(VC_N32HWGEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32hwgen)
set(VC_N32HWGEN_EXECUTABLE ${CMAKE_BINARY_DIR}/n32hwgen)
file(GLOB_RECURSE VC_N32HWGEN_SOURCES CONFIGURE_DEPENDS
    ${VC_N32HWGEN_DIR}/*.go
    ${VC_N32HWGEN_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32HWGEN_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32HWGEN_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32HWGEN_DIR}
    DEPENDS ${VC_N32HWGEN_SOURCES}
    COMMENT "Building n32hwgen"
    VERBATIM
)
add_custom_target(vc_n32hwgen ALL DEPENDS ${VC_N32HWGEN_EXECUTABLE})

# n32sintab: writes the MPU sin table and its reference vectors (11 3.5.1) with math/big.
# The generated files are committed, so the C++ build does not run it; the ctest
# mpu_sin_table_up_to_date checks that they match what it would write
set(VC_N32SINTAB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32sintab)
set(VC_N32SINTAB_EXECUTABLE ${CMAKE_BINARY_DIR}/n32sintab)
file(GLOB_RECURSE VC_N32SINTAB_SOURCES CONFIGURE_DEPENDS
    ${VC_N32SINTAB_DIR}/*.go
    ${VC_N32SINTAB_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32SINTAB_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32SINTAB_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32SINTAB_DIR}
    DEPENDS ${VC_N32SINTAB_SOURCES}
    COMMENT "Building n32sintab"
    VERBATIM
)
add_custom_target(vc_n32sintab ALL DEPENDS ${VC_N32SINTAB_EXECUTABLE})

# n32notetab: writes the audio note table (10 3.7, 3.8) with exact integer rounding.
# The generated file is committed; the ctest note_table_up_to_date checks it
set(VC_N32NOTETAB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/n32notetab)
set(VC_N32NOTETAB_EXECUTABLE ${CMAKE_BINARY_DIR}/n32notetab)
file(GLOB_RECURSE VC_N32NOTETAB_SOURCES CONFIGURE_DEPENDS
    ${VC_N32NOTETAB_DIR}/*.go
    ${VC_N32NOTETAB_DIR}/go.mod
)
add_custom_command(
    OUTPUT ${VC_N32NOTETAB_EXECUTABLE}
    COMMAND ${VC_GO_EXECUTABLE} build -o ${VC_N32NOTETAB_EXECUTABLE} .
    WORKING_DIRECTORY ${VC_N32NOTETAB_DIR}
    DEPENDS ${VC_N32NOTETAB_SOURCES}
    COMMENT "Building n32notetab"
    VERBATIM
)
add_custom_target(vc_n32notetab ALL DEPENDS ${VC_N32NOTETAB_EXECUTABLE})
