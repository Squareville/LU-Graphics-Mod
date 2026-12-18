# Fixtures enable only the passes they exercise. The shipped fixture below
# reads the real graphics.ini and starts without a developer file.
function(fixture_proxy dir)
    add_custom_command(TARGET d3d9 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${dir}"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:d3d9>" "${dir}/d3d9.dll" VERBATIM)
endfunction()

function(fixture_settings dir settings views)
    fixture_proxy("${dir}")
    foreach(effect IN ITEMS Bloom Bokeh Vignette GTAO AmbientSpecular SSR Shadows Lights)
        string(FIND "${settings}" "[${effect}]" pos)
        if(pos EQUAL -1)
            string(APPEND settings "[${effect}]\nEnabled=0\n")
        endif()
    endforeach()
    file(GENERATE OUTPUT "${dir}/mods/lugraphics/graphics.ini" CONTENT "${settings}")
    file(GENERATE OUTPUT "${dir}/mods/lugraphics/debug.ini" CONTENT "[Debug]\n${views}")
endfunction()

if(TARGET LUGraphics)
    add_executable(test_zipgun_emitter tests/zipgun_emitter.cpp)
    add_test(NAME zipgun-emitter COMMAND test_zipgun_emitter)
    add_executable(test_knight_emitter tests/knight_emitter.cpp)
    add_test(NAME knight-emitter COMMAND test_knight_emitter)
endif()

add_executable(mrt_probe EXCLUDE_FROM_ALL tests/mrt_probe.cpp)
target_link_libraries(mrt_probe PRIVATE d3dcompiler)
add_executable(test_hotkeys tests/hotkeys.cpp src/hotkeys.cpp src/light_catalog.cpp)
target_include_directories(test_hotkeys PRIVATE src)
add_test(NAME hotkeys COMMAND test_hotkeys)
add_executable(test_lights tests/lights.cpp src/light_catalog.cpp)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/light-config")
add_test(NAME points-attachments COMMAND test_lights "${CMAKE_CURRENT_SOURCE_DIR}/graphics.ini")
set_tests_properties(points-attachments PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/light-config")
add_executable(fixture
    tests/fixture.cpp tests/bokeh.cpp tests/camera.cpp tests/msaa.cpp tests/reflections.cpp tests/trace.cpp
    tests/materials.cpp tests/shadows.cpp src/light_catalog.cpp src/ownership.cpp src/passes.cpp)
target_include_directories(fixture PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
add_library(toggle_test SHARED tests/keyboard.cpp src/d3d9.def)
set_target_properties(toggle_test PROPERTIES OUTPUT_NAME d3d9
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/toggle"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/toggle")
target_link_libraries(toggle_test PRIVATE graphics)
add_dependencies(fixture d3d9 toggle_test)
file(GENERATE OUTPUT "mesh-test.ini" CONTENT
"[MiscMesh]\n6743/S01__VendorRack=1\n6678/S30__TreePlatform=1\n6743/S01__Dock=0\n6678x/invalid=1\n")
add_test(NAME ssr-reconstruct COMMAND fixture "$<TARGET_FILE:d3d9>" reconstruct)
add_test(NAME ssr-spatial COMMAND fixture "$<TARGET_FILE:d3d9>" spatial)
add_test(NAME trace-vertices COMMAND fixture "$<TARGET_FILE:d3d9>" trace)

set_tests_properties(hotkeys PROPERTIES LABELS hotkeys)
set_tests_properties(points-attachments PROPERTIES LABELS lights)
set_tests_properties(ssr-reconstruct ssr-spatial PROPERTIES LABELS ssr)
set_tests_properties(trace-vertices PROPERTIES LABELS trace)

set(sample_counts 0 2 4)
foreach(samples IN LISTS sample_counts)
    set(camera_dir "${CMAKE_CURRENT_BINARY_DIR}/test-camera-${samples}/$<CONFIG>")
    fixture_settings("${camera_dir}" "[MSAA]\nSamples=${samples}\n[Vignette]\nEnabled=1\n" "")
    add_test(NAME camera-${samples} COMMAND fixture "${camera_dir}/d3d9.dll" camera)
endforeach()
include("${CMAKE_CURRENT_LIST_DIR}/Shaders.cmake")
if(TARGET frontend_mock)
    include("${CMAKE_CURRENT_LIST_DIR}/Lights.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/Shadows.cmake")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/Materials.cmake")
