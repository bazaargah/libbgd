set(
  TEST_SOURCES
  test_arithmetic.cxx
)

# helper to reduce boilerplate
function(add_bgd_test source)
  get_filename_component(name ${source} NAME_WE)
  add_executable(${name} ${source})
  target_link_libraries(
    ${name}
    PRIVATE bg::decimal
  )
  target_compile_options(
    ${name}
    PRIVATE -Wall -Wextra -Werror -Wpedantic
  )
  add_test(
    NAME ${name}
    COMMAND ${name}
  )
endfunction()

foreach(source ${TEST_SOURCES})
  add_bgd_test(${source})
endforeach()
