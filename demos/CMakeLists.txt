# demo cartridges built on the SDK (n32asm + n32pack): build/demos/<name>.n32
#
# each demo is demos/<name>/main.s + demos/<name>/<name>.json; the sources are
# assembled in place, the outputs go to build/demos/ (the manifest and the SDK
# font files are copied there), the asset ids to build/demos/<name>/assets.inc

if(NOT (TARGET vc_n32asm AND TARGET vc_n32pack))
    message(STATUS "n32asm or n32pack not available: the demos will not be built")
    return()
endif()

set(VC_DEMOS_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(VC_SDK_DIR ${PROJECT_SOURCE_DIR}/sdk)
file(GLOB VC_SDK_FILES CONFIGURE_DEPENDS ${VC_SDK_DIR}/include/*.inc ${VC_SDK_DIR}/lib/*.s
    ${VC_SDK_DIR}/lib/*.inc)
set(VC_DEMO_CARTS)

# the SDK font files are copied next to the manifests: asset paths are relative
set(VC_DEMO_ASSETS)
foreach(VC_DEMO_ASSET font8x8.bin font.pal)
    configure_file(${VC_SDK_DIR}/assets/${VC_DEMO_ASSET} ${VC_DEMOS_DIR}/${VC_DEMO_ASSET} COPYONLY)
    list(APPEND VC_DEMO_ASSETS ${VC_DEMOS_DIR}/${VC_DEMO_ASSET})
endforeach()

foreach(VC_DEMO text pad)
    set(VC_DEMO_SRC ${CMAKE_CURRENT_SOURCE_DIR}/${VC_DEMO})
    set(VC_DEMO_INC ${VC_DEMOS_DIR}/${VC_DEMO})            # its assets.inc, one per demo
    configure_file(${VC_DEMO_SRC}/${VC_DEMO}.json ${VC_DEMOS_DIR}/${VC_DEMO}.json COPYONLY)
    file(MAKE_DIRECTORY ${VC_DEMO_INC})
    add_custom_command(
        OUTPUT ${VC_DEMO_INC}/assets.inc
        COMMAND ${VC_N32PACK_EXECUTABLE} -inc ${VC_DEMO_INC}/assets.inc ${VC_DEMO}.json
        WORKING_DIRECTORY ${VC_DEMOS_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_DEMOS_DIR}/${VC_DEMO}.json
        COMMENT "Generating the asset ids of the demo ${VC_DEMO}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${VC_DEMOS_DIR}/${VC_DEMO}.rscv ${VC_DEMOS_DIR}/${VC_DEMO}.sym
        COMMAND ${VC_N32ASM_EXECUTABLE} ${VC_DEMO_SRC}/main.s
                -I ${VC_DEMO_INC} -I ${VC_SDK_DIR}/include -I ${VC_SDK_DIR}/lib
                -f rscv -o ${VC_DEMO}.rscv --sym ${VC_DEMO}.sym
        WORKING_DIRECTORY ${VC_DEMOS_DIR}
        DEPENDS vc_n32asm ${VC_N32ASM_EXECUTABLE} ${VC_DEMO_SRC}/main.s ${VC_SDK_FILES}
                ${VC_DEMO_INC}/assets.inc
        COMMENT "Assembling the demo ${VC_DEMO}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${VC_DEMOS_DIR}/${VC_DEMO}.n32
        COMMAND ${VC_N32PACK_EXECUTABLE} -o ${VC_DEMO}.n32 ${VC_DEMO}.json
        WORKING_DIRECTORY ${VC_DEMOS_DIR}
        DEPENDS vc_n32pack ${VC_N32PACK_EXECUTABLE} ${VC_DEMOS_DIR}/${VC_DEMO}.json
                ${VC_DEMOS_DIR}/${VC_DEMO}.rscv ${VC_DEMOS_DIR}/${VC_DEMO}.sym ${VC_DEMO_ASSETS}
        COMMENT "Packing the demo ${VC_DEMO}"
        VERBATIM
    )
    list(APPEND VC_DEMO_CARTS ${VC_DEMOS_DIR}/${VC_DEMO}.n32)
endforeach()

add_custom_target(demos ALL DEPENDS ${VC_DEMO_CARTS})
set(VC_DEMOS_DIR ${VC_DEMOS_DIR} PARENT_SCOPE)
