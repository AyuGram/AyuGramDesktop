// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/utils/metadata_parsers.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {

class GenericBox;

void ShowPluginInfoBox(
	not_null<Window::SessionController*> controller,
	const QString &pluginPath,
	AyuMetadata::PluginMetadata metadata);

} // namespace Ui
