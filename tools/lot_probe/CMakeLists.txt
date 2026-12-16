cmake_minimum_required(VERSION 3.20)
project(LUGraphics LANGUAGES CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Build for MSVC Win32")
endif()
set(SDK "" CACHE PATH "Squareville/lucurate-sdk checkout")
add_library(LUGraphics SHARED probe.cpp "${SDK}/Core/lucurate/lib/Game/LWOInterfaceManager.cpp")
target_compile_features(LUGraphics PRIVATE cxx_std_20)
target_include_directories(LUGraphics PRIVATE "${SDK}/Core/lucurate/include" "${SDK}/Core/lucurate/include/Game")
target_compile_definitions(LUGraphics PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX PRIVATE_MEMBERS_PUBLIC_FOR_TESTING=private PROTECTED_MEMBERS_PUBLIC_FOR_TESTING=protected)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib"
    COMMAND "${CMAKE_AR}" /nologo /machine:x86 /def:${CMAKE_CURRENT_SOURCE_DIR}/lucurate.def /out:lucurate.lib
    DEPENDS lucurate.def VERBATIM)
add_custom_target(imports DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib")
add_dependencies(LUGraphics imports)
target_link_libraries(LUGraphics PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/lucurate.lib")

install(TARGETS LUGraphics RUNTIME DESTINATION mods/LUGraphics)
install(FILES "${SDK}/LICENSE" DESTINATION mods/LUGraphics/third_party/lucurate-sdk)
