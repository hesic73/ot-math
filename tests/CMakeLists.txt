add_executable(otmath-unit-tests
  unit/main.cpp
  unit/test_tokenizer.cpp
  unit/test_expander.cpp
  unit/test_parser.cpp
  unit/test_layout.cpp
)
target_link_libraries(otmath-unit-tests PRIVATE otmath)
target_include_directories(otmath-unit-tests PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/unit)
target_compile_definitions(otmath-unit-tests PRIVATE OTMATH_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME unit COMMAND otmath-unit-tests)
set_tests_properties(unit PROPERTIES ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")
target_compile_options(otmath-unit-tests PRIVATE -Wno-trigraphs)

if(TARGET otmath_qt)
  find_package(Qt6 COMPONENTS Svg QUIET)
  if(Qt6Svg_FOUND)
    add_executable(otmath-qt-tests qt/test_qt.cpp)
    target_link_libraries(otmath-qt-tests PRIVATE otmath_qt Qt6::Svg)
    target_compile_definitions(otmath-qt-tests PRIVATE OTMATH_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME qt COMMAND otmath-qt-tests)
    set_tests_properties(qt PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()
