# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

add_library(external_tinyasr INTERFACE IMPORTED GLOBAL)
add_library(desktop-app::external_tinyasr ALIAS external_tinyasr)

if (DESKTOP_APP_USE_PACKAGED OR LINUX)
    if (NOT TARGET desktop-app::external_tdesktop_rust)
        find_library(DESKTOP_APP_TINYASR_LIBRARY tinyasr REQUIRED)
        target_link_libraries(external_tinyasr INTERFACE "${DESKTOP_APP_TINYASR_LIBRARY}")
    endif()
    find_path(DESKTOP_APP_TINYASR_INCLUDE_DIR tinyasr.h PATH_SUFFIXES tinyasr REQUIRED)
    set(tinyasr_include "${DESKTOP_APP_TINYASR_INCLUDE_DIR}")
elseif (WIN32)
    set(tinyasr_include ${libs_loc}/tdesktop_rust/out/include/tinyasr)
elseif (APPLE)
    set(tinyasr_include ${libs_loc}/local/include/tinyasr)
endif()

target_include_directories(external_tinyasr SYSTEM
INTERFACE
    ${tinyasr_include}
)

target_link_libraries(external_tinyasr
INTERFACE
    $<TARGET_NAME_IF_EXISTS:desktop-app::external_tdesktop_rust>
)
