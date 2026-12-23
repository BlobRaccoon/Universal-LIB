# Universal LIB

An arm64-v8a C++17 Scotland2 native library that hooks the OpenXR loader and
attempts to add a head-locked FPS/performance quad. It is intended for Unity
OpenXR titles, including Animal Company and GTag-style movement games. It uses
`XR_KHR_android_surface_swapchain` and writes pixels to the returned Android
`Surface`; it does not depend on the game's OpenGL ES or Vulkan renderer.

## Compatibility

This is a best-effort native mod, not a universal Unity plugin. Each target game
must load Scotland2 native libraries, use `libopenxr_loader.so`, enable
`XR_KHR_android_surface_swapchain`, and expose its Android activity in
`XrInstanceCreateInfoAndroidKHR`. If any requirement is missing, the mod logs
the failure and passes the original OpenXR calls through without an overlay.
It does not inject itself into games or install game-specific patches.

## Build

Requires CMake 3.22+, Ninja, and Android NDK 27.2.12479018. The workflow installs
the NDK with `sdkmanager`, downloads Dobby and Khronos OpenXR headers, then produces `build/libuniversal_lib.so` for
`arm64-v8a`. GitHub Actions uploads only `libuniversal_lib.so` as a downloadable
artifact on pushes to `main`, version tags, or manual dispatch; pushing a `v*`
tag also publishes the standalone library as a GitHub release asset. There is
no QMOD packaging step.

Install the `.so` using the target game's Scotland2-compatible mod setup. A
plain `.so` is not itself a QuestPatcher `.qmod` installer package.

## Configuration

On the first successful OpenXR Android instance creation, the library writes
`universal-lib.ini` in the app's external-files directory when the Android
activity is available. If that path cannot be obtained, it checks
`/sdcard/Universal-LIB/universal-lib.ini`. See
[`config.ini.example`](config.ini.example).

- `x`, `y`: normalized view coordinates from 0 to 1 (default near top-right).
- `width_m`: quad width in meters; height follows the surface aspect ratio.
- `update_ms`: minimum interval between text redraws.
- `visible`: `1` to show initially, `0` to hide.

The left-controller grip + trigger combo toggles visibility when the game
creates/binds and polls matching OpenXR actions. Apps that do not expose those
actions cannot use the combo; edit `visible` in the config instead.

FPS and frame time use recent OpenXR display-time deltas. The displayed 1% low
is an estimate based on the slowest sample in a fixed 120-frame window.
Performance text is green at/above 90% of the reported headset refresh rate,
yellow at/above 75%, and red below that. If
`XR_FB_display_refresh_rate` is unavailable, the comparison defaults to 90 Hz.

## Before using on a headset

Test extension availability, swapchain pixel format and Surface buffer layout
on each target runtime. Verify install/load order, rendering for both GLES and
Vulkan apps, the head-locked position, controller action bindings, lifecycle
cleanup, and frame-time overhead on-device. The build alone cannot validate
runtime composition or permission behavior.
