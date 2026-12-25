# VICE Booster

**Windows Game Performance Monitor & Process Priority Utility**

VICE Booster is a lightweight Windows application designed to monitor system resources and manage game process priority through a simple, modern interface.

## Features

- System CPU usage monitoring
- RAM usage monitoring
- Dedicated GPU VRAM monitoring
- Battery and AC power status
- Game process detection and selection
- Manual process ID (PID) entry
- Safe process priority optimization
- Restore original process priority
- Performance, Balanced, and Quality profiles
- Settings file selection and validation
- Resizable interface with scrolling
- Dark neon purple and pink UI

## Requirements

- Windows 10 or Windows 11
- Visual Studio 2022
- CMake 3.20 or newer
- C++17 compatible compiler
- DirectX Graphics Infrastructure (DXGI)

## Build Instructions

1. Open the project in Visual Studio 2022.
2. Configure the project using CMake.
3. Select an x64 build configuration.
4. Build the `VICEBooster` target.
5. Run the generated application.

## Safety

VICE Booster uses Windows process priority management to request a higher scheduling priority for the selected game.

It does not guarantee increased FPS or change in-game graphics settings.

The application does not intentionally use process injection, overclocking, registry modifications, or security-disabling features.

## Project Structure

```text
VICE-Booster/
├── main.cpp
├── CMakeLists.txt
├── README.md
└── .gitignore
```

## Developer

**GitHub:** [@adeli4netrblx-sketch](https://github.com/adeli4netrblx-sketch)

## License

No license has been specified yet. All rights reserved unless a license is added to this repository.
