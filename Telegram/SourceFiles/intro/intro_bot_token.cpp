/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_bot_token.h"

#include "intro/intro_widget.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "ui/widgets/fields/password_input.h"

#include "styles/style_intro.h"

namespace Intro {
namespace details {
namespace {

[[nodiscard]] bool IsBotToken(const QString &token) {
	static const auto RegExp = QRegularExpression(
		u"^[0-9]+:[A-Za-z0-9_-]+$"_q);
	return RegExp.match(token).hasMatch();
}

} // namespace

BotTokenWidget::BotTokenWidget(
	QWidget *parent,
	not_null<Main::Account*> account,
	not_null<Data*> data)
: Step(parent, account, data)
, _token(this, st::introPassword, tr::ayu_BotLoginToken()) {
	connect(_token, &Ui::PasswordInput::changed, [=] { hideError(); });

	setTitleText(tr::ayu_BotLoginTitle());
	setDescriptionText(tr::ayu_BotLoginDescription());
	setErrorCentered(true);
}

void BotTokenWidget::resizeEvent(QResizeEvent *e) {
	Step::resizeEvent(e);
	_token->moveToLeft(contentLeft(), contentTop() + st::introStepFieldTop);
}

void BotTokenWidget::setInnerFocus() {
	_token->setFocusFast();
}

void BotTokenWidget::activate() {
	Step::activate();
	showChildren();
	setInnerFocus();
}

void BotTokenWidget::finished() {
	Step::finished();
	apiClear();
	cancelled();
}

void BotTokenWidget::cancelled() {
	api().request(base::take(_requestId)).cancel();
}

void BotTokenWidget::submit() {
	if (_requestId) {
		return;
	}
	const auto token = _token->getLastText().trimmed();
	if (!IsBotToken(token)) {
		showTokenError(tr::ayu_BotLoginInvalid());
		return;
	}
	hideError();
	cancelNearestDcRequest();

	_requestId = api().request(MTPauth_ImportBotAuthorization(
		MTP_int(0), // flags
		MTP_int(ApiId),
		MTP_string(ApiHash),
		MTP_string(token)
	)).done([=](const MTPauth_Authorization &result) {
		_requestId = 0;
		finish(result);
	}).fail([=](const MTP::Error &error) {
		_requestId = 0;
		requestFail(error);
	}).handleFloodErrors().send();
}

void BotTokenWidget::requestFail(const MTP::Error &error) {
	const auto &type = error.type();
	if (MTP::IsFloodError(error)) {
		showTokenError(tr::lng_flood_error());
	} else if (type == u"ACCESS_TOKEN_INVALID"_q
		|| type == u"ACCESS_TOKEN_EXPIRED"_q) {
		showTokenError(tr::ayu_BotLoginInvalid());
	} else if (!MTP::IgnoreError(error)) {
		showTokenError(rpl::single(type));
	}
}

void BotTokenWidget::showTokenError(rpl::producer<QString> text) {
	_token->setFocus();
	_token->showError();
	showError(std::move(text));
}

} // namespace details
} // namespace Intro
