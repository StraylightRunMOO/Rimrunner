# All third-party code arrives via FetchContent, pinned to exact releases.
#
#   memento     v2.2.1  - allocator (single header)
#   suspenders  v1.1.1  - coroutines/channels (single header, needs memento)
#   lagrange    v1.5.0  - physics (header-only + libspatial submodule -> git fetch)
#   sokol       pinned  - app/gfx/glue/log/time + util/sokol_imgui.h
#   cimgui      1.92.9  - C bindings for Dear ImGui (imgui submodule -> git fetch)
#   greatest    v1.5.0  - test framework (single header)
#
# The header-only libraries are consumed include-dir-only: SOURCE_SUBDIR points
# at a directory without a CMakeLists.txt so FetchContent_MakeAvailable never
# add_subdirectory()s their build trees, and we define our own thin INTERFACE
# targets. That keeps their test/bench trees, options, and their own nested
# FetchContent of each other out of our build.

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Some MinGW CMake distributions (e.g. WinLibs) ship a curl with no CA trust
# anchors, which breaks every https download. If no CA bundle is configured,
# borrow the one Git for Windows installs.
if(WIN32 AND NOT DEFINED CMAKE_TLS_CAINFO AND "$ENV{CURL_CA_BUNDLE}" STREQUAL "")
    set(_rr_git_ca "C:/Program Files/Git/mingw64/etc/ssl/certs/ca-bundle.crt")
    if(EXISTS "${_rr_git_ca}")
        set(CMAKE_TLS_CAINFO "${_rr_git_ca}")
    endif()
endif()

FetchContent_Declare(memento
    URL https://github.com/StraylightRunMOO/memento/archive/refs/tags/v2.2.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR include)

FetchContent_Declare(suspenders
    URL https://github.com/StraylightRunMOO/suspenders.h/archive/refs/tags/v1.1.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR include)

# lagrange needs its libspatial submodule (spatial_index.h includes it), and
# GitHub tag archives don't contain submodules -> fetch over git.
FetchContent_Declare(lagrange
    GIT_REPOSITORY https://github.com/kevinfling/lagrange.git
    GIT_TAG        v1.5.0
    SOURCE_SUBDIR  include)

FetchContent_Declare(sokol
    URL https://github.com/floooh/sokol/archive/b76835eb549fce19f44210d4f3231e0c9b25fc30.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# cimgui carries Dear ImGui as a submodule pinned to the matching version.
FetchContent_Declare(cimgui
    GIT_REPOSITORY https://github.com/cimgui/cimgui.git
    GIT_TAG        1.92.9
    SOURCE_SUBDIR  imgui)   # imgui has no CMakeLists.txt -> nothing gets added

FetchContent_Declare(greatest
    URL https://github.com/silentbicycle/greatest/archive/refs/tags/v1.5.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(memento suspenders lagrange sokol cimgui greatest)

# --- deps::memento ------------------------------------------------------------
add_library(dep_memento INTERFACE)
add_library(deps::memento ALIAS dep_memento)
target_include_directories(dep_memento SYSTEM INTERFACE ${memento_SOURCE_DIR}/include)

# --- deps::suspenders ---------------------------------------------------------
add_library(dep_suspenders INTERFACE)
add_library(deps::suspenders ALIAS dep_suspenders)
target_include_directories(dep_suspenders SYSTEM INTERFACE ${suspenders_SOURCE_DIR}/include)
target_link_libraries(dep_suspenders INTERFACE deps::memento)
if(WIN32)
    target_link_libraries(dep_suspenders INTERFACE ws2_32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(dep_suspenders INTERFACE Threads::Threads)
    # Implementation TU needs liburing on Linux when the kernel gate allows
    # io_uring; link it when present, else force the portable poll backend.
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(LIBURING QUIET liburing>=2.0)
    endif()
    if(LIBURING_FOUND)
        target_include_directories(dep_suspenders SYSTEM INTERFACE ${LIBURING_INCLUDE_DIRS})
        target_link_libraries(dep_suspenders INTERFACE ${LIBURING_LIBRARIES})
    else()
        target_compile_definitions(dep_suspenders INTERFACE SUSPENDERS_FORCE_POLL=1)
    endif()
endif()

# --- deps::lagrange -----------------------------------------------------------
add_library(dep_lagrange INTERFACE)
add_library(deps::lagrange ALIAS dep_lagrange)
target_include_directories(dep_lagrange SYSTEM INTERFACE
    ${lagrange_SOURCE_DIR}/include
    ${lagrange_SOURCE_DIR}/libspatial/include)
if(NOT WIN32)
    target_link_libraries(dep_lagrange INTERFACE m)
endif()

# --- deps::sokol --------------------------------------------------------------
add_library(dep_sokol INTERFACE)
add_library(deps::sokol ALIAS dep_sokol)
target_include_directories(dep_sokol SYSTEM INTERFACE
    ${sokol_SOURCE_DIR}
    ${sokol_SOURCE_DIR}/util)

# --- cimgui + Dear ImGui as one static lib ------------------------------------
add_library(cimgui STATIC
    ${cimgui_SOURCE_DIR}/cimgui.cpp
    ${cimgui_SOURCE_DIR}/imgui/imgui.cpp
    ${cimgui_SOURCE_DIR}/imgui/imgui_demo.cpp
    ${cimgui_SOURCE_DIR}/imgui/imgui_draw.cpp
    ${cimgui_SOURCE_DIR}/imgui/imgui_tables.cpp
    ${cimgui_SOURCE_DIR}/imgui/imgui_widgets.cpp)
target_include_directories(cimgui SYSTEM PUBLIC
    ${cimgui_SOURCE_DIR}
    ${cimgui_SOURCE_DIR}/imgui)
target_compile_definitions(cimgui PUBLIC
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS=1
    $<$<COMPILE_LANGUAGE:CXX>:IMGUI_IMPL_API=extern\ \"C\">)
set_target_properties(cimgui PROPERTIES POSITION_INDEPENDENT_CODE ON)

# --- deps::greatest -----------------------------------------------------------
add_library(dep_greatest INTERFACE)
add_library(deps::greatest ALIAS dep_greatest)
target_include_directories(dep_greatest SYSTEM INTERFACE ${greatest_SOURCE_DIR})
