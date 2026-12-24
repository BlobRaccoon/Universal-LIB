# Universal LIB

Universal LIB is an **experimental Quest FPS overlay** and rooted Android
launcher. The launcher tries to start a selected game with the native overlay
inside its process, without QuestPatcher or modifying the game's files.

> **Prototype:** The launcher has not been tested on a headset. The included
> overlay has crashed Lethal Ape Redux and other games. This launcher does not
> fix those crashes, and the overlay may not appear or the game may not start.
> Use it only with games that allow mods.

## Download and install

1. Download `Universal-LIB-Launcher.apk` from the
   [experimental launcher release](https://github.com/BlobRaccoon/Universal-LIB/releases/tag/launcher-v0.1.0).
2. Sideload the APK onto your Quest. It appears as **Universal LIB Launcher**
   in your installed apps.
3. Open it, select a permitted game, and choose **Launch with FPS overlay**.
   Confirm the warning and approve the root request if you trust the app.
4. If the game does not start or remains suspended, return to the launcher and
   choose **Stop launched game**. Launcher status can be copied from the app.

The APK is a debug-signed prototype, not a production release. A future APK
signed with a different key may require uninstalling this one before installing.
Older releases contain standalone Scotland2 libraries rather than the launcher.

## Requirements and compatibility

- An arm64 Quest headset with root and an Android `su` command.
- A Tiramisu installation that provides an executable
  `/data/local/tmp/.tiramisu/frida-inject`. Availability varies by version;
  some versions stage it when their scripts feature starts. If it is missing,
  the launcher reports an error.
- A game that permits mods and uses `libopenxr_loader.so`. Games using VrApi or
  an incompatible OpenXR loader are not supported.
- For the surface renderer, the runtime must support
  `XR_KHR_android_surface_swapchain`.

The launcher uses the existing Tiramisu injector; it does not include Frida.
Android access controls, incompatible injector versions, or injection timing
may prevent the library from loading. No anti-cheat bypass or concealment is
provided. Do not use the launcher where modding is prohibited.

## Overlay

The overlay is intended to show a head-locked FPS counter and an optional
status panel with frame time, estimated 1% low, graphics API, and error status.
Numbers are colored relative to the reported headset refresh rate; 90 Hz is
used if it cannot be obtained. The estimate uses up to 300 recent frames.

Hold **left grip + left trigger** to toggle the status panel; the small counter
is intended to remain visible. This depends on the game exposing and polling
the corresponding OpenXR actions.

In an OpenGL ES session, `renderer=auto` tries the experimental GLES swapchain
renderer and falls back to the Android surface renderer if setup fails. Vulkan
sessions use the surface renderer, not a dedicated Vulkan renderer. Neither
path has been verified with this launcher on a headset.

### Configuration

The overlay attempts to create `universal-lib.ini` under
`/sdcard/Android/data/<game-package>/files/`. Restart the game after editing.
See [`config.ini.example`](config.ini.example).

| Setting | Meaning |
| --- | --- |
| `x`, `y` | Status panel position, from 0 to 1 |
| `width_m` | Panel width in metres |
| `update_ms` | Minimum time between redraws |
| `visible` | `1` shows the panel at startup; `0` hides it |
| `renderer` | `auto`, `surface`, or `gles`; `vulkan` is not implemented |
| `backend` | `auto` or `openxr`; `vrapi` is not implemented |

## Troubleshooting

The launcher's status distinguishes a reported library load from a confirmed
working overlay. If the injector is missing, check your Tiramisu version and
its scripts feature. If root is denied, approve access only if you trust the
launcher. If the game crashes, stop using the overlay for that game; the
existing crash is not yet diagnosed.

When available, the overlay writes `universal-lib-status.txt` in the same game
files directory as the configuration and logs under the `UniversalLIB` tag.
The absence of a file does not establish whether the game loaded the library.

## Building

The [launcher build workflow](.github/workflows/launcher.yml) builds the
arm64 native library and debug APK. Its Actions artifact is named
`Universal-LIB-launcher-prototype`.

For a local native build, install CMake 3.22+, Ninja, Git and Android NDK
27.2.12479018, then run:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=26 -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

For the launcher, also install Java 17, Gradle 8.9, Android SDK platform 35 and
build-tools 35.0.0. Copy the native output into its generated asset directory
before building:

```sh
mkdir -p launcher/app/build/generated/overlay
cp build/libuniversal_lib.so launcher/app/build/generated/overlay/
gradle -p launcher --no-daemon assembleDebug
```

The APK is `launcher/app/build/outputs/apk/debug/app-debug.apk`. The separate
native workflow and legacy Scotland2 entry points remain available for users
who already use the mod loader; they are not required by the launcher.

## Repository layout

| Path | Contents |
| --- | --- |
| `launcher/` | Android launcher, Frida loader script and loader tests |
| `native/src/` | C++ OpenXR overlay and Scotland2 entry points |
| `native/tests/` | Native configuration and frame-statistics tests |
| `config.ini.example` | Example overlay settings |
| `CMakeLists.txt` | Native Android build |
| `.github/workflows/` | APK and standalone native-library builds |

## Headset testing still needed

Installation and root approval, Tiramisu injector availability, game startup,
overlay loading, GLES/Vulkan display, controller toggle, sleep/resume, and
performance all require testing on an actual headset.
