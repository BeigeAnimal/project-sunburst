cmake_minimum_required(VERSION 3.22)
project(AgentBuilder LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(IMGUI_DIR "${REPO_ROOT}/sdk/thirdparty/imgui")
set(STB_DIR "${REPO_ROOT}/sdk/thirdparty/stb")
set(JSON_DIR "${REPO_ROOT}/sdk/thirdparty/inja/third_party/include")
set(MINIZ_DIR "${REPO_ROOT}/thirdparty/XenosRecomp/thirdparty/smol-v/testing/external/miniz")
set(TP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

if(WIN32)
    enable_language(RC)
endif()

add_executable(AgentBuilder WIN32
    src/main.cpp
    src/agent_builder.rc
    src/bone_mapper.cpp
    src/bendy_bones.cpp
    src/game_anims.cpp
    src/texture_converter.cpp
    src/fbx_importer.cpp
    src/agent_project.cpp
    src/preview_d3d12.cpp
    src/ui_app.cpp

    # Third-party single-file libraries
    "${TP_DIR}/ufbx.c"
    "${TP_DIR}/bc7enc.c"
    "${MINIZ_DIR}/miniz.c"

    # Dear ImGui (reused from sdk/thirdparty/imgui)
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx12.cpp"
)

target_include_directories(AgentBuilder PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TP_DIR}"
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${STB_DIR}"
    "${JSON_DIR}"
    "${MINIZ_DIR}"
)

target_compile_definitions(AgentBuilder PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    MINIZ_NO_ZLIB_COMPATIBLE_NAMES
)

if(MSVC)
    target_compile_options(AgentBuilder PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
        $<$<COMPILE_LANGUAGE:CXX>:/MP>
        $<$<COMPILE_LANGUAGE:C>:/w>
    )
    target_link_options(AgentBuilder PRIVATE /ENTRY:mainCRTStartup /SUBSYSTEM:WINDOWS)
endif()

target_link_libraries(AgentBuilder PRIVATE
    d3d12
    dxgi
    d3dcompiler
    dxguid
    bcrypt
    comdlg32
    ole32
    shell32
    dwmapi
    user32
    gdi32
)

set_target_properties(AgentBuilder PROPERTIES
    OUTPUT_NAME "AgentBuilder"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
