// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

#include "exd/exd_loading_glare.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_window.h"

namespace Exd {

class LoadingSkeleton final : public Ui::RpWidget {
public:
	enum class Shape { Text, Rows, Lyrics, Answer };

	LoadingSkeleton(QWidget *parent, Shape shape)
	: RpWidget(parent)
	, _shape(shape) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
	}

	static LoadingSkeleton *Add(
			not_null<Ui::VerticalLayout*> parent,
			Shape shape,
			int rows) {
		const auto result = parent->add(object_ptr<LoadingSkeleton>(parent, shape));
		result->setRows(rows);
		return result;
	}

	void setRows(int rows) {
		resize(width(), rows * step());
		setVisible(rows > 0);
	}

	void setColumn(int minSide, int maxWidth) {
		_minSide = minSide;
		_maxWidth = maxWidth;
		update();
	}

	void begin() {
		_reveal.stop();
		show();
		raise();
		update();
	}

	void finish() {
		if (isHidden() || _reveal.animating()) {
			return;
		}
		if (anim::Disabled() || !isVisible()) {
			hide();
			return;
		}
		_reveal.start([=] { update(); }, 0., 1., 380);
		_reveal.setFinishedCallback([=] { hide(); });
	}

private:
	[[nodiscard]] int step() const {
		return style::ConvertScale((_shape == Shape::Rows) ? 62
			: (_shape == Shape::Lyrics) ? 36
			: 24);
	}

	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		if (_shape == Shape::Rows) {
			PaintLoadingRows(p, rect());
			return;
		}
		p.setBrush(LoadingBrush(p, rect()));
		p.setPen(Qt::NoPen);
		if (layoutDirection() == Qt::RightToLeft) {
			p.translate(width(), 0);
			p.scale(-1., 1.);
		}
		const auto answer = (_shape == Shape::Answer);
		const auto gap = answer
			? std::max(_minSide, (width() - _maxWidth) / 2)
			: style::ConvertScale(12);
		const auto line = style::ConvertScale(9);
		const auto stride = step();
		const auto progress = _reveal.value(0.);
		const auto bar = [&](int left, int y, int length) {
			if (length > 0) {
				p.drawRoundedRect(left, y - line / 2, length, line, line / 2., line / 2.);
			}
		};
		for (auto y = 0; y + stride <= height(); y += stride) {
			const auto delay = .58 * y / height();
			p.setOpacity(std::clamp(1. - (progress - delay) / .42, 0., 1.));
			const auto center = y + stride / 2;
			const auto fraction = 48 + (y / stride * 17 + 23) % 45;
			const auto length = (width() - 2 * gap) * fraction / (answer ? 200 : 100);
			bar((_shape == Shape::Lyrics) ? (width() - length) / 2 : gap, center, length);
		}
	}

	const Shape _shape;
	int _minSide = 0;
	int _maxWidth = 0;
	Ui::Animations::Simple _reveal;
};

} // namespace Exd
