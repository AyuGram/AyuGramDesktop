# This is the source code of AyuGram for Desktop.
#
# We do not and cannot prevent the use of our code,
# but be respectful and credit the original author.
#
# Copyright @Radolyn, 2026

add_executable(test_ayu_features)
init_non_host_target(test_ayu_features "(tests)")

nice_target_sources(test_ayu_features ${src_loc}
PRIVATE
    ayu/features/deleted_alert/deleted_alert.cpp
    ayu/features/deleted_alert/deleted_alert.h
    ayu/features/history_export/history_export.cpp
    ayu/features/history_export/history_export.h
    tests/test_ayu_features.cpp
)

target_include_directories(test_ayu_features
PRIVATE
    ${src_loc}
)

set_target_properties(test_ayu_features PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_ayu_features
)
