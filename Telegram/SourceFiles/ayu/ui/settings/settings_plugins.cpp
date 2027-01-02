// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_plugins.h"

#include "exd/exd_config.h"
#include "exd/exd_plugins_ui.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

namespace Settings {

rpl::producer<QString> AyuPlugins::title() {
	return rpl::single(Exd::Text("Плагины", "Plugins"));
}

AyuPlugins::AyuPlugins(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuPlugins::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	Exd::Plugins::FillPluginsPage(content, controller());
	Ui::ResizeFitChild(this, content);
}

Type AyuPluginsId() {
	return AyuPlugins::Id();
}

} // namespace Settings
