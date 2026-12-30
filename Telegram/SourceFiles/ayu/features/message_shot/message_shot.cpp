// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/message_shot/message_shot.h"

#include "ayu/ui/boxes/message_shot_box.h"
#include "ayu/ui/message_history/history_inner.h"
#include "ayu/utils/telegram_helpers.h"
#include "ayu/ayu_settings.h"
#include "base/call_delayed.h"
#include "boxes/abstract_box.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_forum.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "dialogs/ui/dialogs_video_userpic.h"
#include "history/view/media/history_view_media.h"
#include "history/view/history_view_element.h"
#include "history/history.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "qguiapplication.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/layers/box_content.h"
#include "ui/painter.h"
#include "window/themes/window_theme.h"

#include "styles/style_ayu_styles.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"

namespace AyuFeatures::MessageShot {
namespace {

constexpr auto kPreloadTimeout = crl::time(3000);

} // namespace

ShotConfig *config = nullptr;

bool takingShot = false;
bool choosingTheme = false;

void setShotConfig(ShotConfig &config) {
	MessageShot::config = &config;
}

void resetShotConfig() {
	config = nullptr;
}

ShotConfig getShotConfig() {
	return *config;
}

bool ignoreRender(RenderPart part) {
	if (!config) {
		return false;
	}

	const auto &s = AyuSettings::getInstance().messageShotSettings();
	return isTakingShot()
		&& ((part == RenderPart::Date && !s.showDate())
			|| (part == RenderPart::Reactions && !s.showReactions())
			|| (part == RenderPart::HeaderDecorations
				&& !s.showHeaderDecorations()));
}

bool isTakingShot() {
	return takingShot;
}

bool setChoosingTheme(bool val) {
	choosingTheme = val;
	return choosingTheme;
}

bool isChoosingTheme() {
	return choosingTheme;
}

class MessageShotDelegate final : public HistoryView::DefaultElementDelegate
{
public:
	MessageShotDelegate(
		not_null<QWidget*> parent,
		not_null<Ui::ChatStyle*> st,
		Fn<void()> update,
		not_null<History*> history);

