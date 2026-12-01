include(FetchContent)

FetchContent_Declare(
  doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG v2.5.3
  GIT_SHALLOW TRUE
)
# The test executable provides its own main and doctest is not installed.
set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF)
set(DOCTEST_NO_INSTALL ON)
FetchContent_MakeAvailable(doctest)

add_executable(
  test_decimal
  test_main.cxx
  test_conversion.cxx
  test_arithmetic.cxx
)
target_link_libraries(test_decimal PRIVATE bg::decimal doctest::doctest)
target_compile_options(test_decimal PRIVATE -Wall -Wextra -Werror -Wpedantic)

include(${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake)
doctest_discover_tests(test_decimal)
