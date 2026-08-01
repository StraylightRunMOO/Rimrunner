# suspenders.h v1.1.0 MinGW fix (heap corruption 0xc0000374).
#
# suspenders_init() allocates s_workers with _aligned_malloc on every Windows
# compiler (gated on SUSPENDERS_PLATFORM_WINDOWS == _WIN32), but the three
# matching free sites are gated on _MSC_VER only — so MinGW builds call plain
# free() on _aligned_malloc memory and corrupt the CRT heap in
# suspenders_shutdown(). Flip the free-site gates to _WIN32 to match.
#
# Runs as a FetchContent PATCH_COMMAND with CWD = the suspenders source dir.
# Drop this file (and the PATCH_COMMAND) once fixed upstream.

file(READ include/suspenders.h _content)

string(REGEX REPLACE
    "#if defined\\(_MSC_VER\\)([ \t\r\n]+)_aligned_free"
    "#if defined(_WIN32)\\1_aligned_free"
    _content "${_content}")

file(WRITE include/suspenders.h "${_content}")
message(STATUS "patched suspenders.h: _aligned_free sites now gated on _WIN32")
