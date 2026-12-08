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
oblio_core_test(tst_networkmodel)
oblio_core_test(tst_connectivity)
# the mock iwd (Python + Gio) on a private bus; the test skips when dbus-daemon or python-gobject is missing
find_package(Qt6 REQUIRED COMPONENTS DBus)
target_link_libraries(tst_connectivity PRIVATE Qt6::DBus)
target_compile_definitions(tst_connectivity PRIVATE OBLIO_MOCK_IWD="${CMAKE_CURRENT_SOURCE_DIR}/mock_iwd.py")
oblio_core_test(tst_notificationstore)
oblio_core_test(tst_backlight)
target_link_libraries(tst_backlight PRIVATE Qt6::DBus)
