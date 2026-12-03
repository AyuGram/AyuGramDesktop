/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

namespace Main {

enum class AppConfigResponse : uchar {
	Valid,
	Malformed,
	NotModified,
};

[[nodiscard]] inline bool AppConfigResponseResolves(
		bool verified,
		AppConfigResponse response) {
	return (response == AppConfigResponse::Valid)
		|| (verified && response == AppConfigResponse::NotModified);
}

} // namespace Main
