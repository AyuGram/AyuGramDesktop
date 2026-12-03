/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <algorithm>

namespace Ui {

struct NewsTypography {
	int body = 0;
	int preview = 0;
	int meta = 0;
};

[[nodiscard]] inline NewsTypography ComputeNewsTypography(int chatTextSize) {
	const auto scale = [](int size, int numerator) {
		return std::max(1, (size * numerator + 8) / 16);
	};
	return {
		.body = std::max(1, chatTextSize),
		.preview = scale(chatTextSize, 15),
		.meta = scale(chatTextSize, 13),
	};
}

struct NewsCompactLayoutRequest {
	int fullTextHeight = 0;
	int lineHeight = 0;
	int maxLines = 0;
	int minimumHeight = 0;
	int textTop = 0;
	int collapsedDateTop = 0;
	int dateHeight = 0;
};

struct NewsCompactLayout {
	int lines = 0;
	int textHeight = 0;
	int dateTop = 0;
	int height = 0;
};

[[nodiscard]] inline NewsCompactLayout ComputeNewsCompactLayout(
		NewsCompactLayoutRequest request) {
	if (request.fullTextHeight <= 0
		|| request.lineHeight <= 0
		|| request.maxLines <= 0
		|| request.minimumHeight <= 0
		|| request.dateHeight <= 0) {
		return {
			.lines = 1,
			.dateTop = request.collapsedDateTop,
			.height = request.minimumHeight,
		};
	}
	const auto lines = std::clamp(
		(request.fullTextHeight + request.lineHeight - 1) / request.lineHeight,
		1,
		request.maxLines);
	const auto textHeight = std::min(
		request.fullTextHeight,
		lines * request.lineHeight);
	const auto collapsedBottom = request.textTop + request.lineHeight;
	const auto gap = std::max(0, request.collapsedDateTop - collapsedBottom);
	const auto dateTop = std::max(
		request.collapsedDateTop,
		request.textTop + textHeight + gap);
	const auto bottom = request.minimumHeight
		- request.collapsedDateTop
		- request.dateHeight;
	const auto height = std::max(
		request.minimumHeight,
		dateTop + request.dateHeight + std::max(0, bottom));
	return {
		.lines = lines,
		.textHeight = textHeight,
		.dateTop = dateTop,
		.height = height,
	};
}

} // namespace Ui
