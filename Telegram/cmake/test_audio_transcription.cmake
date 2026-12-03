add_executable(test_audio_transcription)
init_non_host_target(test_audio_transcription "(tests)")
nice_target_sources(test_audio_transcription ${src_loc}
PRIVATE
    history/view/controls/history_view_dictation.cpp
    tests/test_audio_transcription.cpp
    media/audio/media_audio_caption_track.cpp
    media/audio/media_audio_live_transcription.cpp
    media/audio/media_audio_streaming_recognizer.cpp
    media/audio/media_audio_streaming_recognizer.h
    media/audio/media_audio_call_captions.cpp
    media/audio/media_audio_call_captions.h
    media/audio/media_audio_transcription.cpp
    media/audio/media_audio_speech_models.cpp
    media/media_video_encode_still_composer.cpp
    media/media_captions.cpp
)
target_include_directories(test_audio_transcription PRIVATE ${src_loc})
target_link_libraries(test_audio_transcription PRIVATE
    desktop-app::lib_base
    desktop-app::lib_ffmpeg
    desktop-app::lib_ui
    desktop-app::external_tinyasr
    desktop-app::external_zlib
)
set_target_properties(test_audio_transcription PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_audio_transcription
)
