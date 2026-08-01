# Native Windows build with MinGW-w64 (e.g. WinLibs UCRT).
# Usage: cmake --preset win-mingw-release   (presets reference this file)
set(CMAKE_C_COMPILER   gcc)
set(CMAKE_CXX_COMPILER g++)
set(CMAKE_RC_COMPILER  windres)
