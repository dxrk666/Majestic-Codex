cmake_minimum_required(VERSION 3.24)

# Ensure CMAKE_MSVC_RUNTIME_LIBRARY is honored across all subprojects (/MT)
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(MajesticCodex VERSION 1.0.0 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Majestic Codex targets Windows (Win32 + D3D11 + DirectComposition).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# ---------------------------------------------------------------------------
# Third-party dependencies (pinned releases, statically linked with /MT)
# ---------------------------------------------------------------------------

# 1. FreeType (static, lean config for imgui_freetype Cyrillic rasterization)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-13-3
    GIT_SHALLOW    TRUE
)

# 2. Dear ImGui (pinned tag, Win32 + DX11 + FreeType)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE
)

# 3. nlohmann/json (header-only)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(freetype imgui nlohmann_json)

# Build Dear ImGui as a clean static library with FreeType enabled
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${imgui_SOURCE_DIR}/misc/freetype/imgui_freetype.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${imgui_SOURCE_DIR}/misc/freetype
)
target_compile_definitions(imgui_lib PUBLIC
    IMGUI_ENABLE_FREETYPE
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    UNICODE
    _UNICODE
)
target_link_libraries(imgui_lib PUBLIC freetype d3d11 dxgi)

if(MSVC)
    target_compile_options(imgui_lib PRIVATE /utf-8 /guard:cf /W0)
    target_compile_options(freetype PRIVATE /guard:cf /W0)
endif()

# ---------------------------------------------------------------------------
# Embedded Inter font (downloaded once into resources/fonts/ if not present)
# ---------------------------------------------------------------------------
set(INTER_FONT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/Inter-Regular.ttf")
if(NOT EXISTS "${INTER_FONT_FILE}")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts")
    file(DOWNLOAD
        "https://cdn.jsdelivr.net/gh/rsms/inter@v4.1/docs/font-files/Inter-Regular.ttf"
        "${INTER_FONT_FILE}"
        STATUS INTER_DL_STATUS
        TIMEOUT 20
        SHOW_PROGRESS
    )
    list(GET INTER_DL_STATUS 0 INTER_DL_CODE)
    if(NOT INTER_DL_CODE EQUAL 0)
        file(REMOVE "${INTER_FONT_FILE}")
        # Fallback mirror: Google Fonts Inter static Regular
        file(DOWNLOAD
            "https://github.com/google/fonts/raw/main/ofl/inter/Inter%5Bopsz%2Cwght%5D.ttf"
            "${INTER_FONT_FILE}"
            STATUS INTER_DL_STATUS2
            TIMEOUT 20
            SHOW_PROGRESS
        )
        list(GET INTER_DL_STATUS2 0 INTER_DL_CODE2)
        if(NOT INTER_DL_CODE2 EQUAL 0)
            file(REMOVE "${INTER_FONT_FILE}")
            message(WARNING "Could not download Inter font automatically; runtime will fall back to Segoe UI.")
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# Core logic static library: mcodex_core (shared by app + unit tests)
# ---------------------------------------------------------------------------
add_library(mcodex_core STATIC
    src/core/LawDatabase.cpp
    src/core/TextNormalizer.cpp
    src/core/SearchEngine.cpp
    src/core/Calculator.cpp
    src/core/TimerManager.cpp
    src/core/DatabaseUpdater.cpp
)
target_include_directories(mcodex_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/resources
)
target_compile_definitions(mcodex_core PUBLIC
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)
target_link_libraries(mcodex_core PUBLIC
    nlohmann_json::nlohmann_json
    winhttp
    bcrypt
    winmm
)
if(MSVC)
    target_compile_options(mcodex_core PRIVATE
        /W4
        /utf-8
        /permissive-
        /Zc:__cplusplus
        /EHsc
        /MP
        /guard:cf
        /sdl
        $<$<CONFIG:Release>:/O2 /Oi /GL>
    )
endif()

# ---------------------------------------------------------------------------
# Main executable: Majestic_Codex.exe
# ---------------------------------------------------------------------------
add_executable(Majestic_Codex WIN32
    src/main.cpp
    src/app/AppConfig.cpp
    src/app/SingleInstance.cpp
    src/app/TrayIcon.cpp
    src/app/HotkeyManager.cpp
    src/app/OverlayApp.cpp
    src/render/DCompRenderer.cpp
    src/render/MiniHudWindow.cpp
    src/ui/Theme.cpp
    src/ui/CodexUi.cpp
    resources/app.rc
    resources/app.manifest
)

target_include_directories(Majestic_Codex PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/resources
)

target_compile_definitions(Majestic_Codex PRIVATE
    MCODEX_VERSION_STR="1.0.0"
)

if(EXISTS "${INTER_FONT_FILE}")
    target_compile_definitions(Majestic_Codex PRIVATE MCODEX_HAS_EMBEDDED_INTER=1)
    message(STATUS "Embedding Inter font from: ${INTER_FONT_FILE}")
endif()

# Ensure rc.exe always recompiles app.rc whenever embedded icon/logo/database assets change
set(MCODEX_RC_DEPS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/logo_128.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/servers/los-angeles.json"
)
if(EXISTS "${INTER_FONT_FILE}")
    list(APPEND MCODEX_RC_DEPS "${INTER_FONT_FILE}")
endif()
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc"
    PROPERTIES OBJECT_DEPENDS "${MCODEX_RC_DEPS}"
)

