// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/components/avatar_corners_preview.h"

#include "apiwrap.h"
#include "data/data_chat_participant_status.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "ui/effects/ripple_animation.h"
#include "ui/empty_userpic.h"
#include "ui/painter.h"
#include "ui/userpic_view.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"

#include "styles/style_ayu_icons.h"
#include "styles/style_dialogs.h"
#include "styles/style_settings.h"

namespace {

constexpr auto kChannelId = ChannelId(2331068091);

const auto kChannelUsername = u"AyuGramReleases"_q;
const auto kChannelName = u"AyuGram Releases"_q;
const auto kMessageText = u"Better late than never"_q;

} // namespace

AvatarCornersPreview::AvatarCornersPreview(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: RpWidget(parent)
, _controller(controller)
, _emptyUserpic(
	Ui::EmptyUserpic::UserpicColor(
		Data::DecideColorIndex(
			peerFromChannel(kChannelId))),
	kChannelName) {
	const auto &row = st::defaultDialogRow;
	setFixedHeight(row.height);
	setCursor(Qt::PointingHandCursor);
	resolveChannel();
}

void AvatarCornersPreview::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	const auto &row = st::defaultDialogRow;
	const auto photoSize = row.photoSize;
	const auto xShift = st::settingsButtonNoIcon.padding.left()
		- row.padding.left();
	const auto userpicX = row.padding.left() + xShift;
	const auto userpicY = (height() - photoSize) / 2;

	p.fillRect(rect(), st::windowBg);

	if (_ripple) {
		_ripple->paint(p, 0, 0, width());
		if (_ripple->empty()) {
			_ripple.reset();
		}
	}

	if (_peer) {
		_peer->paintUserpicLeft(
			p,
			_userpicView,
			userpicX,
			userpicY,
			width(),
			photoSize);
	} else {
		_emptyUserpic.paintCircle(
			p,
			userpicX,
			userpicY,
			width(),
			photoSize);
	}

	p.setPen(st::dialogsNameFg);
	p.setFont(st::semiboldFont);
	p.drawText(
		row.nameLeft + xShift,
		row.nameTop + st::semiboldFont->ascent,
		kChannelName);

	const auto nameWidth = st::semiboldFont->width(kChannelName);
	const auto &badge = st::dialogsExteraOfficialIcon.icon;
	badge.paint(p, row.nameLeft + xShift + nameWidth, row.nameTop, width());

	p.setPen(st::dialogsTextFg);
	p.setFont(st::dialogsTextFont);
	p.drawText(
		row.textLeft + xShift,
		row.textTop + st::dialogsTextFont->ascent,
		kMessageText);
}

void AvatarCornersPreview::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		if (!_ripple) {
			auto mask = Ui::RippleAnimation::RectMask(size());
			_ripple = std::make_unique<Ui::RippleAnimation>(
				st::defaultRippleAnimation,
				std::move(mask),
				[=] { update(); });
		}
		_ripple->add(e->pos());
	}
}

void AvatarCornersPreview::mouseReleaseEvent(QMouseEvent *e) {
	if (_ripple) {
		_ripple->lastStop();
	}
	if (e->button() == Qt::LeftButton && rect().contains(e->pos())) {
		_controller->showPeerByLink(Window::PeerByLinkInfo{
			.usernameOrId = kChannelUsername,
		});
	}
}

void AvatarCornersPreview::resolveChannel() {
	const auto session = &_controller->session();
	_peer = session->data().peerByUsername(kChannelUsername);
	if (_peer) {
		_peer->loadUserpic();
		subscribeToUpdates();
		return;
	}
	const auto weak = base::make_weak(this);
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(kChannelUsername),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		if (const auto strong = weak.get()) {
			session->data().processUsers(result.data().vusers());
			session->data().processChats(result.data().vchats());
			strong->_peer = session->data().peerLoaded(
				peerFromMTP(result.data().vpeer()));
			if (strong->_peer) {
				strong->_peer->loadUserpic();
				strong->subscribeToUpdates();
			}
			strong->update();
		}
	}).send();
}

void AvatarCornersPreview::subscribeToUpdates() {
	if (!_peer) {
		return;
	}
	_peer->session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		update();
	}, lifetime());
}
