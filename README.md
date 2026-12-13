# GameBOX official Ubisoft plugin

Ubisoft Connect for Windows x64, using [GameBOX Plugin API 1](https://github.com/orhangazi/gamebox-plugin-sdk). Requires the GameBOX Qt runtime. Ubisoft Connect PC handles installations and launches. This package contains no third-party downloader.

## Build and check

Use Visual Studio 2022, CMake and Qt 6.8.3 MSVC x64 (Core and Network). Set CMAKE_PREFIX_PATH to the Qt installation and add its bin directory to PATH.

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
python test_package.py build/Release/ubisoft/plugin.exe
cpack --config build/CPackConfig.cmake -C Release -B build
~~~

The smoke test checks the protocol and URI handling offline. GameBOX integration tests build a separate target with GAMEBOX_UBISOFT_FIXTURE for synthetic responses. Do not define this flag for distribution.

## Host integration

Each process accepts one JSON-RPC request on stdin. The host maintains a fresh 65536-byte QSharedMemory segment for each login attempt, keyed by gamebox-ubi- followed by 32 random hexadecimal digits. The session parameter identifies this segment for authenticate and getLibrary. Retain it across a two-factor challenge and later synchronizations. Remembered sessions reuse GameBOX's Windows Credential Manager entry. Never log request payloads or session contents.

The host opens the returned uplay URI after confirmation. Installations.h lets it check the registry and unfinished download marker during polling. getInstalledGames supports local imports. getLibrary resolves owned PC titles in batches, excluding DLC and console-only titles. The host keeps its database intact on incomplete responses.