target_link_libraries(Majestic_Codex PRIVATE
    mcodex_core
    imgui_lib
    d3d11
    dxgi
    dcomp
    d2d1
    dwrite
    dwmapi
    shcore
    shell32
    user32
    gdi32
    ole32
    windowscodecs
)

# ---------------------------------------------------------------------------
# MSVC Compiler & PE Hardening Flags (SPEC.md Section 2.3)
# ---------------------------------------------------------------------------
if(MSVC)
    target_compile_options(Majestic_Codex PRIVATE
        /W4
        /utf-8
        /permissive-
        /Zc:__cplusplus
        /EHsc
        /MP
        /guard:cf
        /sdl
        $<$<CONFIG:Release>:/O2 /Oi /GL>
    )

    target_link_options(Majestic_Codex PRIVATE
        /SUBSYSTEM:WINDOWS
        /MANIFEST:EMBED
        /MANIFESTUAC:NO
        /GUARD:CF
        /CETCOMPAT
        /DYNAMICBASE
        /NXCOMPAT
        /HIGHENTROPYVA
        /DEPENDENTLOADFLAG:0x800
        $<$<NOT:$<CONFIG:Debug>>:/INCREMENTAL:NO>
        $<$<NOT:$<CONFIG:Debug>>:/BREPRO>
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

# ---------------------------------------------------------------------------
# C++20 Core Unit Tests (CTest)
# ---------------------------------------------------------------------------
enable_testing()
add_executable(mcodex_core_tests
    tests/core_tests.cpp
)
target_link_libraries(mcodex_core_tests PRIVATE mcodex_core)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/data" MCODEX_DATA_CMAKE_PATH)
target_compile_definitions(mcodex_core_tests PRIVATE
    "MCODEX_DATA_DIR=\"${MCODEX_DATA_CMAKE_PATH}\""
)
if(MSVC)
    target_compile_options(mcodex_core_tests PRIVATE
        /W4
        /utf-8
        /permissive-
        /Zc:__cplusplus
        /EHsc
        /MP
        /guard:cf
        $<$<CONFIG:Release>:/O2 /Oi /GL>
    )
    target_link_options(mcodex_core_tests PRIVATE
        /GUARD:CF
        $<$<CONFIG:Release>:/LTCG>
    )
endif()
add_test(NAME mcodex_core_tests COMMAND mcodex_core_tests)
