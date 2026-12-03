// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <functional>

namespace Ayu::Assistant {

struct CompanionStatus {
	bool available = false;
	bool ready = false;
	bool paired = false;
	bool pairingRequested = false;
	bool voice = false;
	QString phase;
	QString detail;
	QString providerTitle;
	QString model;
	QString error;
	QStringList plugins;
};

[[nodiscard]] QString DefaultCompanionSocketPath();
[[nodiscard]] CompanionStatus ParseCompanionStatusResponse(
	const QByteArray &response);
[[nodiscard]] bool CompanionPeerVerified(qintptr socketDescriptor);
void FetchCompanionStatus(
	const QString &socketPath,
	std::function<void(CompanionStatus)> done,
	int timeoutMs = 2000);

} // namespace Ayu::Assistant
