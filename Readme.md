# Sharp PC-1500 Emulator

## Build on macOS

Requires macOS 14 or later, Xcode 15 or later, and CMake 3.25 or later.

```sh
./build.sh
```

The app bundle is `build/unsigned/Release/PC1500Emulator.app`.

## Build the headless tools on Linux

Requires a C++17 compiler and CMake 3.25 or later.

```sh
cmake --preset linux
cmake --build --preset linux --parallel
```

The executables are in `build/unsigned/Release/`.
