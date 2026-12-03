/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/media_video_encode.h"

#include "media/media_captions.h"
#include "ui/effects/frame_generator.h"

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

namespace Media::Encode {
namespace {

constexpr auto kSkippedFrameSide = 2;

[[nodiscard]] QSize EntityFrameSize(const AnimatedEntity &entity) {
	return entity.cutout
		? entity.cutout->frames.size()
		: entity.geometry.size().toSize();
}

class EntityPlayer final {
public:
	EntityPlayer(
		const AnimatedEntity &entity,
		const EntityFrameGeneratorFactory &factory)
	: _size(EntityFrameSize(entity))
	, _from(std::max(entity.from, crl::time(0)))
	, _trimmed(entity.till > _from)
	, _till(_trimmed ? entity.till : std::numeric_limits<crl::time>::max())
	, _loopDuration(_trimmed ? entity.till - _from : 0) {
		if (_size.isEmpty()
			|| (entity.bytes.isEmpty() && entity.path.isEmpty())) {
			return;
		}
		_generator = factory(entity);
	}

	[[nodiscard]] QImage frameAt(crl::time position) {
		const auto skippedSize = QSize(kSkippedFrameSide, kSkippedFrameSide);
		while (_generator && (_covered <= position)) {
			const auto start = _sourcePosition;
			const auto skip = (start < _from);
			auto frame = _generator->renderNext(
				skip ? QImage() : std::move(_storage),
				skip ? skippedSize : _size);
			if (frame.image.isNull()) {
				restart();
				continue;
			}
			const auto end = start + std::max(frame.duration, crl::time(1));
			_sourcePosition = end;
			if ((end > _from) && (start < _till)) {
				if (skip) {
					frame.image = _generator->renderCurrent(
						std::move(_storage),
						_size).image;
				}
				_shown = true;
				_storage = std::move(_current);
				_current = std::move(frame.image);
				_covered += std::min(end, _till) - std::max(start, _from);
			} else if (!skip) {
				_storage = std::move(frame.image);
			}
			if (frame.last && _shown && _trimmed && (end < _till)) {
				_covered += _till - end;
			}
			if (frame.last && !_loopDuration) {
				_loopDuration = std::max(end - _from, crl::time(1));
			}
			if (frame.last || (end >= _till)) {
				restart();
			}
		}
		return _current;
	}

	[[nodiscard]] crl::time captionPosition(crl::time position) const {
		return (_loopDuration > 0)
			? (position % _loopDuration)
			: position;
	}

private:
	void restart() {
		if (!std::exchange(_shown, false)) {
			_generator = nullptr;
			return;
		}
		_generator->jumpToStart();
		_sourcePosition = 0;
	}

	std::unique_ptr<Ui::FrameGenerator> _generator;
	QImage _current;
	QImage _storage;
	QSize _size;
	crl::time _from = 0;
	bool _trimmed = false;
	crl::time _till = 0;
	crl::time _covered = 0;
	crl::time _sourcePosition = 0;
	crl::time _loopDuration = 0;
	bool _shown = false;

};

} // namespace

struct StillComposer::Implementation {
	Implementation(
		const std::vector<Layer> &overlay,
		const EntityFrameGeneratorFactory &factory)
	: overlay(overlay) {
		players.reserve(overlay.size());
		for (const auto &layer : overlay) {
			const auto entity = std::get_if<AnimatedEntity>(&layer);
			players.push_back(entity
				? std::make_unique<EntityPlayer>(*entity, factory)
				: nullptr);
		}
		composites = std::vector<QImage>(overlay.size());
	}

	std::vector<Layer> overlay;
	std::vector<std::unique_ptr<EntityPlayer>> players;
	std::vector<QImage> composites;
};

StillComposer::StillComposer(
	const std::vector<Layer> &overlay,
	EntityFrameGeneratorFactory factory)
: _implementation(std::make_unique<Implementation>(overlay, factory)) {
}

StillComposer::~StillComposer() = default;

// Frame goes under the cut hole; picture alpha trims it to bubble shape.
const QImage &ComposeCutout(
		const AnimatedEntity::Cutout &cutout,
		const QImage &frame,
		QImage &composite) {
	if (composite.isNull()) {
		composite = cutout.picture.copy();
		composite.setDevicePixelRatio(1.);
	}
	auto p = QPainter(&composite);
	p.setClipRect(cutout.hole);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.setCompositionMode(QPainter::CompositionMode_Source);
	p.drawImage(cutout.hole, cutout.picture, cutout.hole);
	p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
	p.drawImage(cutout.hole, cutout.mask);
	p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
	p.drawImage(cutout.frames, frame);
	p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
	p.drawImage(cutout.hole, cutout.picture, cutout.hole);
	return composite;
}

void StillComposer::paint(QPainter *p, crl::time position) {
	const auto impl = _implementation.get();
	for (auto index = 0; index != int(impl->overlay.size()); ++index) {
		if (const auto &player = impl->players[index]) {
			const auto &entity = std::get<AnimatedEntity>(impl->overlay[index]);
			const auto frame = player->frameAt(position);
			const auto &cutout = entity.cutout;
			if (frame.isNull() && !cutout) {
				continue;
			}
			p->save();
			const auto center = entity.geometry.center();
			p->translate(center);
			if (entity.rotation != 0.) {
				p->rotate(entity.rotation);
			}
			if (entity.flipped) {
				p->scale(-1., 1.);
			}
			p->translate(-center);
			if (entity.round) {
				auto clip = QPainterPath();
				clip.addEllipse(entity.geometry);
				p->setClipPath(clip);
			}
			if (cutout && frame.isNull()) {
				p->drawImage(entity.geometry, cutout->picture);
			} else if (cutout) {
				p->drawImage(
					entity.geometry,
					ComposeCutout(*cutout, frame, impl->composites[index]));
			} else {
				p->drawImage(entity.geometry, frame);
			}
			if (entity.captions) {
				p->save();
				if (entity.flipped) {
					const auto center = entity.geometry.center().x();
					p->translate(center, 0.);
					p->scale(-1., 1.);
					p->translate(-center, 0.);
				}
				Captions::Paint(
					p,
					entity.geometry,
					Speech::CaptionTextAt(
						*entity.captions,
						player->captionPosition(position)));
				p->restore();
			}
			p->restore();
		} else {
			p->drawImage(0, 0, std::get<QImage>(impl->overlay[index]));
		}
	}
}

} // namespace Media::Encode
