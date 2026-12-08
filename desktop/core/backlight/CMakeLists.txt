# SPDX-License-Identifier: GPL-3.0-or-later
# backlight: the built-in screen's brightness (sysfs + udev events, writes through logind)
# GLOBAL: oblio_core is declared one folder up and links these
find_package(Qt6 REQUIRED COMPONENTS DBus GLOBAL)
find_package(PkgConfig REQUIRED)
pkg_check_modules(UDEV REQUIRED IMPORTED_TARGET GLOBAL libudev)

target_sources(oblio_core PRIVATE Backlight.h Backlight.cpp)
target_include_directories(oblio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(oblio_core PRIVATE Qt6::DBus PkgConfig::UDEV)
