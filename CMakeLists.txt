cmake_minimum_required(VERSION 3.31)

project(
  libbgd
  DESCRIPTION "Bazaargah header-only fixed-point decimal library"
  VERSION 0.1.0
  SPDX_LICENSE MIT
  HOMEPAGE_URL "https://github.com/bazaargah/libbgd"
  LANGUAGES CXX
)

add_library(bgd INTERFACE)
add_library(bg::decimal ALIAS bgd)

target_compile_features(bgd INTERFACE cxx_std_23)
target_include_directories(
  bgd INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

option(LIBBGD_BUILD_TESTS "Build libbgd tests" OFF)
option(LIBBGD_BUILD_BENCHMARKS "Build libbgd benchmarks" OFF)

if(LIBBGD_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(LIBBGD_BUILD_BENCHMARKS)
  add_subdirectory(benchmarks)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(
  DIRECTORY include/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(
  TARGETS bgd
  EXPORT bgdTargets
)
install(
  EXPORT bgdTargets
  FILE bgdTargets.cmake
  NAMESPACE bg::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbgd
)
configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/libbgdConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/libbgdConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbgd
)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/libbgdConfig.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbgd
)
