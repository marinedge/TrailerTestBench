cmake_minimum_required(VERSION 3.16)
project(TrailerTestBench LANGUAGES CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED IMPORTED_TARGET gtkmm-3.0)

add_executable(TrailerTestBench main.cpp bench_window.cpp mcu_j1939.cpp imu_j1939.cpp)
target_compile_features(TrailerTestBench PRIVATE cxx_std_20)
set_target_properties(TrailerTestBench PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(TrailerTestBench PRIVATE PkgConfig::GTKMM)
