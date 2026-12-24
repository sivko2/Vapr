# Helper that renders resources/icons/vapr.svg into resources/icons/vapr.ico
# and the installer wizard bitmaps. Build and run it manually when the logo changes:
#   cmake -S tools/icongen -B build/icongen && cmake --build build/icongen
#   build/icongen/icongen resources/icons/vapr.svg resources/icons/vapr.ico installer
cmake_minimum_required(VERSION 3.21)
project(icongen LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 REQUIRED COMPONENTS Gui Svg)
qt_standard_project_setup()
qt_add_executable(icongen main.cpp)
set_target_properties(icongen PROPERTIES WIN32_EXECUTABLE FALSE)
target_link_libraries(icongen PRIVATE Qt6::Gui Qt6::Svg)
