/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/media_video_encode.h"

#include "ffmpeg/ffmpeg_frame_generator.h"
#include "lottie/lottie_frame_generator.h"

namespace Media::Encode {
namespace {

[[nodiscard]] std::unique_ptr<Ui::FrameGenerator> CreateEntityFrameGenerator(
		const AnimatedEntity &entity) {
	if (entity.kind == AnimatedEntity::Kind::Lottie) {
		return std::make_unique<Lottie::FrameGenerator>(entity.bytes);
	} else if (!entity.path.isEmpty()) {
		return std::make_unique<FFmpeg::FrameGenerator>(entity.path);
	}
	return std::make_unique<FFmpeg::FrameGenerator>(entity.bytes);
}

} // namespace

StillComposer::StillComposer(const std::vector<Layer> &overlay)
: StillComposer(overlay, &CreateEntityFrameGenerator) {
}

} // namespace Media::Encode
