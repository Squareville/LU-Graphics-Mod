add_library(LUGraphics SHARED probe.cpp "${LU_SDK}/Core/lucurate/lib/Game/LWOInterfaceManager.cpp")
set_target_properties(LUGraphics PROPERTIES OUTPUT_NAME lugraphics)
target_compile_options(LUGraphics PRIVATE /W3 /permissive)
set_property(TARGET LUGraphics PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
target_include_directories(LUGraphics PRIVATE "${LU_SDK}/Core/lucurate/include" "${LU_SDK}/Core/lucurate/include/Game")
target_compile_definitions(LUGraphics PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX PRIVATE_MEMBERS_PUBLIC_FOR_TESTING=private PROTECTED_MEMBERS_PUBLIC_FOR_TESTING=protected)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib"
    COMMAND "${CMAKE_AR}" /nologo /machine:x86 /def:${CMAKE_CURRENT_SOURCE_DIR}/lucurate.def /out:lucurate.lib
    DEPENDS lucurate.def VERBATIM)
add_custom_target(lucurate_imports DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib")
add_dependencies(LUGraphics lucurate_imports)
target_link_libraries(LUGraphics PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib")

install(TARGETS LUGraphics RUNTIME DESTINATION mods/lugraphics)
install(FILES "${LU_SDK}/LICENSE" DESTINATION mods/lugraphics/third_party/lucurate-sdk)
