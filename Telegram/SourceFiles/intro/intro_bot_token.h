/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "intro/intro_step.h"
#include "mtproto/sender.h"

namespace Ui {
class PasswordInput;
} // namespace Ui

namespace Intro {
namespace details {

class BotTokenWidget final : public Step {
public:
	BotTokenWidget(
		QWidget *parent,
		not_null<Main::Account*> account,
		not_null<Data*> data);

	void setInnerFocus() override;
	void activate() override;
	void finished() override;
	void cancelled() override;
	void submit() override;

	bool hasBack() const override {
		return true;
	}

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	void showTokenError(rpl::producer<QString> text);
	void requestFail(const MTP::Error &error);

	object_ptr<Ui::PasswordInput> _token;
	mtpRequestId _requestId = 0;

};

} // namespace details
} // namespace Intro
