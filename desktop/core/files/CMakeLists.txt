# SPDX-License-Identifier: GPL-3.0-or-later
# files: the Desktop folder as a model, file jobs, launching, the file clipboard, the user's folders (GIO, like Files)
# GLOBAL: oblio_core is declared one folder up and links these
find_package(Qt6 REQUIRED COMPONENTS Gui DBus GLOBAL)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET GLOBAL gio-2.0 gio-unix-2.0)

target_sources(oblio_core PRIVATE
    Gio.h
    FileEntry.h FileEntry.cpp
    DesktopFolder.h DesktopFolder.cpp
    FolderWorker.h FolderWorker.cpp
    Thumbnails.h Thumbnails.cpp
    UserDirs.h UserDirs.cpp
    FileOps.h FileOps.cpp
    Launch.h Launch.cpp
    FileClipboard.h FileClipboard.cpp
)
target_include_directories(oblio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(oblio_core PUBLIC Qt6::Gui PUBLIC PkgConfig::GIO PRIVATE Qt6::DBus)
