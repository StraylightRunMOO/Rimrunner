# Project-wide compile flags, applied via the rr::flags interface target.
# Third-party code (FetchContent'd headers, cimgui) is deliberately excluded
# from -Werror; their include dirs are attached as SYSTEM includes.

include(CheckCCompilerFlag)
include(CheckIPOSupported)

add_library(rr_flags INTERFACE)
add_library(rr::flags ALIAS rr_flags)

# --- warnings -----------------------------------------------------------------
if(MSVC)
    target_compile_options(rr_flags INTERFACE /W4 $<$<BOOL:${RR_WERROR}>:/WX>)
else()
    target_compile_options(rr_flags INTERFACE
        -Wall -Wextra
        $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes -Wvla -Wshadow>
        $<$<BOOL:${RR_WERROR}>:-Werror>)
endif()

# --- platform defines ---------------------------------------------------------
target_compile_definitions(rr_flags INTERFACE
    $<$<PLATFORM_ID:Linux>:_GNU_SOURCE>       # suspenders.h requires it on Linux
    $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN NOMINMAX>)

# --- optimization -------------------------------------------------------------
if(NOT MSVC)
    target_compile_options(rr_flags INTERFACE
        $<$<CONFIG:Release>:-O3>
        $<$<AND:$<CONFIG:Release>,$<BOOL:${RR_NATIVE}>>:-march=native>
        $<$<CONFIG:Debug>:-Og -g>)
endif()

if(RR_LTO)
    check_ipo_supported(RESULT _rr_ipo_ok OUTPUT _rr_ipo_msg)
    if(_rr_ipo_ok)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    else()
        message(WARNING "RR_LTO requested but IPO unsupported: ${_rr_ipo_msg}")
    endif()
endif()

# --- sanitizers ---------------------------------------------------------------
# RR_SANITIZE="address,undefined" etc. Each requested sanitizer is probed and
# silently usable ones are applied to compile AND link of project targets.
# (MinGW-w64 GCC has no ASan; use the linux-clang preset for sanitizer runs.)
if(RR_SANITIZE)
    string(REPLACE "," ";" _rr_san_list "${RR_SANITIZE}")
    set(_rr_san_flags "")
    foreach(_san IN LISTS _rr_san_list)
        string(STRIP "${_san}" _san)
        set(_flag "-fsanitize=${_san}")
        string(MAKE_C_IDENTIFIER "RR_HAS_SAN_${_san}" _var)
        set(CMAKE_REQUIRED_LINK_OPTIONS "${_flag}")
        check_c_compiler_flag("${_flag}" ${_var})
        unset(CMAKE_REQUIRED_LINK_OPTIONS)
        if(${_var})
            list(APPEND _rr_san_flags "${_flag}")
        else()
            message(WARNING "Sanitizer '${_san}' not supported by this toolchain; skipping")
        endif()
    endforeach()
    if(_rr_san_flags)
        target_compile_options(rr_flags INTERFACE ${_rr_san_flags} -fno-omit-frame-pointer)
        target_link_options(rr_flags INTERFACE ${_rr_san_flags})
    endif()
endif()
