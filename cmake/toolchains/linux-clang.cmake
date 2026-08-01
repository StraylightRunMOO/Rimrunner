# Native Linux build with Clang — the preferred toolchain for sanitizer runs
# (ASan/UBSan/TSan all first-class; MinGW GCC supports none of them).
set(CMAKE_C_COMPILER   clang)
set(CMAKE_CXX_COMPILER clang++)
