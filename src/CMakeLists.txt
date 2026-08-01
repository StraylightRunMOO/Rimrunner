# --- third-party implementation TUs (no -Werror; not our code) ---------------
add_library(rr_deps_unit STATIC platform/deps_unit.c)
target_link_libraries(rr_deps_unit PUBLIC deps::memento deps::suspenders)

add_library(rr_sokol_unit STATIC platform/sokol_unit.c)
target_link_libraries(rr_sokol_unit PUBLIC deps::sokol cimgui)
if(WIN32)
    target_link_libraries(rr_sokol_unit PUBLIC
        kernel32 user32 shell32 gdi32 ole32 opengl32)
elseif(APPLE)
    message(FATAL_ERROR "macOS needs the Metal backend; not wired up yet")
else()
    find_package(X11 REQUIRED)
    find_package(OpenGL REQUIRED)
    target_link_libraries(rr_sokol_unit PUBLIC
        X11::X11 X11::Xi X11::Xcursor OpenGL::GL ${CMAKE_DL_LIBS})
endif()

# --- simulation library (headless: no sokol/imgui anywhere) -------------------
add_library(rr_sim STATIC
    rr_tune.c
    rr_canyon.c
    rr_ship.c
    rr_combat.c
    rr_bots.c
    rr_game.c
    rr_jobs.c)
target_include_directories(rr_sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rr_sim
    PUBLIC deps::lagrange deps::memento deps::suspenders
    PRIVATE rr::flags)
target_link_libraries(rr_sim PUBLIC rr_deps_unit)

# --- game ---------------------------------------------------------------------
add_executable(rimrunner
    main.c
    rr_render.c
    rr_hud.c)
target_include_directories(rimrunner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rimrunner PRIVATE
    rr::flags
    rr_sim
    rr_sokol_unit
    cimgui
    deps::lagrange)
if(WIN32)
    # Console subsystem kept on purpose: logs are visible when run from a shell.
    set_target_properties(rimrunner PROPERTIES OUTPUT_NAME "rimrunner")
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # Standalone exe: no libgcc/libstdc++/winpthread DLLs to ship.
        target_link_options(rimrunner PRIVATE -static)
    endif()
endif()
