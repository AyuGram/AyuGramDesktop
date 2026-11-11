// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <QColor>
#include <array>
#include <cmath>

namespace Ayu::Ui {

class ColorUtils {
public:
	[[nodiscard]] static std::array<float, 3> RGBToHSL(int r, int g, int b);
	[[nodiscard]] static std::array<float, 3> ColorToHSL(QRgb color);

	[[nodiscard]] static QRgb HSLToRGB(float h, float s, float l);
	[[nodiscard]] static QRgb HSLToRGB(const std::array<float, 3> &hsl);

	[[nodiscard]] static double CalculateLuminance(QRgb color);
	[[nodiscard]] static double CalculateContrast(
		QRgb foreground,
		QRgb background);
	[[nodiscard]] static int CalculateMinimumAlpha(
		QRgb foreground,
		QRgb background,
		float minContrastRatio);
	[[nodiscard]] static QRgb CompositeColors(
		QRgb foreground,
		QRgb background);
	[[nodiscard]] static QRgb SetAlphaComponent(QRgb color, int alpha);

private:
	[[nodiscard]] static constexpr float Constrain(
			float value,
			float min,
			float max) {
		return value < min ? min : (value > max ? max : value);
	}

	[[nodiscard]] static constexpr int Constrain(int value, int min, int max) {
		return value < min ? min : (value > max ? max : value);
	}

	static void ColorToXYZ(QRgb color, double *outXyz);
	[[nodiscard]] static int CompositeAlpha(
		int foregroundAlpha,
		int backgroundAlpha);
	[[nodiscard]] static int CompositeComponent(
		int fgC,
		int fgA,
		int bgC,
		int bgA,
		int a);

};

} // namespace Ayu::Ui
