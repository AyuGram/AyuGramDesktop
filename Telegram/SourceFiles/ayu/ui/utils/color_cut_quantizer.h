// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/ui/utils/palette.h"

#include <functional>
#include <queue>
#include <vector>

namespace Ayu::Ui {

class ColorCutQuantizer {
public:
	using Filter = std::function<bool(QRgb, const std::array<float, 3> &)>;

	ColorCutQuantizer(
		const std::vector<int> &pixels,
		int maxColors,
		const std::vector<Filter*> &filters);

	[[nodiscard]] std::vector<Swatch> quantizedColors() const;

private:
	class Vbox {
	public:
		Vbox(int lowerIndex, int upperIndex, ColorCutQuantizer *quantizer);

		[[nodiscard]] int volume() const;
		[[nodiscard]] bool canSplit() const;
		[[nodiscard]] int colorCount() const;

		void fitBox();
		Vbox splitBox();
		[[nodiscard]] Swatch averageColor() const;

	private:
		[[nodiscard]] int longestColorDimension() const;
		[[nodiscard]] int findSplitPoint();

		int _lowerIndex = 0;
		int _upperIndex = 0;
		int _population = 0;
		int _minRed = 0;
		int _maxRed = 0;
		int _minGreen = 0;
		int _maxGreen = 0;
		int _minBlue = 0;
		int _maxBlue = 0;
		ColorCutQuantizer *_quantizer = nullptr;

	};

	using VboxComparator = std::function<bool(const Vbox &, const Vbox &)>;
	using VboxQueue = std::priority_queue<
		Vbox,
		std::vector<Vbox>,
		VboxComparator>;

	static constexpr auto kComponentRed = -3;
	static constexpr auto kComponentGreen = -2;
	static constexpr auto kComponentBlue = -1;
	static constexpr auto kQuantizeWordWidth = 5;
	static constexpr auto kQuantizeWordMask = (1 << kQuantizeWordWidth) - 1;

	std::vector<Swatch> quantizePixels(int maxColors);
	void splitBoxes(VboxQueue &queue, int maxSize);
	std::vector<Swatch> generateAverageColors(const std::vector<Vbox> &vboxes);

	[[nodiscard]] bool shouldIgnoreColor(int color565) const;
	[[nodiscard]] bool shouldIgnoreColor(const Swatch &swatch) const;
	[[nodiscard]] bool shouldIgnoreColor(
		QRgb rgb,
		const std::array<float, 3> &hsl) const;

	[[nodiscard]] static int QuantizeFromRgb888(QRgb color);
	[[nodiscard]] static int ApproximateToRgb888(int r, int g, int b);
	[[nodiscard]] static int ApproximateToRgb888(int color);
	[[nodiscard]] static int QuantizedRed(int color);
	[[nodiscard]] static int QuantizedGreen(int color);
	[[nodiscard]] static int QuantizedBlue(int color);
	[[nodiscard]] static int ModifyWordWidth(
		int value,
		int currentWidth,
		int targetWidth);
	static void ModifySignificantOctet(
		std::vector<int> &colors,
		int dimension,
		int lower,
		int upper);

	std::vector<int> _colors;
	std::vector<int> _histogram;
	std::vector<Swatch> _quantizedColors;
	std::vector<Filter*> _filters;
	mutable std::array<float, 3> _tempHsl = {};

	friend class Vbox;

};

} // namespace Ayu::Ui
