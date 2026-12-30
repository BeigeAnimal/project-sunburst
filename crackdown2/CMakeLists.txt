# crackdown2 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(crackdown2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(rexglue 0.15.0 REQUIRED CONFIG)
rexglue_project(crackdown2 OUTPUT_DIR generated/default)

# Sources
set(CRACKDOWN2_SOURCES
    src/main.cpp
    src/hooks_autoinput.cpp
    src/kbm_input.cpp
    src/mouse_menu.cpp
    src/prompt_glyphs.cpp
    src/host_tuning.cpp
    src/hooks_intro.cpp
    src/hooks_frametime.cpp
    src/hooks_framerate.cpp
    src/hooks_cpu_perf.cpp
    src/hooks_cpu_perf_wave12.cpp
    src/hooks_cpu_perf_wave13.cpp
    src/hooks_cpu_perf_wave14.cpp
    src/hooks_cpu_perf_wave15.cpp
    src/hooks_cpu_perf_wave16.cpp
    src/hooks_cpu_perf_wave17.cpp
    src/hooks_cpu_perf_wave18.cpp
    src/hooks_cpu_perf_wave19.cpp
    src/hooks_cpu_perf_wave20.cpp
    src/hooks_cpu_perf_wave21.cpp
    src/hooks_cpu_perf_wave22.cpp
    src/hooks_cpu_perf_wave23.cpp
    src/hooks_cpu_perf_wave24.cpp
    src/hooks_cpu_perf_wave25.cpp
    src/hooks_live.cpp
    src/hooks_graphics_menu.cpp
    src/hooks_kttc.cpp
    src/hooks_custom_agent.cpp
    src/custom_agent/avatar_cache_crypto.cpp
    src/custom_agent/cd2agent_bundle.cpp
    src/custom_agent/custom_agent_p2p.cpp
    src/custom_agent/custom_agent_registry.cpp
    src/custom_agent/custom_agent_renderer.cpp
    src/renderer/d3d12_backend.cpp
    src/renderer/d3d12_immediate_drawer.cpp
    src/renderer/shader_cache.cpp
    src/renderer/aa_pass.cpp
    src/renderer/ao_pass.cpp
    src/renderer/d3d_device.cpp
    src/renderer/d3d_hooks.cpp
    src/ap/ap_probe.cpp
    src/ap/bridge.cpp
    src/ap/catalog.cpp
    src/ap/client.cpp
    src/ap/session_state.cpp
    common/toml_edit.cpp
)

if(WIN32)
    enable_language(RC)
    add_executable(crackdown2 WIN32 ${CRACKDOWN2_SOURCES} src/crackdown2.rc)
else()
    add_executable(crackdown2 ${CRACKDOWN2_SOURCES})
endif()

# Native D3D12 renderer: no Xenia xenos GPU plugin.
rexglue_setup_target(crackdown2)
set_target_properties(crackdown2 PROPERTIES OUTPUT_NAME ProjectSunburst-Game)

