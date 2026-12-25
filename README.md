# Universal LIB

Universal LIB is an **experimental Quest FPS overlay** and rooted Android
launcher. The launcher tries to start a selected game with an overlay inside
its process, without QuestPatcher or modifying the game's files.

> **Prototype:** The launcher has not been tested on a headset. The included
> overlay has crashed Lethal Ape Redux and other games. This launcher does not
> fix those crashes, and the overlay may not appear or the game may not start.
> Use it only with games that allow mods.

## Download and install

1. Download `Universal-LIB-Launcher-0.1.0-diagnostics.apk` from the
   [experimental launcher release](https://github.com/BlobRaccoon/Universal-LIB/releases/tag/launcher-v0.1.0).
2. Sideload the APK onto your Quest. It appears as **Universal LIB Launcher**
   in your installed apps.
3. On Android 11 or later, open Android settings from the launcher. If an app
   information page appears, tap **Open**. Enable **Wireless debugging** in
   Developer options, select **Pair device with pairing code**, and enter the
   six-digit code in the launcher while the dialog is open. The launcher tries
   to discover both ports automatically and then connect.
4. Choose **Check root access**. If root is confirmed, select a permitted game
   and choose **Launch with FPS overlay**.
5. If the game does not start or remains suspended, return to the launcher and
   choose **Stop launched game**. Launcher status can be copied from the app.

The APK is a debug-signed prototype, not a production-signed release. A future
APK signed with a different key may require uninstalling this one before
installing.

## Requirements and compatibility

- An arm64 Quest headset running Android 11 or later, with wireless debugging
  enabled and root available to its ADB shell (either already root or via `su`).
- A game that permits mods. Unity UI mode requires a compatible Unity IL2CPP
  game that retains the needed Unity camera and legacy TextMesh APIs.
- The OpenXR modes require `libopenxr_loader.so`. Games using VrApi or an
  incompatible OpenXR loader are not supported by these modes.
- For the OpenXR surface renderer, the runtime must support
  `XR_KHR_android_surface_swapchain`.

The launcher bundles Frida's arm64 `frida-inject` 17.32.1 and does not require
Tiramisu's staged injector. Android access controls, runtime compatibility, or
injection timing may still prevent it from running or loading the library.
No anti-cheat bypass or concealment is provided. Do not use the launcher where
modding is prohibited.

The **Tools** tab opens installed Tiramisu, SukiSU Nova and Lightning Launcher when they can
be found; unavailable apps are dimmed. App visibility and custom package names
can affect detection.

## Overlay

Unity UI mode creates a TextMesh attached to Unity's main camera and estimates
FPS from the change in Unity's frame count over elapsed time. It does not use
the OpenXR hooks or the native overlay library. It may not work if the game
doesn't use IL2CPP, has stripped needed Unity APIs, has no main camera or uses
an incompatible rendering setup. The Unity UI mode has not been tested on a
headset and currently shows only FPS.

The OpenXR overlay is intended to show a head-locked FPS counter and an optional
status panel with frame time, estimated 1% low, graphics API, and error status.
Numbers are colored relative to the reported headset refresh rate; 90 Hz is
used if it cannot be obtained. The estimate uses up to 300 recent frames.

Hold **left grip + left trigger** to toggle the status panel; the small counter
is intended to remain visible. This depends on the game exposing and polling
the corresponding OpenXR actions.

In an OpenGL ES session, `renderer=auto` tries the Android surface renderer
first and falls back to the experimental GLES renderer if setup fails. Vulkan
sessions use the surface renderer, not a dedicated Vulkan renderer. Neither
path has been verified with this launcher on a headset.

The launcher lets you choose automatic, Android surface, or GLES rendering
before launching. It writes that selection to the game's configuration file
and uses it for the launch; GLES requires an OpenGL ES game. These are experimental
OpenXR paths and may not work with every game.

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

If discovery fails, use **Manual ports**: the pairing port is shown in the
pairing dialog, while the separate connection port is on the main Wireless
debugging screen. Ports can change after restarting wireless debugging; enter
the current connection port and tap **Connect** if automatic reconnect fails.
If authorization was revoked, pair again. The launcher connects
only to the headset's loopback address, stores its ADB identity in private app
storage and does not save the pairing code. Turn off wireless debugging when
not in use. The ADB library's authors note it has not received a security audit.

The launcher's status distinguishes a reported library load from a confirmed
working overlay. Native modes continually poll the game's status file and show
a live log and progress checklist, with copy and clear buttons. A timeout is
shown after 90 seconds, but polling continues. Submission does not confirm
that the headset displays the overlay. Unity mode collects recent log messages
once and does not populate the native checklist.
Use **Check root access** to check the ADB shell. An app's
SukiSU grant does not guarantee that the ADB shell has root, and a successful
connection alone does not grant root. The launcher checks its effective UID
and invokes `su` only if necessary; it does not bypass root permissions.
The overlay is packaged as an installed native library instead of loading it
from `/data/local/tmp`; whether another game's process can load that path
remains unverified. If the injector
fails, its error appears in launcher status; a
bundled binary does not guarantee that the operating system permits it to
execute. If the game crashes, stop using the overlay for that game; the
existing crash is not yet diagnosed.
The loader observer locates `xrGetInstanceProcAddr` through Frida even when
Android linker namespaces hide it from the overlay library. Games using direct
OpenXR exports may still be incompatible if those exports cannot be hooked.

When available, the overlay writes timestamped `universal-lib-status.txt` in the
same game files directory as the configuration and logs under the `UniversalLIB`
tag. Before a native launch, the launcher archives the previous status file as
`universal-lib-status.txt.history.*`; Clear log truncates the current file
without deleting these archives. The live view displays the last 12,000 bytes.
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

For the launcher, also install Java 17, Gradle 8.9, Node.js, npm, Android SDK
platform 35 and build-tools 35.0.0, curl, xz and sha256sum. Build the Unity
script, fetch the pinned injector and
licence texts and copy the native output into the generated asset directory:

```sh
mkdir -p launcher/app/build/generated/jniLibs/arm64-v8a
cp build/libuniversal_lib.so launcher/app/build/generated/jniLibs/arm64-v8a/
bash launcher/prepare-frida.sh
npm ci --prefix launcher/unity-overlay --ignore-scripts
npm run build --prefix launcher/unity-overlay
cp launcher/unity-overlay/node_modules/frida-il2cpp-bridge/LICENSE launcher/app/build/generated/overlay/IL2CPP-BRIDGE-LICENSE.txt
gradle -p launcher --no-daemon assembleDebug
```

The APK is `launcher/app/build/outputs/apk/debug/app-debug.apk`. The separate
native workflow and legacy Scotland2 entry points remain available for users
who already use the mod loader; they are not required by the launcher.

The injector is distributed by [Frida](https://frida.re/) under the
[wxWindows Library Licence](https://github.com/frida/frida-core/blob/17.32.1/COPYING).
The APK includes that notice and the LGPL 2.0 text; its corresponding Frida
source is available at [frida-core 17.32.1](https://github.com/frida/frida-core/tree/17.32.1).
The Unity script uses [frida-il2cpp-bridge 0.14.0](https://github.com/vfsfitvnm/frida-il2cpp-bridge/tree/v0.14.0)
under the MIT license; its license is included in the APK.

Wireless ADB uses vendored [LibADB Android 3.1.1](https://github.com/MuntashirAkon/libadb-android/tree/3.1.1)
and [spake2-java 3.0.0](https://github.com/MuntashirAkon/spake2-java/tree/3.0.0).
Their source and license notices are under `launcher/vendor`; notices are also
included in the APK. Local LibADB changes fix connection reuse and stream
handling; see `launcher/vendor/README.md`. Conscrypt and Bouncy Castle are
obtained from Maven Central.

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

Wireless pairing and reconnection, ADB shell root, installation, bundled injector execution and game startup,
tool detection, overlay loading, GLES/Vulkan display, controller toggle,
sleep/resume, and performance all require testing on an actual headset.
