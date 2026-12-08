# SPDX-License-Identifier: GPL-3.0-or-later
#
# oblio-core: the shell's C++ backend, the QML module Oblio.Core. desktop/setup builds it on each machine and
# installs <prefix>/qml/Oblio/Core; the shell finds it through QML_IMPORT_PATH. tools/core-check builds and tests it.
# A domain is one folder that adds its files to oblio_core: one add_subdirectory line below (and its tests in tests/).

cmake_minimum_required(VERSION 3.21)
project(oblio-core LANGUAGES CXX)

option(OBLIO_CORE_TESTS "Build the tests (ctest)" OFF)
option(OBLIO_CORE_WERROR "Warnings are errors (on with the tests; the lint build turns it off)" ${OBLIO_CORE_TESTS})
option(OBLIO_CORE_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Qml Concurrent)
qt_standard_project_setup(REQUIRES 6.5)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_definitions(QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII QT_NO_KEYWORDS)
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow)
if(OBLIO_CORE_WERROR)
    add_compile_options(-Werror)
endif()
if(OBLIO_CORE_SANITIZE)
    set(sanitize -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_compile_options(${sanitize})
    add_link_options(${sanitize})
endif()

# the module's files land in <build>/qml/Oblio/Core, the layout of the installed one (the shell's tests and the
# lint gate import from <build>/qml)
set(qml_dir ${CMAKE_BINARY_DIR}/qml)
# one shared library is both the code (the tests link it) and the plugin Quickshell loads
qt_add_library(oblio_core SHARED)
qt_add_qml_module(oblio_core
    URI Oblio.Core
    VERSION 1.0
    PLUGIN_TARGET oblio_core
    OUTPUT_DIRECTORY ${qml_dir}/Oblio/Core
)
target_link_libraries(oblio_core PUBLIC Qt6::Core Qt6::Qml PRIVATE Qt6::Concurrent)

add_subdirectory(user)
add_subdirectory(files)
add_subdirectory(network)
add_subdirectory(notifications)
add_subdirectory(backlight)

install(TARGETS oblio_core LIBRARY DESTINATION qml/Oblio/Core)
install(FILES ${qml_dir}/Oblio/Core/qmldir ${qml_dir}/Oblio/Core/oblio_core.qmltypes DESTINATION qml/Oblio/Core)

if(OBLIO_CORE_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
