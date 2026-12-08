# SPDX-License-Identifier: GPL-3.0-or-later
# network: iwd (Wi-Fi) and systemd-networkd (cables) over D-Bus, with an iwd agent for passwords
# GLOBAL: oblio_core is declared one folder up and links these
find_package(Qt6 REQUIRED COMPONENTS DBus GLOBAL)

target_sources(oblio_core PRIVATE
    IwdApi.h
    NetworkBus.h NetworkBus.cpp
    IwdAgents.h IwdAgents.cpp
    Iwd.h Iwd.cpp
    NetworkdLinks.h NetworkdLinks.cpp
    NetworkModel.h NetworkModel.cpp
    Connectivity.h Connectivity.cpp
)
target_include_directories(oblio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(oblio_core PRIVATE Qt6::DBus)
