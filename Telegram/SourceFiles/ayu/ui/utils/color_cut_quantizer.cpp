// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
//
// Code is based on https://github.com/androidx/androidx/blob/androidx-main/palette/palette/src/main/java/androidx/palette/graphics/ColorCutQuantizer.java
#include "ayu/ui/utils/color_cut_quantizer.h"

#include "ayu/ui/utils/color_utils.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Ayu::Ui {

ColorCutQuantizer::ColorCutQuantizer(
	const std::vector<int> &pixels,
	int maxColors,
	const std::vector<Filter*> &filters)
: _histogram(1 << (kQuantizeWordWidth * 3), 0)
, _filters(filters) {
	for (const auto pixel : pixels) {
		++_histogram[QuantizeFromRgb888(pixel)];
	}

	auto distinctColorCount = 0;
	for (auto color = 0; color < int(_histogram.size()); ++color) {
		if (_histogram[color] > 0 && shouldIgnoreColor(color)) {
			_histogram[color] = 0;
		}
		if (_histogram[color] > 0) {
			++distinctColorCount;
		}
	}

	_colors.reserve(distinctColorCount);
	for (auto color = 0; color < int(_histogram.size()); ++color) {
		if (_histogram[color] > 0) {
			_colors.push_back(color);
		}
	}

	if (distinctColorCount <= maxColors) {
		_quantizedColors.reserve(_colors.size());
		for (const auto color : _colors) {
			_quantizedColors.emplace_back(
				ApproximateToRgb888(color),
				_histogram[color]);
		}
	} else {
		_quantizedColors = quantizePixels(maxColors);
	}
}

std::vector<Swatch> ColorCutQuantizer::quantizedColors() const {
	return _quantizedColors;
}

std::vector<Swatch> ColorCutQuantizer::quantizePixels(int maxColors) {
	const auto comparator = VboxComparator([](
			const Vbox &lhs,
			const Vbox &rhs) {
		return lhs.volume() < rhs.volume();
	});
	auto pq = VboxQueue(comparator);

	pq.emplace(0, int(_colors.size()) - 1, this);

	splitBoxes(pq, maxColors);

	auto vboxes = std::vector<Vbox>();
	while (!pq.empty()) {
		vboxes.push_back(pq.top());
		pq.pop();
	}

	return generateAverageColors(vboxes);
}

void ColorCutQuantizer::splitBoxes(VboxQueue &queue, int maxSize) {
	while (int(queue.size()) < maxSize) {
		if (queue.empty()) {
			return;
		}

		auto vbox = queue.top();
		queue.pop();

		if (!vbox.canSplit()) {
			return;
		}
		queue.push(vbox.splitBox());
		queue.push(vbox);
	}
}

std::vector<Swatch> ColorCutQuantizer::generateAverageColors(
		const std::vector<Vbox> &vboxes) {
	auto colors = std::vector<Swatch>();
	colors.reserve(vboxes.size());

	for (const auto &vbox : vboxes) {
		auto swatch = vbox.averageColor();
		if (!shouldIgnoreColor(swatch)) {
			colors.push_back(swatch);
		}
	}

	return colors;
}

bool ColorCutQuantizer::shouldIgnoreColor(int color565) const {
	const auto rgb = ApproximateToRgb888(color565);
	_tempHsl = ColorUtils::ColorToHSL(rgb);
	return shouldIgnoreColor(rgb, _tempHsl);
}

bool ColorCutQuantizer::shouldIgnoreColor(const Swatch &swatch) const {
	return shouldIgnoreColor(swatch.rgb(), swatch.hsl());
}

bool ColorCutQuantizer::shouldIgnoreColor(
		QRgb rgb,
		const std::array<float, 3> &hsl) const {
	for (const auto filter : _filters) {
		if (!(*filter)(rgb, hsl)) {
			return true;
		}
	}
	return false;
}

int ColorCutQuantizer::QuantizeFromRgb888(QRgb color) {
	const auto r = ModifyWordWidth(qRed(color), 8, kQuantizeWordWidth);
	const auto g = ModifyWordWidth(qGreen(color), 8, kQuantizeWordWidth);
	const auto b = ModifyWordWidth(qBlue(color), 8, kQuantizeWordWidth);
	return (r << (kQuantizeWordWidth + kQuantizeWordWidth))
		| (g << kQuantizeWordWidth)
		| b;
}

int ColorCutQuantizer::ApproximateToRgb888(int r, int g, int b) {
	return qRgb(
		ModifyWordWidth(r, kQuantizeWordWidth, 8),
		ModifyWordWidth(g, kQuantizeWordWidth, 8),
		ModifyWordWidth(b, kQuantizeWordWidth, 8));
}

int ColorCutQuantizer::ApproximateToRgb888(int color) {
	return ApproximateToRgb888(
		QuantizedRed(color),
		QuantizedGreen(color),
		QuantizedBlue(color));
}

int ColorCutQuantizer::QuantizedRed(int color) {
	return (color >> (kQuantizeWordWidth + kQuantizeWordWidth))
		& kQuantizeWordMask;
}

int ColorCutQuantizer::QuantizedGreen(int color) {
	return (color >> kQuantizeWordWidth) & kQuantizeWordMask;
}

int ColorCutQuantizer::QuantizedBlue(int color) {
	return color & kQuantizeWordMask;
}

int ColorCutQuantizer::ModifyWordWidth(
		int value,
		int currentWidth,
		int targetWidth) {
	const auto newValue = (targetWidth > currentWidth)
		? (value << (targetWidth - currentWidth))
		: (value >> (currentWidth - targetWidth));
	return newValue & ((1 << targetWidth) - 1);
}

