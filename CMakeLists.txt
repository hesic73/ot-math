cmake_minimum_required(VERSION 3.24)
project(mathset VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

option(MATHSET_BUILD_TESTS "Build unit tests" ON)
option(MATHSET_BUILD_TOOLS "Build command line tools" ON)
option(MATHSET_SANITIZE "Build with ASan/UBSan" OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

if(MATHSET_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# Default font: the bundled copy if present, else the TeX Live one.
set(MATHSET_DEFAULT_MATH_FONT "" CACHE FILEPATH "Default OpenType math font")
if(NOT MATHSET_DEFAULT_MATH_FONT)
  foreach(candidate
      "${CMAKE_CURRENT_SOURCE_DIR}/fonts/latinmodern-math.otf"
      "/usr/share/texmf/fonts/opentype/public/lm-math/latinmodern-math.otf"
      "/usr/share/texlive/texmf-dist/fonts/opentype/public/lm-math/latinmodern-math.otf")
    if(EXISTS "${candidate}")
      set(MATHSET_DEFAULT_MATH_FONT "${candidate}")
      break()
    endif()
  endforeach()
endif()
message(STATUS "mathset default math font: ${MATHSET_DEFAULT_MATH_FONT}")

add_library(mathset
  src/tex/tokenizer.cpp
  src/tex/expander.cpp
  src/tex/symbols.cpp
  src/tex/parser.cpp
  src/tex/functions.cpp
  src/tex/mhchem.cpp
  src/tex/environments.cpp
  src/tex/color.cpp
  src/tex/dump.cpp
  src/font/ot_font.cpp
  src/font/fontset.cpp
  src/font/unicode_math.cpp
  src/layout/box.cpp
  src/layout/layout.cpp
  src/layout/layout_parts.cpp
  src/layout/typeset.cpp
  src/layout/engine.cpp
  src/output/svg.cpp
  src/output/outline.cpp
)
target_include_directories(mathset
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(mathset PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-trigraphs)
target_link_libraries(mathset PRIVATE PkgConfig::HARFBUZZ PkgConfig::FREETYPE PkgConfig::FONTCONFIG)
target_compile_definitions(mathset PRIVATE MATHSET_DEFAULT_MATH_FONT="${MATHSET_DEFAULT_MATH_FONT}")

# Optional Qt adapter (QPainter drawing). Point CMAKE_PREFIX_PATH at a Qt 6
# installation, e.g. -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.0/gcc_64.
option(MATHSET_QT "Build the Qt adapter if Qt 6 is found" ON)
if(MATHSET_QT)
  find_package(Qt6 COMPONENTS Gui QUIET)
endif()
if(Qt6Gui_FOUND)
  message(STATUS "mathset: building mathset_qt (Qt ${Qt6Gui_VERSION})")
  add_library(mathset_qt src/qt/renderer.cpp)
  target_link_libraries(mathset_qt PUBLIC mathset Qt6::Gui)
  target_compile_options(mathset_qt PRIVATE -Wall -Wextra)
else()
  message(STATUS "mathset: Qt 6 not found, mathset_qt disabled")
endif()

if(MATHSET_BUILD_TOOLS)
  add_executable(mathset-render tools/render/main.cpp)
  target_link_libraries(mathset-render PRIVATE mathset)
endif()

install(TARGETS mathset ARCHIVE DESTINATION lib LIBRARY DESTINATION lib)
install(DIRECTORY include/mathset DESTINATION include)
install(DIRECTORY fonts/ DESTINATION share/mathset/fonts)

if(MATHSET_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
