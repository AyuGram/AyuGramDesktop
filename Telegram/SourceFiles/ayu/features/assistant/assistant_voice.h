// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_voice_pcm.h"
#include "media/audio/media_audio_transcription.h"
#include "rpl/lifetime.h"
#include "rpl/producer.h"

#include <utility>

#include <QtCore/QByteArray>

#include <functional>
#include <memory>
#include <vector>

namespace Ayu::Assistant {

struct VoicePromptState;

template <typename Capture, typename OnChunk, typename OnError>
void StartVoicePromptMicrophone(
		Capture &capture,
		OnChunk onChunk,
		OnError onError,
		rpl::lifetime &lifetime) {
	capture.start(std::move(onChunk));
	capture.updated() | rpl::on_error(std::move(onError), lifetime);
}

class VoicePromptCapture final {
public:
	using ErrorCallback = std::function<void(QString)>;
	using ResultCallback = std::function<void(Media::Speech::Result)>;
	using StateCallback = std::function<void(bool, bool)>;

	~VoicePromptCapture();

	[[nodiscard]] bool active() const;
	[[nodiscard]] bool transcribing() const;
	void start(
		Media::Speech::ModelFiles files,
		StateCallback stateChanged,
		ErrorCallback error,
		ResultCallback result);
	void finish();
	void cancel();

private:
	std::shared_ptr<VoicePromptState> _state;
	std::shared_ptr<bool> _owner = std::make_shared<bool>(true);
	std::shared_ptr<quint64> _generationSource = std::make_shared<quint64>(0);
	rpl::lifetime _lifetime;
};

} // namespace Ayu::Assistant
