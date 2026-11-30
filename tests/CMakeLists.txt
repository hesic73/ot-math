add_executable(mathset-unit-tests
  unit/main.cpp
  unit/test_tokenizer.cpp
  unit/test_expander.cpp
  unit/test_parser.cpp
  unit/test_layout.cpp
)
target_link_libraries(mathset-unit-tests PRIVATE mathset PkgConfig::HARFBUZZ)
target_include_directories(mathset-unit-tests PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/unit)
target_compile_definitions(mathset-unit-tests PRIVATE MATHSET_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME unit COMMAND mathset-unit-tests)
set_tests_properties(unit PROPERTIES ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")
target_compile_options(mathset-unit-tests PRIVATE -Wno-trigraphs)

if(TARGET mathset_qt)
  find_package(Qt6 COMPONENTS Svg QUIET)
  if(Qt6Svg_FOUND)
    add_executable(mathset-qt-tests qt/test_qt.cpp)
    target_link_libraries(mathset-qt-tests PRIVATE mathset_qt Qt6::Svg)
    target_compile_definitions(mathset-qt-tests PRIVATE MATHSET_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME qt COMMAND mathset-qt-tests)
    set_tests_properties(qt PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()
