# Universal LIB

An FPS overlay for Quest games that use OpenXR, built as an arm64-v8a Scotland2 native mod. It shows a small FPS counter and an optional status window.

> **Note:** Despite the name, it won't work with every game. Only use it where mods are allowed. Online games may ban you for mods or overlays.

## Features

- Head-locked FPS counter
- Status window with FPS, frame time, estimated 1% low, graphics API and errors
- Colour-coded performance text
- Supports OpenGL ES and Vulkan
- Writes a status file explaining setup problems

## Requirements

- A game already patched with Scotland2 that loads `early_mods`
- The game uses `libopenxr_loader.so`
- For Vulkan sessions or `renderer=surface`, the headset runtime supports
  `XR_KHR_android_surface_swapchain`; the experimental GLES renderer does not
  require that extension
- ADB on your computer

VrApi games are not supported.

## Experimental rooted launcher

The separate launcher prototype attempts to start a selected app with the overlay,
without patching the game. It requires root, a version of Tiramisu that stages
`/data/local/tmp/.tiramisu/frida-inject`, and a game that permits modding. Some
Tiramisu versions stage the injector when their scripts feature is started.
If the injector is unavailable, the launcher reports an error.

The launcher and injector have not been tested on a headset. Android access
controls, the injector version, or loading too late can prevent the overlay
from working. The bundled overlay has previously crashed Lethal Ape Redux and
other games; using this launcher does not fix those crashes. The launcher can
force-stop the selected game after an injection attempt. It does not modify
game files or bypass anti-cheat.

The `Build Quest launcher prototype` Actions workflow produces the experimental
`Universal-LIB-launcher-prototype` APK artifact. Download and install it only
if you accept these limitations. Approve root access only if you trust the app.

## Download or build

Open the **Actions** tab, select a successful **Build Quest mod** run, and download the `Universal-LIB-arm64-v8a` artifact. Unzip it to get `libuniversal_lib.so`.

The workflow runs on pushes to `main`, on tags, or manually. Tagged builds also attach the `.so` to a release.

To build locally you need CMake 3.22+, Ninja, Git and Android NDK 27.2.12479018:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=26 -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Install

Replace `com.example.game` with the game's package ID. Run this from the folder containing the `.so`:

```sh
PACKAGE=com.example.game
adb shell mkdir -p "/sdcard/ModData/$PACKAGE/Modloader/early_mods"
adb push libuniversal_lib.so "/sdcard/ModData/$PACKAGE/Modloader/early_mods/"
```

Then force-stop and restart the game. These commands use Mac/Linux shell syntax. On Windows, replace `$PACKAGE` with the package ID by hand.

To uninstall:

```sh
adb shell rm "/sdcard/ModData/$PACKAGE/Modloader/early_mods/libuniversal_lib.so"
```

## Controls

Hold **left grip + left trigger** to show or hide the status window. The small counter stays visible. The toggle only works if the game itself uses those inputs.

## Configuration

The mod creates `universal-lib.ini` in `/sdcard/Android/data/<package>/files/`. See [`config.ini.example`](config.ini.example).

| Setting | Meaning |
| --- | --- |
| `x`, `y` | Status window position (0 to 1) |
| `width_m` | Status window width in metres |
| `update_ms` | Minimum time between redraws |
| `visible` | `1` shows the window at startup, `0` hides it |
| `renderer` | `auto`, `surface`, or `gles`; `vulkan` is not implemented yet |
| `backend` | `auto` or `openxr`; `vrapi` is not implemented yet |

Restart the game after editing.

On this development branch, `auto` attempts a regular GLES swapchain in an
OpenGL ES session and falls back to the Android surface renderer if swapchain
setup fails. Vulkan sessions still use the existing surface renderer. The new
GLES renderer needs headset testing, especially context restoration and image
orientation.

## Reading the numbers

Text is green at 90% or more of the headset refresh rate, yellow at 75% or more, and red below that. If the refresh rate is unavailable, 90 Hz is assumed. The 1% low is an estimate from the last 120 frames.

## Troubleshooting

```sh
adb pull "/sdcard/Android/data/$PACKAGE/files/universal-lib-status.txt"
adb logcat -s UniversalLIB
```

| Problem | Likely cause |
| --- | --- |
| No status file | The mod didn't load, or the file couldn't be written |
| No `libopenxr_loader.so` | The game uses VrApi or a built-in loader |
| Game never called OpenXR | The game bypasses the hooks, or the mod loaded too late |
| Surface creation failed | The runtime or game setup rejected the overlay |
| Game crashes on launch | Remove the mod and save the logcat output |

## Testing status

A successful build doesn't prove the mod works in a game. Check these on a headset:

- [ ] Mod loads and writes the status file
- [ ] Counter and window are readable and placed well
- [ ] OpenGL ES and Vulkan games
- [ ] Toggle controls
- [ ] Sleep, resume and session restart
- [ ] Performance with the overlay on

This project includes no anti-cheat bypasses or concealment features.
