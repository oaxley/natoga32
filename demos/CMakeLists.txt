# demo cartridges built on the SDK (n32asm + n32pack): build/demos/<name>.n32
#
# each demo is demos/<name>/main.s + demos/<name>/<name>.json; the sources are
# assembled in place, the outputs go to build/demos/

if(NOT (TARGET vc_n32asm AND TARGET vc_n32pack))
    message(STATUS "n32asm or n32pack not available: the demos will not be built")
    return()
endif()

set(VC_DEMOS_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(VC_SDK_DIR ${PROJECT_SOURCE_DIR}/sdk)
file(GLOB VC_SDK_FILES ${VC_SDK_DIR}/include/*.inc ${VC_SDK_DIR}/lib/*.s)
set(VC_DEMO_CARTS)

foreach(VC_DEMO text)
    set(VC_DEMO_SRC ${CMAKE_CURRENT_SOURCE_DIR}/${VC_DEMO})
    configure_file(${VC_DEMO_SRC}/${VC_DEMO}.json ${VC_DEMOS_DIR}/${VC_DEMO}.json COPYONLY)
    add_custom_command(
        OUTPUT ${VC_DEMOS_DIR}/${VC_DEMO}.rscv ${VC_DEMOS_DIR}/${VC_DEMO}.sym
        COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_DEMO_SRC}/main.s
                -I ${VC_SDK_DIR}/include -I ${VC_SDK_DIR}/lib -B ${VC_SDK_DIR}/assets
                -f rscv -o ${VC_DEMO}.rscv --sym ${VC_DEMO}.sym
        WORKING_DIRECTORY ${VC_DEMOS_DIR}
        DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_DEMO_SRC}/main.s ${VC_SDK_FILES}
                ${VC_SDK_DIR}/assets/font8x8.bin ${VC_SDK_DIR}/assets/font.pal
        COMMENT "Assembling the demo ${VC_DEMO}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${VC_DEMOS_DIR}/${VC_DEMO}.n32
        COMMAND ${VC_N32PACK_EXECUTABLE} -o ${VC_DEMO}.n32 ${VC_DEMO}.json
        WORKING_DIRECTORY ${VC_DEMOS_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_DEMOS_DIR}/${VC_DEMO}.json
                ${VC_DEMOS_DIR}/${VC_DEMO}.rscv ${VC_DEMOS_DIR}/${VC_DEMO}.sym
        COMMENT "Packing the demo ${VC_DEMO}"
        VERBATIM
    )
    list(APPEND VC_DEMO_CARTS ${VC_DEMOS_DIR}/${VC_DEMO}.n32)
endforeach()

add_custom_target(demos ALL DEPENDS ${VC_DEMO_CARTS})
set(VC_DEMOS_DIR ${VC_DEMOS_DIR} PARENT_SCOPE)
