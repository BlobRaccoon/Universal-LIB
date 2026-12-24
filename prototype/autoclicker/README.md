# Experimental OpenXR auto-clicker layer

This is a proof of concept, not a finished Quest app or an installer. It does
not use the old launcher or modify a headset. It builds a native OpenXR API
layer and an implicit-layer manifest; neither has been tested on a Quest.
The existing pairing app is unchanged and **cannot install or control this
prototype**.

In a compatible, focused session, the layer observes an existing game action
bound **only** to the right controller's A click. Once the game has queried
that boolean action, the next A press toggles automatic right trigger pulses:
100 ms pressed, 100 ms released. The left trigger is not modified. It
changes boolean or float actions bound exclusively to the right trigger,
and passes unrelated or ambiguous bindings through. The game still receives
the A button normally. It turns off when the layer observes loss of focus;
it starts off in every new session.

The layer does not create its own A action. If the game never binds and
queries A, doesn't use a recognized trigger path, has shared bindings, or
doesn't use OpenXR action input, it will not work. The state transition time
is approximated from `xrWaitFrame`'s predicted display time and period, not
an exact input timestamp. Timing and action-state behavior require further
work before production use. The fixed pulse rate and right-hand selection
are prototype constants, not yet user-configurable. Repeated inputs may
conflict with a game's rules; use only where permitted.

## Building

With CMake, Ninja, Git, and an Android NDK installed:

```sh
cmake -S prototype/autoclicker -B build/autoclicker-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=26 -DCMAKE_BUILD_TYPE=Release
cmake --build build/autoclicker-android
```

The result is `build/autoclicker-android/libuniversal_autoclicker.so`.
The separate GitHub Actions workflow builds the library and uploads it
alongside the manifest. No APK is produced.

For host-side mock-runtime tests:

```sh
cmake -S prototype/autoclicker -B build/autoclicker-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build/autoclicker-host
ctest --test-dir build/autoclicker-host --output-on-failure
```

Both builds fetch the pinned Khronos OpenXR SDK headers.

## Headset feasibility still to establish

The Khronos loader documents [Android API-layer discovery](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/main/specification/loader/api_layer.adoc#android-api-layer-discovery).
A controlled OpenXR test APK that includes the manifest in its
`assets/openxr/1/api_layers/implicit.d/` and the library in its native library
directory is the safest first experiment. Whether that APK's loader discovers
and loads this manifest, its layer and this particular library path must be
tested; placing the files in an unrelated APK does not make them available
to other games.

Loading into unmodified games is a separate, unproven problem. Loader versions,
system partition write protection, library namespaces, permissions and
device policy may prevent system-wide deployment even on a rooted headset.
No system partition or security-policy changes are provided or recommended.
Tests still needed include actual layer discovery, controller profiles and
bindings, focus transitions, long sessions, frame timing, and real games.
