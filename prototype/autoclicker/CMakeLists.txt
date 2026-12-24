cmake_minimum_required(VERSION 3.22)
project(universal_autoclicker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(openxr
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG 8cac056c63b2191f7daff24bfb7e5349e67482ad)
FetchContent_GetProperties(openxr)
if(NOT openxr_POPULATED)
    FetchContent_Populate(openxr)
endif()

add_library(universal_autoclicker SHARED layer.cpp)
target_include_directories(universal_autoclicker PRIVATE "${openxr_SOURCE_DIR}/include")
target_compile_options(universal_autoclicker PRIVATE -Wall -Wextra -Werror)

if(NOT ANDROID)
    enable_testing()
    add_executable(layer_test tests/layer_test.cpp)
    target_include_directories(layer_test PRIVATE "${openxr_SOURCE_DIR}/include")
    target_link_libraries(layer_test PRIVATE universal_autoclicker)
    target_compile_options(layer_test PRIVATE -Wall -Wextra -Werror)
    add_test(NAME layer_test COMMAND layer_test)
endif()
