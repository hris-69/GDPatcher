# GDPatcher
Removes the text relocations from `libgame.so` of Geometry Dash, so the library can load on newer Android targets.

## Why
Android 6.0 (API 23) and newer refuse to load native libraries that contain text relocations when the app targets API 23 or higher. The affected versions have exactly one, in the entry-point, so raising the target SDK makes the library fail to load (`UnsatisfiedLinkError`, "has text relocations"). GDPatcher rewrites that to compute its address PC-relative and neutralizes the relocation. Nothing else in the library changes.

## Usage
```
GDPatcher.exe [input] [output]
```

- `input`: the library to patch. Defaults to `libgame.so` in the current directory.
- `output`: where to write the result. Defaults to `<input>.patched`, for example `libgame.so.patched`.
After patching, rename the result back to `libgame.so`, put it in the APK, and re-sign the APK.

|Supported versions|
|------------------|
|1.0               |
|1.01              |
|1.02              |
|1.1               |
|1.11              |
|1.2               |
|1.21              |
|1.22              |
|1.3               |
|1.4               |
|1.41              |

## Building
Requirements:
- CMake 3.25 or newer
- Ninja
- Clang with C++17 support

```
cmake --preset release
cmake --build --preset release
```

The executable is written to `build/`. Use the `debug` preset for a build with debug info. The Windows build is statically linked, so users don't need the Visual C++ runtime. Compiling on MacOS and Linux might need additional setup.

## Releases
Prebuilt Windows executables are on the [Releases](../../releases) page

## Bug reports
Please open an issue with:

- the Geometry Dash version and the exact library you patched
- the error message from GDPatcher, if there is one
- the `minSdkVersion` / `targetSdkVersion` you used
- a crash log (`adb logcat`), if the game crashes