	bool elementAnimationsPaused() override;
	not_null<Ui::PathShiftGradient*> elementPathShiftGradient() override;
	HistoryView::Context elementContext() override;
	bool elementHideReply(not_null<const HistoryView::Element*> view) override;
	HistoryView::ElementChatMode elementChatMode() override;

private:
	const QPointer<QWidget> _parent;
	const std::unique_ptr<Ui::PathShiftGradient> _pathGradient;
	not_null<History*> _history;

};

MessageShotDelegate::MessageShotDelegate(
		not_null<QWidget*> parent,
		not_null<Ui::ChatStyle*> st,
		Fn<void()> update,
		not_null<History*> history)
: _parent(parent.get())
, _pathGradient(HistoryView::MakePathShiftGradient(st, update))
, _history(history) {
}

bool MessageShotDelegate::elementAnimationsPaused() {
	return _parent && _parent->window()->isActiveWindow();
}

auto MessageShotDelegate::elementPathShiftGradient()
-> not_null<Ui::PathShiftGradient*> {
	return _pathGradient.get();
}

HistoryView::Context MessageShotDelegate::elementContext() {
	return HistoryView::Context::AdminLog;
}

bool MessageShotDelegate::elementHideReply(
		not_null<const HistoryView::Element*> view) {
	if (const auto reply = view->data()->Get<HistoryMessageReply>()) {
		const auto replyToPeerId = reply->externalPeerId()
			? reply->externalPeerId()
			: _history->peer->id;

		if (reply->fields().manualQuote) {
			return false;
		} else if (replyToPeerId == _history->peer->id) {
			const auto forum = _history->asForum();
			return forum && forum->topicFor(reply->messageId());
		}
	}
	return false;
}

HistoryView::ElementChatMode MessageShotDelegate::elementChatMode() {
	using Mode = HistoryView::ElementChatMode;
	return Mode::Wide;
}

QImage removeEmptySpaceAround(const QImage &original) {
	if (original.isNull()) {
		return {};
	}

	const auto image = (original.format()
			== QImage::Format_ARGB32_Premultiplied)
		? original
		: original.convertToFormat(QImage::Format_ARGB32_Premultiplied);

	auto minX = image.width();
	auto minY = image.height();
	auto maxX = 0;
	auto maxY = 0;

	for (auto y = 0; y < image.height(); ++y) {
		const auto line = reinterpret_cast<const QRgb*>(
			image.constScanLine(y));
		for (auto x = 0; x < image.width(); ++x) {
			if (qAlpha(line[x]) != 0) {
				minX = std::min(minX, x);
				minY = std::min(minY, y);
				maxX = std::max(maxX, x);
				maxY = std::max(maxY, y);
			}
		}
	}

	if (minX > maxX || minY > maxY) {
		LOG(("Image is fully transparent ?"));
		return {};
	}

	return image.copy(
		QRect(minX, minY, maxX - minX + 1, maxY - minY + 1));
}

QImage addPadding(const QImage &original) {
	if (original.isNull()) {
		return {};
	}

	const auto padding = st::messageShotPadding * style::DevicePixelRatio();
	auto paddedImage = QImage(
		original.width() + 2 * padding,
		original.height() + 2 * padding,
		QImage::Format_ARGB32_Premultiplied);
	paddedImage.setDevicePixelRatio(style::DevicePixelRatio());
	paddedImage.fill(Qt::transparent);

	auto painter = QPainter(&paddedImage);
	painter.drawImage(
		st::messageShotPadding,
		st::messageShotPadding,
		original);
	painter.end();

	return paddedImage;
}

std::shared_ptr<Ui::ChatStyle> makeWindowChatStyle(
		not_null<Window::SessionController*> controller) {
	// The window's own style has its colors changed in the plain chat mode.
	const auto theme = controller->chatStyleTheme();
	const auto palette = theme ? theme->palette() : nullptr;
	return std::make_shared<Ui::ChatStyle>(palette
		? not_null<const style::palette*>(palette)
		: style::main_palette::get());
}

QColor makeDefaultBackgroundColor() {
	if (Window::Theme::IsNightMode()) {
		return st::boxBg->c.lighter(175);
	}

	return st::boxBg->c.darker(110);
}

namespace {

[[nodiscard]] QImage renderPatternBackground(
		const Ui::ChatThemeBackground &background,
		QSize area,
		int tileSize) {
	const auto ratio = style::DevicePixelRatio();
	const auto &gradient = background.gradientForFill;
	auto result = gradient.isNull()
		? QImage(area * ratio, QImage::Format_ARGB32_Premultiplied)
		: gradient.scaled(
			area * ratio,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation).convertToFormat(
				QImage::Format_ARGB32_Premultiplied);
	if (gradient.isNull()) {
		result.fill(Qt::transparent);
	}
	result.setDevicePixelRatio(ratio);
	if (background.prepared.isNull()) {
		return result;
	}

	auto p = QPainter(&result);
	if (!gradient.isNull()) {
		if (background.patternOpacity >= 0.) {
			p.setCompositionMode(QPainter::CompositionMode_SoftLight);
			p.setOpacity(background.patternOpacity);
		} else {
			p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
		}
	}
	auto tile = background.prepared.scaled(
		tileSize * ratio,
		tileSize * ratio,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation);
	tile.setDevicePixelRatio(ratio);
	const auto w = tile.width() / float64(ratio);
	const auto h = tile.height() / float64(ratio);
	const auto cx = int(std::ceil(area.width() / w));
	const auto cols = ((cx / 2) * 2) + 1;
	const auto rows = int(std::ceil(area.height() / h));
	const auto xshift = (area.width() - cols * w) / 2.;
	for (auto y = 0; y != rows; ++y) {
		for (auto x = 0; x != cols; ++x) {
			p.drawImage(QPointF(xshift + x * w, y * h), tile);
		}
	}
	if (!gradient.isNull()
		&& background.patternOpacity < 0.
		&& background.patternOpacity > -1.) {
		p.setCompositionMode(QPainter::CompositionMode_SourceOver);
		p.setOpacity(1. + background.patternOpacity);
		p.fillRect(QRect(QPoint(), area), Qt::black);
	}
	p.end();
	return result;
}

} // namespace

QImage renderBackground(
		not_null<Window::SessionController*> controller,
		QSize size) {
	const auto background = getPersistedBackground().value_or(
		controller->defaultChatTheme()->background());
	auto result = QImage(
		size * style::DevicePixelRatio(),
		QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(style::DevicePixelRatio());
	result.fill(background.colorForFill.value_or(
		makeDefaultBackgroundColor()));
	if (background.colorForFill) {
		return result;
	}
	const auto chat = controller->content()->size();
	const auto area = size.expandedTo(chat);
	const auto shift = QPoint(
		(area.width() - size.width()) / 2,
		(area.height() - size.height()) / 2);
	if (background.isPattern) {
		QPainter(&result).drawImage(
			-shift,
			renderPatternBackground(
				background,
				area,
				std::max(chat.height(), 1)));
		return result;
	}
	const auto request = Ui::CacheBackgroundRequest{
		.background = background,
		.area = area,
	};
	if (request) {
		const auto cache = Ui::CacheBackground(request);
		QPainter(&result).drawImage(
			QPoint(cache.x, cache.y) - shift,
			cache.image);
	}
	return result;
}

void Make(
		not_null<QWidget*> box,
		const ShotConfig &config,
		const Fn<void(QImage&, bool)> &callback) {
	const auto controller = config.controller;
	const auto st = config.st;
	auto messages = config.messages;

	if (messages.empty()) {
		return;
	}

	// remove deleted messages
	const auto &data = controller->session().data();
	const auto removed = std::ranges::remove_if(messages, [&](
			const auto &message) {
		return !data.message(message->fullId());
	});
	messages.erase(removed.begin(), removed.end());

	if (messages.empty()) {
		return;
	}

	struct CreatedViews {
		std::shared_ptr<MessageShotDelegate> delegate;
		std::unordered_map<
			not_null<HistoryItem*>,
			std::shared_ptr<HistoryView::Element>> list;
	};
	const auto createdViews = std::make_shared<CreatedViews>();
	const auto weakBox = QPointer<QWidget>(box.get());
	createdViews->delegate = std::make_shared<MessageShotDelegate>(
		box,
		st.get(),
		[=] {
			if (weakBox) {
				weakBox->update();
			}
		},
		messages.front()->history());
	createdViews->list.reserve(messages.size());
	for (const auto &message : messages) {
		createdViews->list.emplace(
			message,
			message->createView(createdViews->delegate.get()));
	}

	const auto getView = [createdViews](not_null<HistoryItem*> msg) {
		return createdViews->list.at(msg).get();
	};

	// recalculate blocks
	if (messages.size() > 1) {
		auto currentMsg = messages[0].get();

		for (auto i = 1; i != messages.size(); ++i) {
			const auto nextMsg = messages[i].get();
			if (getView(nextMsg)->isHidden()) {
				getView(nextMsg)->setDisplayDate(false);
			} else {
				const auto viewDate = getView(currentMsg)->dateTime();
				const auto nextDate = getView(nextMsg)->dateTime();
				getView(nextMsg)->setDisplayDate(
					nextDate.date() != viewDate.date());
				const auto attached = getView(nextMsg)->computeIsAttachToPrevious(
					getView(currentMsg));
				getView(nextMsg)->setAttachToPrevious(attached, getView(currentMsg));
				getView(currentMsg)->setAttachToNext(attached, getView(nextMsg));
				currentMsg = nextMsg;
			}
		}

		getView(messages[messages.size() - 1])->setAttachToNext(false);
	} else {
		getView(messages[0])->setAttachToPrevious(false);
		getView(messages[0])->setAttachToNext(false);
	}

	struct MediaPreload {
		std::vector<std::shared_ptr<Data::PhotoMedia>> photos;
		std::vector<std::shared_ptr<Data::DocumentMedia>> documents;
	};
	auto preload = std::make_shared<MediaPreload>();

	for (const auto &message : messages) {
		if (!message->media()) {
			continue;
		}
		const auto origin = Data::FileOrigin(message->fullId());
		if (const auto photo = message->media()->photo()) {
			auto media = photo->activeMediaView()
				? photo->activeMediaView()
				: photo->createMediaView();
			if (!media->loaded()) {
				photo->load(origin, LoadFromCloudOrLocal, false);
			}
			preload->photos.push_back(std::move(media));
		} else if (const auto document = message->media()->document()) {
			if (document->hasThumbnail()) {
				auto media = document->activeMediaView()
					? document->activeMediaView()
					: document->createMediaView();
				if (!media->thumbnail()) {
					document->loadThumbnail(origin);
				}
				preload->documents.push_back(std::move(media));
			}
		}
	}

	const auto boxSkip = st::boxPadding.left() + st::boxPadding.right();
	const auto shotWidth = std::clamp(
		controller->widget()->width()
			- boxSkip * 4
			- st::messageShotPadding * 2,
		st::msgMinWidth,
		st::msgMaxWidth + boxSkip);

	const auto render = [=, messages = std::move(messages)](bool final) {
		takingShot = true;

		// calculate the size of the image
		auto width = shotWidth;
		auto height = 0;

		for (const auto &message : messages) {
			const auto view = getView(message);

			view->itemDataChanged(); // refresh reactions
			height += view->resizeGetHeight(width);
			if (AyuSettings::getInstance().messageShotSettings().revealSpoilers()) {
				view->revealSpoilers();
			}
		}

		// create the image
		const auto ratio = style::DevicePixelRatio();
		auto image = QImage(
			QSize(width, height) * ratio,
			QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		image.fill(Qt::transparent);

		const auto viewport = QRect(0, 0, width, height);

		auto userpics = base::flat_map<
			not_null<PeerData*>,
			Ui::PeerUserpicView>();

		auto p = QPainter(&image);

		// draw the messages
		auto y = 0;
		for (const auto &message : messages) {
			const auto view = getView(message);

			const auto displayUserpic = view->displayFromPhoto() || message->isPost();

			const auto rect = QRect(0, 0, width, view->height());

			auto context = controller->defaultChatTheme()->preparePaintContext(
				st.get(),
				viewport,
				rect,
				rect,
				true);

			p.translate(0, y);
			view->draw(p, context);
			p.translate(0, -y);

			if (displayUserpic) {
				const auto picX = st::msgMargin.left();
				const auto picY = y + view->height() - st::msgPhotoSize;

				if (const auto from = message->displayFrom()) {
					Dialogs::Ui::PaintUserpic(
						p,
						from,
						nullptr,
						userpics[from],
						picX,
						picY,
						width,
						st::msgPhotoSize,
						context.paused);
				} else if (const auto info = message->displayHiddenSenderInfo()) {
					if (info->customUserpic.empty()) {
						info->emptyUserpic.paintCircle(
							p,
							picX,
							picY,
							width,
							st::msgPhotoSize);
					}
				}
			}

			y += view->height();
		}
		p.end();

		takingShot = false;

		auto result = addPadding(removeEmptySpaceAround(image));
		callback(result, final);
	};

	if (preload->documents.empty() && preload->photos.empty()) {
		render(true);
		return;
	}
	render(false); // render immediately to give box width

	struct PreloadState {
		Fn<void(bool)> render;
		rpl::lifetime lifetime;
	};
	const auto state = std::make_shared<PreloadState>();
	state->render = render;
	const auto finish = [](not_null<PreloadState*> raw) {
		if (const auto taken = base::take(raw->render)) {
			raw->lifetime.destroy();
			taken(true);
		}
	};
	const auto weak = std::weak_ptr<PreloadState>(state);
	rpl::single() | rpl::then(
		controller->session().downloaderTaskFinished()
	) | rpl::filter([=] {
		for (const auto &media : preload->photos) {
			if (media->owner()->loading()) {
				return false;
			}
		}
		for (const auto &media : preload->documents) {
			if (media->owner()->thumbnailLoading()) {
				return false;
			}
		}
		return true;
	}) | rpl::take(1) | rpl::on_next(crl::guard(box, [=] {
		if (const auto strong = weak.lock()) {
			finish(strong.get());
		}
	}), state->lifetime);
	controller->session().data().itemRemoved(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return std::ranges::any_of(createdViews->list, [&](const auto &pair) {
			return (pair.first.get() == item.get());
		});
	}) | rpl::on_next([=] {
		if (const auto strong = weak.lock()) {
			strong->render = nullptr;
			createdViews->list.clear();
			strong->lifetime.destroy();
		}
	}, state->lifetime);
	base::call_delayed(kPreloadTimeout, box, [=] {
		finish(state.get());
	});
}

namespace {

// 🥀🥀🥀

std::shared_ptr<Ui::ChatStyle> BuildShotChatStyle(
		not_null<Window::SessionController*> controller) {
	const auto &shot = AyuSettings::getInstance().messageShotSettings();
	const auto hasSavedTheme = shot.embeddedThemeType() != -1
		|| shot.cloudThemeId() != 0;
	const auto persistedPalette = getPersistedPalette();
	if (hasSavedTheme && persistedPalette) {
		return std::make_shared<Ui::ChatStyle>(persistedPalette.get());
	}
	return makeWindowChatStyle(controller);
}

template <typename ResolveMessage>
void ShowMessageShotBox(
		ResolveMessage resolveMessage,
		not_null<Window::SessionController*> controller,
		const MessageIdsList &ids,
		Fn<void()> clearSelected) {
	auto messages = std::vector<not_null<HistoryItem*>>();
	messages.reserve(ids.size());
	for (const auto item : ids) {
		if (const auto message = resolveMessage(item)) {
			messages.push_back(message);
		}
	}
	if (messages.empty()) {
		return;
	}

	const auto config = ShotConfig{
		controller,
		BuildShotChatStyle(controller),
		messages,
	};
	auto box = Box<MessageShotBox>(config);
	const auto raw = box.data();
	raw->boxClosing() | rpl::on_next([=] {
		if (raw->tookShot()) {
			clearSelected();
		}
	}, raw->lifetime());
	controller->show(std::move(box));
}

template <typename Widget, typename GetIds>
void WrapperImpl(
		not_null<Widget*> widget,
		not_null<Window::SessionController*> controller,
		GetIds getIds,
		Fn<void()> clearSelected) {
	const auto items = getIds(widget);
	if (items.empty()) {
		return;
	}

	const auto session = &widget->session();
	ShowMessageShotBox(
		[=](const auto item) { return session->data().message(item); },
		controller,
		items,
		std::move(clearSelected));
}

} // namespace

void Wrapper(
		not_null<HistoryView::ListWidget*> widget,
		Fn<void()> clearSelected) {
	WrapperImpl(
		widget,
		widget->controller(),
		[](const auto widget) { return widget->getSelectedIds(); },
		std::move(clearSelected));
}

void Wrapper(
		not_null<HistoryInner*> widget,
		not_null<Window::SessionController*> controller,
		Fn<void()> clearSelected) {
	WrapperImpl(
		widget,
		controller,
		[](const auto widget) { return widget->getSelectedItems(); },
		std::move(clearSelected));
}

void Wrapper(
		not_null<MessageHistory::InnerWidget*> widget,
		not_null<Window::SessionController*> controller,
		Fn<void()> clearSelected) {
	WrapperImpl(
		widget,
		controller,
		[](const auto widget) { return widget->getSelectedIds(); },
		std::move(clearSelected));
}

} // namespace AyuFeatures::MessageShot
