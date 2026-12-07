cmake_minimum_required(VERSION 3.16)
project(FencesX VERSION 1.1.1 LANGUAGES CXX RC)  # bump here for a new release
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(FencesX WIN32 src/main.cpp src/app.rc)
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/version.h)
target_include_directories(FencesX PRIVATE ${CMAKE_BINARY_DIR})
target_compile_definitions(FencesX PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(FencesX PRIVATE shell32 shlwapi comctl32 ole32 advapi32 winhttp d2d1 dwrite windowscodecs dwmapi uuid user32 gdi32)
if(MSVC)
  target_compile_options(FencesX PRIVATE /O1 /W3 /utf-8)
  set_property(TARGET FencesX PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")  # no VC++ redist needed
  target_link_options(FencesX PRIVATE /MANIFEST:NO)  # manifest is embedded via app.rc
else()
  target_compile_options(FencesX PRIVATE -Os -municode)
  target_link_options(FencesX PRIVATE -municode -static -s)
endif()

enable_testing()
add_executable(core_test tests/core_test.cpp)
add_test(NAME core_test COMMAND core_test)
