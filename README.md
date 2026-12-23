# Universal LIB

An arm64-v8a C++17 Scotland2 native library that hooks the OpenXR loader to
render a head-locked FPS counter and optional status window. It targets Unity
OpenXR titles, including Animal Company and GTag-style movement games, and
works with GLES or Vulkan session bindings. Rendering uses CPU-written Android
surfaces through `XR_KHR_android_surface_swapchain`.

## Compatibility

This is a best-effort native mod, not a universal Unity plugin. Each target game
must load Scotland2 early mods, use `libopenxr_loader.so`, and expose its
Android Java VM in `XrInstanceCreateInfoAndroidKHR`. The mod intercepts both
`xrGetInstanceProcAddr` lookups and the loader's exported core OpenXR entry
points; this supports games that call core functions through direct imports
instead of looking them up through GIPA. The mod requests the
surface-swapchain and refresh-rate extensions when creating the OpenXR instance;
if a runtime rejects them, it retries without the optional refresh extension
and then falls back to the game's original extension list. Without the surface
extension the game continues normally but the overlay is unavailable. It does
not include anti-cheat bypasses or concealment features.

## Build

Requires CMake 3.22+, Ninja, and Android NDK 27.2.12479018. The workflow installs
the NDK with `sdkmanager`, downloads Dobby and Khronos OpenXR headers, then produces `build/libuniversal_lib.so` for
`arm64-v8a`. GitHub Actions uploads only `libuniversal_lib.so` as a downloadable
artifact on pushes to `main`, version tags, or manual dispatch. Tag builds also
publish that same standalone `.so` as a release asset, following the existing
release format.

## Install with ADB

Patch the game with Scotland2 first. Replace `com.example.game` with the
Android package ID for the game, then run:

```sh
PACKAGE=com.example.game
adb shell mkdir -p "/sdcard/ModData/$PACKAGE/Modloader/early_mods"
adb push build/libuniversal_lib.so \
  "/sdcard/ModData/$PACKAGE/Modloader/early_mods/libuniversal_lib.so"
```

Force-stop and restart the game after copying. Scotland2 must be configured to
load files from `early_mods`. To inspect startup or drawing errors:

```sh
adb pull "/sdcard/Android/data/$PACKAGE/files/universal-lib-status.txt"
```

The mod exports Scotland2 `setup()` and `load()` entry points. Build output and
release uploads contain only the `.so`; no QMOD is generated.

## Configuration

On startup, the library writes `universal-lib.ini` and
`universal-lib-status.txt` in `/sdcard/Android/data/<package>/files/`. See
[`config.ini.example`](config.ini.example).

- `x`, `y`: normalized position of the detailed window in the view (default center).
- `width_m`: detailed window width in meters; height follows the surface aspect ratio.
- `update_ms`: minimum interval between text redraws.
- `visible`: `1` to show the detailed window initially, `0` to hide it.

The small FPS counter remains visible. Left squeeze + left trigger toggles the
larger status window (the game must create, bind, and poll those OpenXR actions).
The status window includes FPS, frame time, estimated 1% low, detected graphics
API, overlay state, and the most recent overlay error.

FPS and frame time use recent OpenXR display-time deltas. The displayed 1% low
is an estimate based on the slowest sample in a fixed 120-frame window.
Performance text is green at/above 90% of the reported headset refresh rate,
yellow at/above 75%, and red below that. If
`XR_FB_display_refresh_rate` is unavailable, the comparison defaults to 90 Hz.

## Before using on a headset

Test Lethal Ape Redux and other Unity/OpenXR games on a headset: Scotland2
early-mod load and exports, runtime extension support, two Surface swapchains, alpha blending
and placement, GLES/Vulkan detection and composition, left squeeze/trigger
action bindings, status-file contents on setup/draw failures, session
recreation, and frame-time overhead. Build success alone cannot validate
runtime composition or game-specific loader compatibility.
