# =============================================================================
#  VISUALHZR SUITE  —  top-level build
#
#  This repository is organised as a *suite* from day one: every plugin of the
#  future pack lives in plugins/<Name> and links the shared module
#  modules/suite_core (theme engine, look & feel, widgets, realtime utils) and
#  the shared assets (fonts).  Adding a new plugin = add one sub-directory.
# =============================================================================
cmake_minimum_required(VERSION 3.22)

# macOS: universal binaries (Apple Silicon + Intel), runs on macOS 11+
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

# Windows: link the C++ runtime statically, so the plugin is one self-contained
# DLL.  Hosts ship their own (often older) MSVC runtime; a plugin that needs a
# newer one can fail to load or crash while the DAW scans it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Patch version = CI build number (0 for local builds): every build that reaches a user
# carries a distinct, increasing version (splash screen, window title, installer name)
set(SUITE_BUILD_NUMBER "0" CACHE STRING "Build number (CI run number) = patch version")
project(Visualhzr VERSION 0.1.${SUITE_BUILD_NUMBER} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---- Brand identity: change these in ONE place --------------------------------
set(SUITE_COMPANY_NAME   "Visualhzr"          CACHE STRING "Vendor name shown in DAWs")
set(SUITE_MANUFACTURER   "Vhzr"                CACHE STRING "4-char manufacturer code (1 uppercase min.)")
set(SUITE_BUNDLE_PREFIX  "com.visualhzr"       CACHE STRING "Reverse-DNS bundle prefix")
set(SUITE_COMPANY_URL    ""                    CACHE STRING "Vendor website (some DAWs show it; empty until there is one)")
set(SUITE_BUILD_ID       "local"               CACHE STRING "Build identifier shown in diagnostics (CI passes the git commit)")

# ---- Optional formats ---------------------------------------------------------
set(SUITE_AAX_SDK_PATH "" CACHE PATH "Path to the Avid AAX SDK (enables the AAX/Pro Tools build)")
option(SUITE_COPY_AFTER_BUILD "Copy plugins to the system plugin folders after building" OFF)
option(SUITE_LTO "Link-time optimisation (slower builds, slightly faster plugin; used for releases)" ON)

# ---- JUCE ---------------------------------------------------------------------
#  -DJUCE_SOURCE_DIR=/path/to/JUCE  uses a local checkout (offline builds),
#  otherwise the pinned tag is fetched from GitHub.
set(SUITE_JUCE_TAG "9.0.7")
if(JUCE_SOURCE_DIR)
    add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/juce")
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${SUITE_JUCE_TAG}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
endif()

if(SUITE_AAX_SDK_PATH)
    juce_set_aax_sdk_path("${SUITE_AAX_SDK_PATH}")
endif()

# ---- Shared code + assets for the whole pack ----------------------------------
juce_add_module("${CMAKE_CURRENT_SOURCE_DIR}/modules/suite_core")

# Windows: the Direct3D passes of the worlds drawn by the graphics card are compiled now, not on the user's computer (there it took seconds)
if(WIN32)
    add_executable(suite_compile_shaders tools/shaders/CompileShaders.cpp)
    set(SUITE_SHADERS "${CMAKE_BINARY_DIR}/generated/GpuPassesCompiled.h")
    set(SUITE_GUI "${CMAKE_CURRENT_SOURCE_DIR}/modules/suite_core/gui")
    file(GLOB SUITE_SHADER_TEXTS CONFIGURE_DEPENDS "${SUITE_GUI}/Gpu*.h")
    add_custom_command(OUTPUT "${SUITE_SHADERS}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/generated"
        COMMAND suite_compile_shaders "${SUITE_SHADERS}"
        DEPENDS suite_compile_shaders ${SUITE_SHADER_TEXTS}
        COMMENT "Compiling the 3D worlds for Direct3D"
        VERBATIM)
    add_custom_target(suite_shaders DEPENDS "${SUITE_SHADERS}")
    add_dependencies(suite_core suite_shaders)
    target_include_directories(suite_core INTERFACE "${CMAKE_BINARY_DIR}/generated")
    target_compile_definitions(suite_core INTERFACE SUITE_COMPILED_SHADERS=1)
endif()

juce_add_binary_data(suite_assets
    HEADER_NAME SuiteAssets.h
    NAMESPACE   SuiteAssets
    SOURCES
        resources/fonts/JetBrainsMono-Regular.ttf
        resources/fonts/JetBrainsMono-Bold.ttf
        resources/fonts/Bangers-Regular.ttf
        resources/fonts/PlanetKosmos.ttf
        resources/icon/icon_256.png)
set_target_properties(suite_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- Plugins -------------------------------------------------------------------
add_subdirectory(plugins/Visualhzr)

# ---- Dev tools -------------------------------------------------------------------
option(SUITE_BUILD_TOOLS "Build the preview app (renders the UI with a synthetic signal) and the tests" OFF)
option(SUITE_BUILD_TESTS "Build only the measurement tests (used by CI)" OFF)
if(SUITE_BUILD_TOOLS)
    add_subdirectory(tools/Preview)
elseif(SUITE_BUILD_TESTS)
    add_subdirectory(tools/Preview EXCLUDE_FROM_ALL)        # (CI builds it when it needs it, after the installers)
endif()
if(SUITE_BUILD_TOOLS OR SUITE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