# Optional x86-64-v3 (AVX2/BMI2/FMA/LZCNT) for renderer and recompiled guest code.
# Leaves xxHash untouched (it uses runtime DISPATCH=ON AVX2/SSE2 selection).
option(CD2_ENABLE_X86_64_V3 "Build crackdown2 with -march=x86-64-v3 (AVX2/BMI2/FMA)" ON)
if(CD2_ENABLE_X86_64_V3 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(crackdown2 PRIVATE -march=x86-64-v3)
    if(TARGET crackdown2_recompiled)
        target_compile_options(crackdown2_recompiled PRIVATE -march=x86-64-v3)
    endif()
endif()

# XenosRecomp (reblue-XenosRecomp) runtime Xbox 360 shader translator + DXC
set(XENOS_RECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/XenosRecomp")
if(NOT TARGET fmt::fmt)
    set(_cd2_saved_shared_libs "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF)
    set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
    add_subdirectory("${XENOS_RECOMP_ROOT}/thirdparty/fmt" "${CMAKE_CURRENT_BINARY_DIR}/xenos_fmt" EXCLUDE_FROM_ALL)
    set(BUILD_SHARED_LIBS "${_cd2_saved_shared_libs}")
endif()
if(NOT TARGET Microsoft::DirectXShaderCompiler)
    add_subdirectory("${XENOS_RECOMP_ROOT}/thirdparty/dxc-bin" "${CMAKE_CURRENT_BINARY_DIR}/xenos_dxc_bin" EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET xxHash::xxhash)
    set(XXHASH_BUILD_XXHSUM OFF CACHE BOOL "" FORCE)
    set(DISPATCH ON CACHE BOOL "" FORCE)
    add_subdirectory("${XENOS_RECOMP_ROOT}/thirdparty/xxHash/cmake_unofficial" "${CMAKE_CURRENT_BINARY_DIR}/xenos_xxhash" EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET smolv)
    add_library(smolv STATIC "${XENOS_RECOMP_ROOT}/thirdparty/smol-v/source/smolv.cpp")
    target_include_directories(smolv PUBLIC "${XENOS_RECOMP_ROOT}/thirdparty/smol-v/source")
endif()

add_library(xenos_recomp_lib STATIC
    "${XENOS_RECOMP_ROOT}/XenosRecomp/shader_recompiler.cpp"
    "${XENOS_RECOMP_ROOT}/XenosRecomp/dxc_compiler.cpp"
)
target_include_directories(xenos_recomp_lib PUBLIC "${XENOS_RECOMP_ROOT}/XenosRecomp")
target_precompile_headers(xenos_recomp_lib PRIVATE "${XENOS_RECOMP_ROOT}/XenosRecomp/pch.h")
target_compile_definitions(xenos_recomp_lib PUBLIC REBLUE_RECOMP)
target_compile_definitions(xenos_recomp_lib PRIVATE _CRT_SECURE_NO_WARNINGS)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(xenos_recomp_lib PRIVATE -Wno-switch -Wno-unused-variable -Wno-null-arithmetic -fms-extensions)
endif()
target_link_libraries(xenos_recomp_lib PUBLIC
    fmt::fmt
    xxHash::xxhash
    smolv
    Microsoft::DirectXShaderCompiler
    Microsoft::DXIL
)
if(TARGET libzstd_static)
    target_link_libraries(xenos_recomp_lib PUBLIC libzstd_static)
elseif(TARGET zstd::libzstd_static)
    target_link_libraries(xenos_recomp_lib PUBLIC zstd::libzstd_static)
else()
    target_include_directories(xenos_recomp_lib PUBLIC "${XENOS_RECOMP_ROOT}/thirdparty/zstd/lib")
endif()

target_link_libraries(crackdown2 PRIVATE xenos_recomp_lib)
if(WIN32)
    target_include_directories(crackdown2 PRIVATE "${XENOS_RECOMP_ROOT}/thirdparty/smol-v/testing/external/miniz")
    target_link_libraries(crackdown2 PRIVATE d3d12 dxgi dxguid comctl32 windowscodecs ole32 bcrypt crypt32)
    # NVIDIA DLSS / DLAA (NGX SDK)
    set(DLSS_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/DLSS")
    if(EXISTS "${DLSS_SDK_ROOT}/include/nvsdk_ngx.h")
        target_include_directories(crackdown2 PRIVATE "${DLSS_SDK_ROOT}/include")
        target_link_libraries(crackdown2 PRIVATE "${DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib")
        target_compile_definitions(crackdown2 PRIVATE CRACKDOWN2_HAS_DLSS=1)
        add_custom_command(TARGET crackdown2 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${DLSS_SDK_ROOT}/lib/Windows_x86_64/rel/nvngx_dlss.dll"
                $<TARGET_FILE_DIR:crackdown2>
        )
    endif()

    # Intel XeSS Native AA (loaded dynamically from libxess.dll next to the executable)
    set(XESS_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/xess")
    if(EXISTS "${XESS_SDK_ROOT}/inc/xess/xess_d3d12.h")
        target_include_directories(crackdown2 PRIVATE "${XESS_SDK_ROOT}/inc")
        target_compile_definitions(crackdown2 PRIVATE CRACKDOWN2_HAS_XESS=1)
        if(EXISTS "${XESS_SDK_ROOT}/bin/libxess.dll")
            add_custom_command(TARGET crackdown2 POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${XESS_SDK_ROOT}/bin/libxess.dll"
                    $<TARGET_FILE_DIR:crackdown2>
            )
        endif()
    endif()

    # Copy dxcompiler.dll and dxil.dll next to ProjectSunburst-Game.exe for runtime DXIL compilation
    add_custom_command(TARGET crackdown2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Microsoft::DirectXShaderCompiler>
            $<TARGET_FILE_DIR:crackdown2>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Microsoft::DXIL>
            $<TARGET_FILE_DIR:crackdown2>
    )

    # Copy Kenney CC0 KB&M outline prompt glyphs next to ProjectSunburst-Game.exe
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/prompts/kbm")
        add_custom_command(TARGET crackdown2 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/prompts/kbm"
                "$<TARGET_FILE_DIR:crackdown2>/prompts/kbm"
        )
    endif()
endif()

# RexLiveless Guide (Xbox LIVE replacement for online co-op and multiplayer)
find_package(SDL3 REQUIRED CONFIG)
include("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/rexglue_guide/CMakeLists.txt")
rexglue_guide_attach(crackdown2)
target_link_libraries(crackdown2 PRIVATE SDL3::SDL3)
# Compat shim for upstream RexLiveless pr-9-sdk against rexglue v0.14.0 SettingMode rename
# (keeps thirdparty/rexglue_guide completely unmodified).
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/rexglue_guide/src/guide_config.cpp"
    PROPERTIES COMPILE_DEFINITIONS
    "SettingLife=SettingMode;life=mode;kRestart=kRequiresRestart;kStartupOnly=kInitOnly"
)

# Archipelago (src/ap): TOML from the SDK's third-party tree, nlohmann/json from inja.
set(CRACKDOWN2_THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/thirdparty")
target_include_directories(crackdown2 PRIVATE
    "${CRACKDOWN2_THIRDPARTY}/tomlplusplus/include" "${CRACKDOWN2_THIRDPARTY}/inja/third_party/include")

# AP catalog: one versioned JSON for the C++ bridge and the apworld, embedded as bytes (string literals this
# size exceed compiler limits). Same scheme as Crackdown 1.
set(AP_CATALOG "${CMAKE_CURRENT_SOURCE_DIR}/ap/catalog.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AP_CATALOG}")
file(READ "${AP_CATALOG}" _ap_hex HEX)
string(LENGTH "${_ap_hex}" _ap_len)
math(EXPR _ap_bytes "${_ap_len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _ap_array "${_ap_hex}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ap_generated/ap_catalog_data.h.tmp"
    "// Generated from crackdown2/ap/catalog.json; do not edit.\n#pragma once\n"
    "inline constexpr unsigned char kCatalogJson[] = {${_ap_array}};\n"
    "inline constexpr unsigned long kCatalogJsonSize = ${_ap_bytes};\n")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/ap_generated/ap_catalog_data.h.tmp"
    "${CMAKE_CURRENT_BINARY_DIR}/ap_generated/ap_catalog_data.h" COPYONLY)
target_include_directories(crackdown2 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ap_generated")

# Public-symbol PDB on Windows: link-only (no -g), so debugger frames show sub_XXXXXXXX (guest address).
# /DEBUG turns off lld's default /OPT:REF,ICF, so restore them explicitly.
if(WIN32)
    target_link_options(crackdown2 PRIVATE -Wl,/DEBUG:FULL -Wl,/OPT:REF,/OPT:ICF)
endif()
