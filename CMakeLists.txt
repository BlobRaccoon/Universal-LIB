cmake_minimum_required(VERSION 3.22)
project(universal_lib LANGUAGES C CXX)

if (NOT ANDROID)
    message(FATAL_ERROR "Build with the Android NDK toolchain (arm64-v8a).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(ANDROID_ABI arm64-v8a CACHE STRING "" FORCE)
set(ANDROID_PLATFORM android-26 CACHE STRING "" FORCE)

include(FetchContent)
set(DOBBY_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(DOBBY_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(Plugin.SymbolResolver OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    dobby
    GIT_REPOSITORY https://github.com/jmpews/Dobby.git
    GIT_TAG 5dfc8546954ce3b3198132ab13fddb89ee92cdd7
    GIT_SHALLOW TRUE
)
FetchContent_GetProperties(dobby)
if (NOT dobby_POPULATED)
    FetchContent_Populate(dobby)
    # Dobby's upstream AArch64 bridge uses Mach-O page relocations; emit ELF relocations for Android.
    set(DOBBY_ARM64_BRIDGE
        "${dobby_SOURCE_DIR}/source/TrampolineBridge/ClosureTrampolineBridge/arm64/closure_bridge_arm64.asm")
    file(READ "${DOBBY_ARM64_BRIDGE}" DOBBY_ARM64_BRIDGE_SOURCE)
    string(REPLACE
           "adrp TMP_REG_0, cdecl(common_closure_bridge_handler)@PAGE\nadd TMP_REG_0, TMP_REG_0, cdecl(common_closure_bridge_handler)@PAGEOFF"
           "adrp TMP_REG_0, :got:cdecl(common_closure_bridge_handler)\nldr TMP_REG_0, [TMP_REG_0, :got_lo12:cdecl(common_closure_bridge_handler)]"
           DOBBY_ARM64_BRIDGE_SOURCE "${DOBBY_ARM64_BRIDGE_SOURCE}")
    file(WRITE "${DOBBY_ARM64_BRIDGE}" "${DOBBY_ARM64_BRIDGE_SOURCE}")

    # Break upstream's common/platform include cycle and align Linux module metadata with its headers.
    set(DOBBY_COMMON_HEADER "${dobby_SOURCE_DIR}/source/dobby/common.h")
    file(READ "${DOBBY_COMMON_HEADER}" DOBBY_COMMON_SOURCE)
    string(REPLACE "#include \"common/os_arch_features.h\""
                   "#include \"PlatformUnifiedInterface/platform.h\""
                   DOBBY_COMMON_SOURCE "${DOBBY_COMMON_SOURCE}")
    file(WRITE "${DOBBY_COMMON_HEADER}" "${DOBBY_COMMON_SOURCE}")

    set(DOBBY_PLATFORM_HEADER
        "${dobby_SOURCE_DIR}/source/PlatformUnifiedInterface/platform.h")
    file(READ "${DOBBY_PLATFORM_HEADER}" DOBBY_PLATFORM_SOURCE)
    string(APPEND DOBBY_PLATFORM_SOURCE "\n#include \"common/os_arch_features.h\"\n")
    file(WRITE "${DOBBY_PLATFORM_HEADER}" "${DOBBY_PLATFORM_SOURCE}")

    set(DOBBY_LINUX_RUNTIME
        "${dobby_SOURCE_DIR}/source/Backend/UserMode/PlatformUtil/Linux/ProcessRuntime.cc")
    file(READ "${DOBBY_LINUX_RUNTIME}" DOBBY_LINUX_RUNTIME_SOURCE)
    string(REPLACE "a.start < b.start" "a.start() < b.start()"
                   DOBBY_LINUX_RUNTIME_SOURCE "${DOBBY_LINUX_RUNTIME_SOURCE}")
    string(REPLACE "module.load_address" "module.base"
                   DOBBY_LINUX_RUNTIME_SOURCE "${DOBBY_LINUX_RUNTIME_SOURCE}")
    file(WRITE "${DOBBY_LINUX_RUNTIME}" "${DOBBY_LINUX_RUNTIME_SOURCE}")

    set(DOBBY_POSIX_PATCH_SOURCE
        "${dobby_SOURCE_DIR}/source/Backend/UserMode/ExecMemory/code-patch-tool-posix.cc")
    file(READ "${DOBBY_POSIX_PATCH_SOURCE}" DOBBY_POSIX_PATCH)
    string(REPLACE "#include \"core/arch/Cpu.h\"" ""
                   DOBBY_POSIX_PATCH "${DOBBY_POSIX_PATCH}")
    file(WRITE "${DOBBY_POSIX_PATCH_SOURCE}" "${DOBBY_POSIX_PATCH}")
endif()
add_subdirectory("${dobby_SOURCE_DIR}" "${dobby_BINARY_DIR}")

FetchContent_Declare(
    openxr_headers
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG release-1.1.36
    GIT_SHALLOW TRUE
)
FetchContent_GetProperties(openxr_headers)
if (NOT openxr_headers_POPULATED)
    FetchContent_Populate(openxr_headers)
endif()

add_library(universal_lib SHARED
    native/src/config.cpp
    native/src/core.cpp
    native/src/entry_sl2.cpp
    native/src/overlay.cpp
    native/src/render_gles.cpp
)
target_include_directories(universal_lib PRIVATE "${openxr_headers_SOURCE_DIR}/include")
target_compile_definitions(universal_lib PRIVATE
    XR_USE_PLATFORM_ANDROID
    XR_USE_GRAPHICS_API_OPENGL_ES
    XR_USE_GRAPHICS_API_VULKAN
)
target_compile_options(universal_lib PRIVATE -Wall -Wextra -Werror)
target_link_libraries(universal_lib PRIVATE dobby_static android log dl EGL GLESv2)
set_target_properties(universal_lib PROPERTIES OUTPUT_NAME "universal_lib")
