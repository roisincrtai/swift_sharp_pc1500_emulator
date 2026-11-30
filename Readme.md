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

## Screenshots

![Cold boot showing the NEW0 prompt and keyboard](screenshots/01.png)

![BASIC treasure-map listing alongside the CE-150 plotter](screenshots/02.png)

![Close-up of the four-colour plotted treasure map](screenshots/03.png)

![Entering CLOAD on the calculator keyboard](screenshots/04.png)

![Cassette waveform, read position, and incoming BASIC line](screenshots/05.png)

![BASIC listing after the cassette load completes](screenshots/06.png)