void ColorCutQuantizer::ModifySignificantOctet(
		std::vector<int> &colors,
		int dimension,
		int lower,
		int upper) {
	switch (dimension) {
	case kComponentGreen:
		for (auto i = lower; i <= upper; ++i) {
			const auto color = colors[i];
			colors[i] = (QuantizedGreen(color)
					<< (kQuantizeWordWidth + kQuantizeWordWidth))
				| (QuantizedRed(color) << kQuantizeWordWidth)
				| QuantizedBlue(color);
		}
		break;
	case kComponentBlue:
		for (auto i = lower; i <= upper; ++i) {
			const auto color = colors[i];
			colors[i] = (QuantizedBlue(color)
					<< (kQuantizeWordWidth + kQuantizeWordWidth))
				| (QuantizedGreen(color) << kQuantizeWordWidth)
				| QuantizedRed(color);
		}
		break;
	default:
		break;
	}
}

ColorCutQuantizer::Vbox::Vbox(
	int lowerIndex,
	int upperIndex,
	ColorCutQuantizer *quantizer)
: _lowerIndex(lowerIndex)
, _upperIndex(upperIndex)
, _quantizer(quantizer) {
	fitBox();
}

int ColorCutQuantizer::Vbox::volume() const {
	return (_maxRed - _minRed + 1)
		* (_maxGreen - _minGreen + 1)
		* (_maxBlue - _minBlue + 1);
}

bool ColorCutQuantizer::Vbox::canSplit() const {
	return colorCount() > 1;
}

int ColorCutQuantizer::Vbox::colorCount() const {
	return 1 + _upperIndex - _lowerIndex;
}

void ColorCutQuantizer::Vbox::fitBox() {
	const auto &colors = _quantizer->_colors;
	const auto &hist = _quantizer->_histogram;

	auto minRed = std::numeric_limits<int>::max();
	auto minGreen = std::numeric_limits<int>::max();
	auto minBlue = std::numeric_limits<int>::max();
	auto maxRed = std::numeric_limits<int>::min();
	auto maxGreen = std::numeric_limits<int>::min();
	auto maxBlue = std::numeric_limits<int>::min();
	auto count = 0;

	for (auto i = _lowerIndex; i <= _upperIndex; ++i) {
		const auto color = colors[i];
		count += hist[color];

		const auto r = QuantizedRed(color);
		const auto g = QuantizedGreen(color);
		const auto b = QuantizedBlue(color);

		maxRed = std::max(maxRed, r);
		minRed = std::min(minRed, r);
		maxGreen = std::max(maxGreen, g);
		minGreen = std::min(minGreen, g);
		maxBlue = std::max(maxBlue, b);
		minBlue = std::min(minBlue, b);
	}

	_minRed = minRed;
	_maxRed = maxRed;
	_minGreen = minGreen;
	_maxGreen = maxGreen;
	_minBlue = minBlue;
	_maxBlue = maxBlue;
	_population = count;
}

ColorCutQuantizer::Vbox ColorCutQuantizer::Vbox::splitBox() {
	Expects(canSplit());

	const auto splitPoint = findSplitPoint();
	auto newBox = Vbox(splitPoint + 1, _upperIndex, _quantizer);

	_upperIndex = splitPoint;
	fitBox();

	return newBox;
}

int ColorCutQuantizer::Vbox::longestColorDimension() const {
	const auto redLength = _maxRed - _minRed;
	const auto greenLength = _maxGreen - _minGreen;
	const auto blueLength = _maxBlue - _minBlue;

	if (redLength >= greenLength && redLength >= blueLength) {
		return kComponentRed;
	} else if (greenLength >= redLength && greenLength >= blueLength) {
		return kComponentGreen;
	}
	return kComponentBlue;
}

int ColorCutQuantizer::Vbox::findSplitPoint() {
	const auto longestDimension = longestColorDimension();
	auto &colors = _quantizer->_colors;
	const auto &hist = _quantizer->_histogram;

	ModifySignificantOctet(
		colors,
		longestDimension,
		_lowerIndex,
		_upperIndex);
	std::sort(
		colors.begin() + _lowerIndex,
		colors.begin() + _upperIndex + 1);
	ModifySignificantOctet(
		colors,
		longestDimension,
		_lowerIndex,
		_upperIndex);

	const auto midPoint = _population / 2;
	auto count = 0;
	for (auto i = _lowerIndex; i <= _upperIndex; ++i) {
		count += hist[colors[i]];
		if (count >= midPoint) {
			return std::min(_upperIndex - 1, i);
		}
	}

	return _lowerIndex;
}

Swatch ColorCutQuantizer::Vbox::averageColor() const {
	const auto &colors = _quantizer->_colors;
	const auto &hist = _quantizer->_histogram;

	auto redSum = 0;
	auto greenSum = 0;
	auto blueSum = 0;
	auto totalPopulation = 0;

	for (auto i = _lowerIndex; i <= _upperIndex; ++i) {
		const auto color = colors[i];
		const auto colorPopulation = hist[color];

		totalPopulation += colorPopulation;
		redSum += colorPopulation * QuantizedRed(color);
		greenSum += colorPopulation * QuantizedGreen(color);
		blueSum += colorPopulation * QuantizedBlue(color);
	}

	const auto mean = [&](int sum) {
		return int(std::round(sum / float(totalPopulation)));
	};
	return Swatch(
		ApproximateToRgb888(mean(redSum), mean(greenSum), mean(blueSum)),
		totalPopulation);
}

} // namespace Ayu::Ui
