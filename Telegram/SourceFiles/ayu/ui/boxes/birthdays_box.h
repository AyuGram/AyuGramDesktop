// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/object_ptr.h"

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {

class BoxContent;

[[nodiscard]] rpl::producer<QString> BirthdaysTodayLabel(
	not_null<Main::Session*> session);

[[nodiscard]] object_ptr<BoxContent> PrepareBirthdaysBox(
	not_null<Window::SessionController*> window);

} // namespace Ui
