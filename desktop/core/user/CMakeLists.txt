# SPDX-License-Identifier: GPL-3.0-or-later
# user: who is logged in (the passwd entry)
target_sources(oblio_core PRIVATE UserInfo.h UserInfo.cpp)
target_include_directories(oblio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
