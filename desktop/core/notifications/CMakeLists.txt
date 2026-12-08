# SPDX-License-Identifier: GPL-3.0-or-later
# notifications: the history's file (the server, cards and history list stay in services/Notifications.qml)
target_sources(oblio_core PRIVATE NotificationStore.h NotificationStore.cpp)
target_include_directories(oblio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
