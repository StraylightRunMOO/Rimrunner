# greatest.h suites — one executable per suite, registered with CTest.
# Sim/test code never touches sokol, so suites run headless (CI-friendly).

function(rr_add_test name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(${name} PRIVATE
        rr::flags rr_sim deps::greatest deps::lagrange)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()

rr_add_test(test_deps test_deps.c)
rr_add_test(test_canyon test_canyon.c)
rr_add_test(test_flight test_flight.c)
rr_add_test(test_sam test_sam.c)
rr_add_test(test_chase test_chase.c)
rr_add_test(test_waves test_waves.c)
rr_add_test(test_bots test_bots.c)
rr_add_test(test_jobs test_jobs.c)
