# SPDX-License-Identifier: GPL-3.0-or-later
# one QtTest executable per class: oblio_core_test(tst_name) builds tst_name.cpp and registers it with ctest
find_package(Qt6 REQUIRED COMPONENTS Test)

function(oblio_core_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE oblio_core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

oblio_core_test(tst_userinfo)
oblio_core_test(tst_desktopfolder)
oblio_core_test(tst_fileops)
oblio_core_test(tst_launch)
# a GUI test (the clipboard) without a display
set_tests_properties(tst_launch PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
