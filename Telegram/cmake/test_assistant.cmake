add_executable(test_assistant_core)
init_non_host_target(test_assistant_core "(tests)")
nice_target_sources(test_assistant_core ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_controller.cpp
    ayu/features/assistant/assistant_controller.h
    ayu/features/assistant/assistant_policy.cpp
    ayu/features/assistant/assistant_policy.h
    ayu/features/assistant/assistant_provider.cpp
    ayu/features/assistant/assistant_provider.h
    ayu/features/assistant/assistant_types.h
    tests/test_assistant_core.cpp
)
target_include_directories(test_assistant_core PRIVATE ${src_loc})
target_link_libraries(test_assistant_core PRIVATE desktop-app::lib_base desktop-app::external_qt)
set_target_properties(test_assistant_core PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_core
)

add_executable(test_assistant_network)
init_non_host_target(test_assistant_network "(tests)")
nice_target_sources(test_assistant_network ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_policy.cpp
    ayu/features/assistant/assistant_policy.h
    ayu/features/assistant/assistant_provider.cpp
    ayu/features/assistant/assistant_provider.h
    ayu/features/assistant/assistant_types.h
    tests/test_assistant_network.cpp
)
target_include_directories(test_assistant_network PRIVATE ${src_loc})
target_link_libraries(test_assistant_network PRIVATE desktop-app::lib_base desktop-app::external_qt)
set_target_properties(test_assistant_network PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_network
)

add_executable(test_assistant_companion)
init_non_host_target(test_assistant_companion "(tests)")
nice_target_sources(test_assistant_companion ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_companion.cpp
    ayu/features/assistant/assistant_companion.h
    tests/test_assistant_companion.cpp
)
target_include_directories(test_assistant_companion PRIVATE ${src_loc})
target_link_libraries(test_assistant_companion PRIVATE desktop-app::lib_base desktop-app::external_qt)
if (APPLE)
    target_link_frameworks(test_assistant_companion
    PRIVATE
        CoreFoundation
        Security)
endif()
set_target_properties(test_assistant_companion PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_companion
)

add_executable(test_assistant_openai)
init_non_host_target(test_assistant_openai "(tests)")
nice_target_sources(test_assistant_openai ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_policy.cpp
    ayu/features/assistant/assistant_policy.h
    ayu/features/assistant/assistant_provider.cpp
    ayu/features/assistant/assistant_provider.h
    ayu/features/assistant/assistant_types.h
    tests/test_assistant_openai.cpp
)
target_include_directories(test_assistant_openai PRIVATE ${src_loc})
target_link_libraries(test_assistant_openai PRIVATE desktop-app::lib_base desktop-app::external_qt)
set_target_properties(test_assistant_openai PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_openai
)

add_executable(test_assistant_policy)
init_non_host_target(test_assistant_policy "(tests)")
nice_target_sources(test_assistant_policy ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_policy.cpp
    ayu/features/assistant/assistant_policy.h
    ayu/features/assistant/assistant_types.h
    tests/test_assistant_policy.cpp
)
target_include_directories(test_assistant_policy PRIVATE ${src_loc})
target_link_libraries(test_assistant_policy PRIVATE desktop-app::lib_base desktop-app::external_qt)
set_target_properties(test_assistant_policy PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_policy
)

add_executable(test_assistant_voice)
init_non_host_target(test_assistant_voice "(tests)")
nice_target_sources(test_assistant_voice ${src_loc}
PRIVATE
    ayu/features/assistant/assistant_voice_pcm.cpp
    ayu/features/assistant/assistant_voice_pcm.h
    media/audio/media_audio_speech_models.cpp
    media/audio/media_audio_transcription.h
    tests/test_assistant_voice.cpp
)
target_include_directories(test_assistant_voice PRIVATE ${src_loc})
target_link_libraries(test_assistant_voice PRIVATE
    desktop-app::lib_base
    desktop-app::external_qt
    desktop-app::external_zlib
)
set_target_properties(test_assistant_voice PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_assistant_voice
)
