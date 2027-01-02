// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_views.h"
#include "exd/exd_view_kit.h"
#include "ffmpeg/ffmpeg_frame_generator.h"
#include "lottie/lottie_frame_generator.h"
#include "ui/effects/frame_generator.h"

#include "exd/exd_compat.h"

#include "ui/image/image_prepare.h"
#include "ui/effects/animation_value.h"
#include "core/application.h"
#include "exd/exd_plugins.h"
#include "ui/layers/generic_box.h"
#include "ui/rp_widget.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "mainwindow.h"
#include "ui/ui_utility.h"
#include "ui/style/style_core_palette.h"
#include "styles/style_boxes.h"
#include "styles/palette.h"
#include "styles/style_layers.h"
#include "styles/style_window.h"

#include <QtCore/QFile>
#include <QtGui/QPainterPath>
#include <QtWidgets/QScrollBar>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QMouseEvent>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QSlider>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QVBoxLayout>

#include <QGraphicsEffect>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QVariantAnimation>

namespace Exd::Views {
namespace {

[[nodiscard]] QPoint Translation(QWidget *widget) {
	return QPoint(
		int(widget->property("exdTx").toDouble()),
		int(widget->property("exdTy").toDouble()));
}

class FrameBoxLayout final : public QVBoxLayout {
public:
	using QVBoxLayout::QVBoxLayout;

	QSize sizeHint() const override {
		return accumulate(false);
	}
	QSize minimumSize() const override {
		return accumulate(true);
	}
	void setGeometry(const QRect &rect) override {
		QLayout::setGeometry(rect);
		const auto area = contentsRect();
		for (auto i = 0; i != count(); ++i) {
			const auto item = itemAt(i);
			if (!item || item->isEmpty()) {
				continue;
			}
			const auto align = item->alignment();
			const auto hint = item->sizeHint();
			const auto min = item->minimumSize();
			const auto max = item->maximumSize();
			const auto dirs = item->expandingDirections();
			auto w = ((dirs & Qt::Horizontal)
				&& !(align & Qt::AlignHorizontal_Mask))
				? area.width()
				: std::min(area.width(), hint.width());
			auto h = ((dirs & Qt::Vertical)
				&& !(align & Qt::AlignVertical_Mask))
				? area.height()
				: std::min(area.height(), hint.height());
			w = std::clamp(w, min.width(), std::max(min.width(), max.width()));
			h = std::clamp(h, min.height(), std::max(min.height(), max.height()));
			auto x = area.x();
			if (align & Qt::AlignRight) {
				x = area.x() + area.width() - w;
			} else if (align & Qt::AlignHCenter) {
				x = area.x() + (area.width() - w) / 2;
			}
			auto y = area.y();
			if (align & Qt::AlignBottom) {
				y = area.y() + area.height() - h;
			} else if (align & Qt::AlignVCenter) {
				y = area.y() + (area.height() - h) / 2;
			}
			auto target = QRect(x, y, w, h);
			if (const auto widget = item->widget()) {
				target.translate(Translation(widget));
			}
			item->setGeometry(target);
		}
	}

private:
	[[nodiscard]] QSize accumulate(bool minimum) const {
		auto result = QSize();
		for (auto i = 0; i != count(); ++i) {
			const auto item = itemAt(i);
			if (!item || item->isEmpty()) {
				continue;
			}
			result = result.expandedTo(minimum
				? item->minimumSize()
				: item->sizeHint());
		}
		const auto margins = contentsMargins();
		return result + QSize(
			margins.left() + margins.right(),
			margins.top() + margins.bottom());
	}

};

void SetTranslation(
		QWidget *widget,
		std::optional<double> tx,
		std::optional<double> ty,
		int duration,
		QAnimationGroup *group) {
	if (const auto holder = widget->parentWidget()
		; holder && holder->property("exdHolder").toBool()) {
		widget = holder;
	}
	const auto old = Translation(widget);
	if (tx) {
		widget->setProperty("exdTx", *tx);
	}
	if (ty) {
		widget->setProperty("exdTy", *ty);
	}
	const auto target = widget->pos() - old + Translation(widget);
	if (!group || duration <= 0) {
		widget->move(target);
		return;
	}
	auto shift = new QPropertyAnimation(widget, "pos", group);
	shift->setDuration(duration);
	shift->setStartValue(widget->pos());
	shift->setEndValue(target);
	shift->setEasingCurve(QEasingCurve(QEasingCurve::OutQuad));
	group->addAnimation(shift);
}

void RemeasureAll();

class SheetHolder : public Ui::RpWidget {
public:
	using Ui::RpWidget::RpWidget;

	void setContent(not_null<QWidget*> widget) {
		content = widget;
		setProperty("exdSheet", true);
		widget->setParent(this);
		widget->show();
	}

	void remeasure() {
		resizeToWidth(widthNoMargins());
	}

	[[nodiscard]] int naturalWidth(int maxWidth = 0) const {
		if (!content) {
			return 0;
		}
		const auto hint = content->sizeHint().width();
		if (maxWidth <= 0 || !content->hasHeightForWidth()) {
			return hint;
		}
		const auto target = content->heightForWidth(maxWidth);
		auto low = std::clamp(hint, 1, maxWidth);
		if (content->heightForWidth(low) <= target) {
			return low;
		}
		auto high = maxWidth;
		while (low + 1 < high) {
			const auto middle = (low + high) / 2;
			if (content->heightForWidth(middle) <= target) {
				high = middle;
			} else {
				low = middle;
			}
		}
		return high;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		if (!content) {
			return heightNoMargins();
		}
		const auto height = content->hasHeightForWidth()
			? int(content->heightForWidth(newWidth))
			: content->sizeHint().height();
		content->resize(newWidth, std::max(height, 0));
		LOG(("PluginViews: sheet size %1x%2").arg(newWidth).arg(content->height()));
		return content->height();
	}

private:
	QPointer<QWidget> content;

};

struct SheetEntry {
	QPointer<QWidget> root;
	QPointer<SheetHolder> holder;
	Fn<void()> close;
};

std::map<int64, SheetEntry> Sheets;

struct OverlayEntry {
	QPointer<Ui::RpWidget> frame;
	QPointer<SheetHolder> holder;
	int x = 0;
	int y = 0;
	int width = -2;
	int height = -2;
	int gravity = 0;
};

std::map<int64, OverlayEntry> Overlays;
std::map<int64, QPointer<QWidget>> Widgets;
QMutex CanvasMutex;
std::map<int64, QImage> Canvases;
QMutex MetricsMutex;
double DpScale = 0.;
int WidthPx = 0;
int HeightPx = 0;

[[nodiscard]] Window::SessionController *ActiveController() {
	if (const auto window = Core::App().activePrimaryWindow()) {
		return window->sessionController();
	}
	return nullptr;
}

class TextLabel : public QLabel {
public:
	using QLabel::QLabel;

	void setSource(const QString &text) {
		_source = text;
		refresh();
	}
	void refresh() {
		const auto caps = property("exdCaps").toBool()
			? _source.toUpper()
			: _source;
		const auto mode = property("exdEllipsize").toInt();
		if (!mode || wordWrap()) {
			QLabel::setText(caps);
			return;
		}
		const auto available = contentsRect().width();
		QLabel::setText((available > 0)
			? fontMetrics().elidedText(
				caps,
				(mode == 1)
					? Qt::ElideLeft
					: (mode == 2)
					? Qt::ElideMiddle
					: Qt::ElideRight,
				available)
			: caps);
	}
	QSize sizeHint() const override {
		if (!property("exdEllipsize").toInt() || wordWrap()) {
			return QLabel::sizeHint();
		}
		const auto margins = contentsMargins();
		return QSize(
			fontMetrics().horizontalAdvance(_source)
				+ margins.left()
				+ margins.right(),
			QLabel::sizeHint().height());
	}
	QSize minimumSizeHint() const override {
		return (!property("exdEllipsize").toInt() || wordWrap())
			? QLabel::minimumSizeHint()
			: QSize(0, QLabel::minimumSizeHint().height());
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		QLabel::resizeEvent(event);
		if (property("exdEllipsize").toInt()) {
			refresh();
		}
	}

private:
	QString _source;

};

[[nodiscard]] std::unique_ptr<Ui::FrameGenerator> MakeFrames(
		const QString &path) {
	if (path.endsWith(u".tgs"_q, Qt::CaseInsensitive)
		|| path.endsWith(u".json"_q, Qt::CaseInsensitive)) {
		auto file = QFile(path);
		return file.open(QIODevice::ReadOnly)
			? std::make_unique<Lottie::FrameGenerator>(file.readAll())
			: nullptr;
	}
	return std::make_unique<FFmpeg::FrameGenerator>(path);
}

class ImageLabel : public QLabel {
public:
	using QLabel::QLabel;

	void setSource(const QPixmap &pixmap) {
		_source = pixmap;
		updateGeometry();
		update();
	}
	void setMode(const QString &mode) {
		_mode = mode;
		update();
	}
	void setTint(std::optional<QColor> color) {
		_tint = color;
		update();
	}
	void setRadii(const QJsonArray &radii) {
		_radii.clear();
		for (const auto &value : radii) {
			_radii.push_back(value.toDouble());
		}
		update();
	}
	void setAnimation(const QJsonObject &data) {
		_timer.stop();
		_generator = nullptr;
		_storage = QImage();
		_path = data.value(u"path"_q).toString();
		_loop = data.value(u"loop"_q).toBool();
		_index = 0;
		if (_path.isEmpty()) {
			return;
		}
		_generator = MakeFrames(_path);
		_timer.setSingleShot(true);
		_timer.disconnect();
		connect(&_timer, &QTimer::timeout, this, [=] { nextFrame(); });
		nextFrame();
		if (!data.value(u"play"_q).toBool()) {
			_timer.stop();
		}
	}
	void playAnimation(bool play) {
		if (!_generator) {
			return;
		} else if (!play) {
			_timer.stop();
		} else if (!_timer.isActive()) {
			nextFrame();
		}
	}
	void showFrame(int index) {
		if (!_generator || index < 0) {
			return;
		}
		if (index < _index) {
			_generator->jumpToStart();
			_index = 0;
		}
		while (_index <= index && renderFrame()) {
		}
		_timer.stop();
	}
	QSize sizeHint() const override {
		const auto margins = contentsMargins();
		return _source.size() + QSize(
			margins.left() + margins.right(),
			margins.top() + margins.bottom());
	}
	QSize minimumSizeHint() const override {
		return QSize();
	}

protected:
	void paintEvent(QPaintEvent *event) override {
		QLabel::paintEvent(event);
		const auto area = contentsRect();
		if (_source.isNull() || area.isEmpty()) {
			return;
		}
		auto size = QSizeF(_source.size());
		if (_mode == u"FIT_XY"_q) {
			size = area.size();
		} else if (_mode == u"CENTER_CROP"_q) {
			size.scale(area.size(), Qt::KeepAspectRatioByExpanding);
		} else if (_mode == u"CENTER_INSIDE"_q) {
			if (size.width() > area.width()
				|| size.height() > area.height()) {
				size.scale(area.size(), Qt::KeepAspectRatio);
			}
		} else if (_mode != u"CENTER"_q && _mode != u"MATRIX"_q) {
			size.scale(area.size(), Qt::KeepAspectRatio);
		}
		auto target = QRectF(QPointF(), size);
		target.moveCenter(QRectF(area).center());
		if (_mode == u"MATRIX"_q) {
			target.moveTopLeft(area.topLeft());
		}
		auto pixmap = _source;
		if (_tint) {
			QPainter q(&pixmap);
			q.setCompositionMode(QPainter::CompositionMode_SourceIn);
			q.fillRect(pixmap.rect(), *_tint);
		}
		QPainter p(this);
		p.setClipRect(area);
		if (!_radii.empty()) {
			const auto outer = QRectF(area);
			const auto radius = [&](int index) {
				return std::min(
					_radii[index % _radii.size()],
					std::min(outer.width(), outer.height()) / 2.);
			};
			auto path = QPainterPath();
			path.moveTo(outer.left() + radius(0), outer.top());
			path.lineTo(outer.right() - radius(1), outer.top());
			path.quadTo(outer.topRight(), QPointF(
				outer.right(),
				outer.top() + radius(1)));
			path.lineTo(outer.right(), outer.bottom() - radius(2));
			path.quadTo(outer.bottomRight(), QPointF(
				outer.right() - radius(2),
				outer.bottom()));
			path.lineTo(outer.left() + radius(3), outer.bottom());
			path.quadTo(outer.bottomLeft(), QPointF(
				outer.left(),
				outer.bottom() - radius(3)));
			path.lineTo(outer.left(), outer.top() + radius(0));
			path.quadTo(outer.topLeft(), QPointF(
				outer.left() + radius(0),
				outer.top()));
			p.setRenderHint(QPainter::Antialiasing);
			p.setClipPath(path, Qt::IntersectClip);
		}
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		p.drawPixmap(target, pixmap, QRectF(pixmap.rect()));
	}

private:
	bool renderFrame() {
		const auto ratio = devicePixelRatioF();
		auto box = contentsRect().size();
		if (box.width() < 8 || box.height() < 8) {
			box = QSize(96, 96);
		}
		const auto frame = _generator->renderNext(
			std::move(_storage),
			box * ratio,
			Qt::KeepAspectRatio);
		if (frame.image.isNull()) {
			return false;
		}
		++_index;
		_delay = int(std::clamp(frame.duration, crl::time(10), crl::time(1000)));
		_last = frame.last;
		_source = QPixmap::fromImage(frame.image);
		_source.setDevicePixelRatio(1.);
		_storage = frame.image;
		update();
		return true;
	}
	void nextFrame() {
		if (!renderFrame()) {
			return;
		} else if (_last) {
			if (!_loop) {
				return;
			}
			_generator->jumpToStart();
			_index = 0;
		}
		_timer.start(_delay);
	}

	std::unique_ptr<Ui::FrameGenerator> _generator;
	std::vector<double> _radii;
	QTimer _timer;
	QImage _storage;
	QString _path;
	int _index = 0;
	int _delay = 0;
	bool _loop = false;
	bool _last = false;
	QPixmap _source;
	QString _mode;
	std::optional<QColor> _tint;

};

// Effects

class ViewEffect final : public QGraphicsEffect {
public:
	explicit ViewEffect(QObject *parent) : QGraphicsEffect(parent) {
	}

	double alpha = 1.;
	double scaleX = 1.;
	double scaleY = 1.;
	double rotation = 0.;
	double blur = 0.;
	double shadow = 0.;

	void changed() {
		updateBoundingRect();
		update();
	}
	[[nodiscard]] double *field(const QString &name) {
		return (name == u"alpha"_q)
			? &alpha
			: (name == u"scale_x"_q)
			? &scaleX
			: (name == u"scale_y"_q)
			? &scaleY
			: (name == u"rotation"_q)
			? &rotation
			: (name == u"blur"_q)
			? &blur
			: (name == u"shadow"_q)
			? &shadow
			: nullptr;
	}
	QRectF boundingRectFor(const QRectF &rect) const override {
		const auto extend = shadow * 2.;
		return rect.united(transform(rect).mapRect(rect)).adjusted(
			-extend,
			-extend,
			extend,
			extend * 1.5);
	}

protected:
	void draw(QPainter *p) override {
		if (alpha <= 0. || !p || !p->isActive()) {
			return;
		}
		auto offset = QPoint();
		auto pixmap = sourcePixmap(
			Qt::LogicalCoordinates,
			&offset,
			QGraphicsEffect::NoPad);
		if (pixmap.isNull() || !p->isActive()) {
			return;
		}
		const auto plain = (scaleX == 1.)
			&& (scaleY == 1.)
			&& (rotation == 0.)
			&& (blur <= 0.)
			&& (shadow <= 0.);
		if (plain && alpha >= 1.) {
			p->drawPixmap(offset, pixmap);
			return;
		}
		const auto ratio = pixmap.devicePixelRatio();
		if (blur > 0.) {
			auto image = Images::BlurLargeImage(
				pixmap.toImage(),
				std::clamp(int(blur * ratio), 1, 64));
			image.setDevicePixelRatio(ratio);
			pixmap = QPixmap::fromImage(std::move(image));
		}
		const auto size = QSizeF(pixmap.size()) / ratio;
		const auto source = QRectF(QPointF(offset), size);
		const auto matrix = plain
			? QTransform()
			: transform(sourceBoundingRect());
		const auto extend = shadow * 2.;
		const auto outer = matrix.mapRect(source).adjusted(
			-extend,
			-extend,
			extend,
			extend * 1.5).toAlignedRect();
		if (outer.isEmpty()
			|| outer.width() > 8192
			|| outer.height() > 8192) {
			return;
		}
		auto canvas = QImage(
			outer.size() * ratio,
			QImage::Format_ARGB32_Premultiplied);
		canvas.setDevicePixelRatio(ratio);
		canvas.fill(Qt::transparent);
		{
			auto q = QPainter(&canvas);
			q.setRenderHint(QPainter::SmoothPixmapTransform);
			q.setRenderHint(QPainter::Antialiasing);
			q.translate(-outer.topLeft());
			q.setTransform(matrix, true);
			q.setOpacity(std::min(alpha, 1.));
			if (shadow > 0.) {
				const auto pad = int(std::ceil(extend));
				auto image = QImage(
					(size.toSize() + QSize(pad, pad) * 2) * ratio,
					QImage::Format_ARGB32_Premultiplied);
				image.setDevicePixelRatio(ratio);
				image.fill(Qt::transparent);
				{
					auto r = QPainter(&image);
					r.drawPixmap(pad, pad, pixmap);
					r.setCompositionMode(QPainter::CompositionMode_SourceIn);
					r.fillRect(
						QRect(QPoint(), size.toSize() + QSize(pad, pad) * 2),
						QColor(0, 0, 0, 72));
				}
				image = Images::BlurLargeImage(
					std::move(image),
					std::clamp(int(shadow * ratio), 1, 32));
				image.setDevicePixelRatio(ratio);
				q.drawImage(
					QPointF(offset) + QPointF(-pad, -pad + shadow / 2.),
					image);
			}
			q.drawPixmap(offset, pixmap);
		}
		p->drawImage(outer.topLeft(), canvas);
	}

private:
	[[nodiscard]] QTransform transform(const QRectF &rect) const {
		const auto center = rect.center();
		auto result = QTransform();
		result.translate(center.x(), center.y());
		result.rotate(rotation);
		result.scale(scaleX, scaleY);
		result.translate(-center.x(), -center.y());
		return result;
	}

};

[[nodiscard]] ViewEffect *EffectFor(QWidget *widget) {
	if (const auto now = dynamic_cast<ViewEffect*>(widget->graphicsEffect())) {
		return now;
	}
	const auto result = new ViewEffect(widget);
	widget->setGraphicsEffect(result);
	return result;
}

// Geometry

QMutex GeometryMutex;
std::map<int64, std::array<int, 6>> Geometries;

void RememberGeometry(int64 id, QWidget *widget) {
	const auto global = widget->mapTo(widget->window(), QPoint());
	QMutexLocker lock(&GeometryMutex);
	Geometries[id] = {
		widget->x(),
		widget->y(),
		widget->width(),
		widget->height(),
		global.x(),
		global.y(),
	};
}

// Events

class ViewFilter final : public QObject {
public:
	ViewFilter(QWidget *widget, int64 id) : QObject(widget), _id(id) {
		_hold.setSingleShot(true);
		_hold.setInterval(500);
		connect(&_hold, &QTimer::timeout, this, [=] {
			_held = fire(u"long_click"_q);
		});
		widget->installEventFilter(this);
	}

	bool click = false;
	bool hold = false;
	bool touch = false;
	bool focus = false;
	bool layout = false;
	bool keys = false;
	QPixmap canvas;
	std::array<QPixmap, 4> compound;

protected:
	bool eventFilter(QObject *object, QEvent *event) override {
		const auto widget = static_cast<QWidget*>(object);
		const auto type = event->type();
		switch (type) {
		case QEvent::Paint:
			if ((!canvas.isNull() || hasCompound()) && !_painting) {
				_painting = true;
				object->event(event);
				_painting = false;
				if (!canvas.isNull()) {
					QPainter(widget).drawPixmap(0, 0, canvas);
				}
				paintCompound(widget);
				return true;
			}
			break;
		case QEvent::Resize:
		case QEvent::Move:
		case QEvent::Show: {
			RememberGeometry(_id, widget);
			if (layout && !_layoutQueued) {
				_layoutQueued = true;
				crl::on_main(this, [=] {
					_layoutQueued = false;
					fire(u"layout"_q);
				});
			}
		} break;
		case QEvent::FocusIn:
		case QEvent::FocusOut:
			if (focus) {
				fire(u"focus"_q, {
					{ u"value"_q, type == QEvent::FocusIn },
				});
			}
			break;
		case QEvent::KeyPress:
			if (keys) {
				const auto key = static_cast<QKeyEvent*>(event)->key();
				if ((key == Qt::Key_Return || key == Qt::Key_Enter)
					&& fire(u"editor"_q)) {
					return true;
				}
			}
			break;
		case QEvent::MouseButtonPress: {
			const auto mouse = static_cast<QMouseEvent*>(event);
			if (mouse->button() != Qt::LeftButton || !active()) {
				break;
			}
			_held = false;
			_pressed = true;
			if (hold) {
				_hold.start();
			}
			const auto taken = touch && sendTouch(0, mouse);
			return taken || click || (hold && !ownClick(widget));
		}
		case QEvent::MouseMove: {
			const auto mouse = static_cast<QMouseEvent*>(event);
			if (_pressed && !widget->rect().contains(mouse->pos())) {
				_hold.stop();
			}
			if (_pressed && touch) {
				return sendTouch(2, mouse);
			}
		} break;
		case QEvent::MouseButtonRelease: {
			const auto mouse = static_cast<QMouseEvent*>(event);
			if (!_pressed) {
				break;
			}
			_pressed = false;
			_hold.stop();
			if (touch && sendTouch(1, mouse)) {
				return true;
			}
			if (click && !_held && widget->rect().contains(mouse->pos())) {
				Exd::Plugins::Call(u"view_click"_q, QJsonObject{
					{ u"id"_q, double(_id) },
				});
				return true;
			}
			return click || _held || (hold && !ownClick(widget));
		}
		default: break;
		}
		return false;
	}

private:
	[[nodiscard]] bool hasCompound() const {
		return ranges::any_of(compound, [](const QPixmap &image) {
			return !image.isNull();
		});
	}
	void paintCompound(QWidget *widget) {
		if (!hasCompound()) {
			return;
		}
		QPainter p(widget);
		const auto outer = widget->rect();
		const auto base = widget->property("exdPadding").value<QMargins>();
		for (auto i = 0; i != 4; ++i) {
			const auto &image = compound[i];
			if (image.isNull()) {
				continue;
			}
			const auto x = (i == 0)
				? base.left()
				: (i == 2)
				? (outer.width() - base.right() - image.width())
				: ((outer.width() - image.width()) / 2);
			const auto y = (i == 1)
				? base.top()
				: (i == 3)
				? (outer.height() - base.bottom() - image.height())
				: ((outer.height() - image.height()) / 2);
			p.drawPixmap(x, y, image);
		}
	}
	[[nodiscard]] bool active() const {
		return click || hold || touch;
	}
	[[nodiscard]] bool ownClick(QWidget *widget) const {
		return qobject_cast<QAbstractButton*>(widget)
			|| dynamic_cast<Kit::Field*>(widget);
	}
	bool fire(const QString &kind, QJsonObject data = {}) {
		data.insert(u"id"_q, double(_id));
		data.insert(u"kind"_q, kind);
		return Exd::Plugins::Call(u"view_event"_q, data).toBool();
	}
	bool sendTouch(int action, QMouseEvent *event) {
		const auto global = event->globalPosition();
		return fire(u"touch"_q, {
			{ u"action"_q, action },
			{ u"x"_q, event->position().x() },
			{ u"y"_q, event->position().y() },
			{ u"raw_x"_q, global.x() },
			{ u"raw_y"_q, global.y() },
		});
	}

	const int64 _id = 0;
	QTimer _hold;
	bool _pressed = false;
	bool _held = false;
	bool _layoutQueued = false;
	bool _painting = false;

};

[[nodiscard]] ViewFilter *FilterFor(QWidget *widget, int64 id) {
	const auto found = widget->findChildren<QObject*>(
		u"exdFilter"_q,
		Qt::FindDirectChildrenOnly);
	for (const auto object : found) {
		if (const auto filter = dynamic_cast<ViewFilter*>(object)) {
			return filter;
		}
	}
	const auto result = new ViewFilter(widget, id);
	result->setObjectName(u"exdFilter"_q);
	return result;
}

[[nodiscard]] QColor FromArgb(int64 value) {
	const auto argb = uint32(int32(value));
	return QColor(
		int((argb >> 16) & 0xFF),
		int((argb >> 8) & 0xFF),
		int(argb & 0xFF),
		int((argb >> 24) & 0xFF));
}

class PluginSeekBar final : public QSlider {
public:
	PluginSeekBar(QWidget *parent, const QJsonObject &node, bool material = false)
	: QSlider(Qt::Horizontal, parent)
	, _material(material) {
		setSingleStep(material ? 1 : 100);
		setPageStep(material ? 10 : 1000);
		setMinimumHeight(style::ConvertScale(28));
		setCursor(Qt::PointingHandCursor);
		applyStyle(node);
		_motion.setDuration(160);
		_motion.setEasingCurve(QEasingCurve::OutCubic);
		connect(&_motion, &QVariantAnimation::valueChanged, this, [=] {
			update();
		});
		connect(this, &QSlider::valueChanged, this, [=] { _motion.stop(); });
	}

	void applyStyle(const QJsonObject &data) {
		for (const auto &key : { u"inner_color"_q, u"outer_color"_q,
				u"buffered"_q, u"line_width"_q, u"separators"_q }) {
			if (data.contains(key)) {
				_style.insert(key, data.value(key));
			}
		}
		update();
	}

	void moveTo(int target, bool animated) {
		const auto from = visualValue();
		_motion.stop();
		setValue(target);
		if (animated && !anim::Disabled() && !isSliderDown() && from != value()) {
			_motion.setStartValue(from);
			_motion.setEndValue(double(value()));
			_motion.start();
		}
	}

private:
	double visualValue() const {
		return (_motion.state() == QAbstractAnimation::Running)
			? _motion.currentValue().toDouble()
			: double(value());
	}

	int inset() const {
		return std::min(width() / 2, style::ConvertScale(_material ? 2 : 10));
	}

	void paintMaterial(QPainter &p) {
		const auto range = std::max(1., maximum() - double(minimum()));
		const auto position = std::clamp(
			(visualValue() - minimum()) / range,
			0.,
			1.);
		const auto shown = isRightToLeft() ? (1. - position) : position;
		const auto handle = style::ConvertScale(isSliderDown() ? 2 : 4);
		const auto track = std::min(height(), style::ConvertScale(14));
		const auto gap = style::ConvertScale(5);
		const auto mid = inset() + shown * (width() - 2 * inset());
		const auto top = (height() - track) / 2.;
		const auto active = st::windowBgActive->c;
		const auto part = [&](double from, double till, QColor color) {
			if (till <= from) {
				return;
			}
			const auto radius = std::min(track, int(till - from)) / 2.;
			p.setBrush(color);
			p.drawRoundedRect(
				QRectF(from, top, till - from, track),
				radius,
				radius);
		};
		p.setPen(Qt::NoPen);
		part(0., mid - handle / 2. - gap, active);
		part(mid + handle / 2. + gap, width(), Kit::Tonal());
		p.setBrush(active);
		const auto tall = std::min(height(), style::ConvertScale(26));
		p.drawRoundedRect(
			QRectF(mid - handle / 2., (height() - tall) / 2., handle, tall),
			handle / 2.,
			handle / 2.);
	}

	void drag(QMouseEvent *event) {
		const auto span = std::max(1, width() - 2 * inset());
		const auto ratio = std::clamp((event->position().x() - inset()) / span, 0., 1.);
		setSliderPosition(qRound(minimum()
			+ (maximum() - double(minimum())) * (isRightToLeft() ? 1. - ratio : ratio)));
	}

	void mousePressEvent(QMouseEvent *event) override {
		if (event->button() != Qt::LeftButton) {
			event->ignore();
			return;
		}
		_motion.stop();
		const auto guard = QPointer<PluginSeekBar>(this);
		setSliderDown(true);
		if (guard) {
			drag(event);
		}
	}

	void mouseMoveEvent(QMouseEvent *event) override {
		if (isSliderDown()) {
			drag(event);
		}
	}

	void mouseReleaseEvent(QMouseEvent *event) override {
		if (event->button() == Qt::LeftButton && isSliderDown()) {
			const auto guard = QPointer<PluginSeekBar>(this);
			drag(event);
			if (guard) {
				setSliderDown(false);
			}
		}
	}

	void paintEvent(QPaintEvent*) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing);
		if (!isEnabled()) {
			p.setOpacity(.45);
		}
		if (_material) {
			paintMaterial(p);
			return;
		}
		const auto color = [&](QString key, QColor fallback) {
			return _style.contains(key)
				? FromArgb(int64(_style.value(key).toDouble()))
				: fallback;
		};
		const auto track = color(u"inner_color"_q, st::windowBgOver->c);
		const auto active = color(u"outer_color"_q, st::windowActiveTextFg->c);
		const auto span = width() - 2 * inset();
		const auto x = [&](double fraction) {
			return inset() + span * (isRightToLeft() ? 1. - fraction : fraction);
		};
		const auto y = height() / 2.;
		const auto line = style::ConvertScale(std::clamp(
			_style.value(u"line_width"_q).toInt(4), 1, 16));
		const auto draw = [&](double a, double b, QColor c) {
			p.setPen(QPen(c, line, Qt::SolidLine, Qt::RoundCap));
			p.drawLine(QPointF(x(a), y), QPointF(x(b), y));
		};
		draw(0., 1., track);
		const auto buffered = std::clamp(_style.value(u"buffered"_q).toDouble(), 0., 1.);
		if (buffered > 0.) {
			auto muted = active;
			muted.setAlphaF(active.alphaF() * .35);
			draw(0., buffered, muted);
		}
		const auto range = std::max(1., maximum() - double(minimum()));
		const auto position = std::clamp((visualValue() - minimum()) / range, 0., 1.);
		draw(std::max(0., -double(minimum()) / range), position, active);
		const auto count = std::clamp(_style.value(u"separators"_q).toInt(), 0, 1000);
		p.setPen(QPen(st::windowBg->c, style::ConvertScale(2)));
		for (auto i = 1; i < count - 1; ++i) {
			p.drawPoint(QPointF(x(i / double(count - 1)), y));
		}
		p.setPen(Qt::NoPen);
		p.setBrush(active);
		const auto radius = style::ConvertScale((isSliderDown() || hasFocus()) ? 9 : 7);
		p.drawEllipse(QPointF(x(position), y), radius, radius);
	}

	QVariantAnimation _motion;
	QJsonObject _style;
	const bool _material = false;
};

[[nodiscard]] int SheetWidth() {
	return std::clamp(
		WidthPx - int(st::boxPadding.left() + st::boxPadding.right()),
		360,
		840);
}

[[nodiscard]] Qt::Alignment AlignmentFromGravity(int gravity) {
	auto result = Qt::Alignment();
	switch (gravity & 0x7) {
	case 0x1: result |= Qt::AlignHCenter; break;
	case 0x3: result |= Qt::AlignLeft; break;
	case 0x5: result |= Qt::AlignRight; break;
	}
	switch (gravity & 0x70) {
	case 0x10: result |= Qt::AlignVCenter; break;
	case 0x30: result |= Qt::AlignTop; break;
	case 0x50: result |= Qt::AlignBottom; break;
	}
	if (!result) result = Qt::AlignLeft | Qt::AlignVCenter;
	return result;
}

void ApplySize(QWidget *widget, const QJsonObject &params) {
	const auto w = params.contains(u"w"_q) ? params.value(u"w"_q).toInt() : -2;
	const auto h = params.contains(u"h"_q) ? params.value(u"h"_q).toInt() : -2;
	if (w > 0) {
		widget->setFixedWidth(std::min(w, SheetWidth()));
	} else if (w == -1) {
		widget->setSizePolicy(QSizePolicy::Expanding, widget->sizePolicy().verticalPolicy());
	}
	if (h > 0) {
		widget->setFixedHeight(h);
	} else if (h == -1) {
		widget->setSizePolicy(widget->sizePolicy().horizontalPolicy(), QSizePolicy::Expanding);
	}
}

[[nodiscard]] QString ColorText(int64 value) {
	const auto color = FromArgb(value);
	return u"rgba(%1, %2, %3, %4)"_q
		.arg(color.red())
		.arg(color.green())
		.arg(color.blue())
		.arg(color.alpha());
}

[[nodiscard]] QString GradientText(const QJsonObject &data) {
	const auto colors = data.value(u"gradient"_q).toArray();
	const auto name = data.value(u"orientation"_q).toString();
	const auto point = (name == u"LEFT_RIGHT"_q)
		? QRect(0, 0, 1, 0)
		: (name == u"RIGHT_LEFT"_q)
		? QRect(1, 0, 0, 0)
		: (name == u"BOTTOM_TOP"_q)
		? QRect(0, 1, 0, 0)
		: (name == u"TL_BR"_q)
		? QRect(0, 0, 1, 1)
		: (name == u"BR_TL"_q)
		? QRect(1, 1, 0, 0)
		: (name == u"TR_BL"_q)
		? QRect(1, 0, 0, 1)
		: (name == u"BL_TR"_q)
		? QRect(0, 1, 1, 0)
		: QRect(0, 0, 0, 1);
	auto result = u"qlineargradient(x1:%1, y1:%2, x2:%3, y2:%4"_q
		.arg(point.x())
		.arg(point.y())
		.arg(point.width())
		.arg(point.height());
	for (auto i = 0; i != colors.size(); ++i) {
		result += u", stop:%1 %2"_q
			.arg((colors.size() > 1) ? (i / double(colors.size() - 1)) : 0.)
			.arg(ColorText(colors[i].toInteger()));
	}
	return result + ')';
}

void RefreshStyle(QWidget *widget) {
	if (widget->objectName().isEmpty()) {
		return;
	}
	const auto data = widget->property("exdBg").toJsonObject();
	const auto color = widget->property("exdColor");
	const auto button = qobject_cast<QPushButton*>(widget) != nullptr;
	auto parts = QStringList();
	if (button) {
		parts << u"border: none; padding: 8px 16px"_q;
	}
	const auto kind = data.value(u"kind"_q).toString();
	if (!data.value(u"gradient"_q).toArray().isEmpty()) {
		parts << u"background: "_q + GradientText(data);
	} else if (data.contains(u"color"_q)) {
		parts << u"background-color: "_q
			+ ColorText(data.value(u"color"_q).toInteger());
	} else if (button && kind.isEmpty()) {
		parts << u"background-color: %1; border-radius: 8px"_q.arg(
			st::activeButtonBg->c.name(QColor::HexArgb));
	}
	const auto radii = data.value(u"radii"_q).toArray();
	if (radii.size() == 4) {
		const auto names = {
			u"top-left"_q,
			u"top-right"_q,
			u"bottom-right"_q,
			u"bottom-left"_q,
		};
		auto i = 0;
		for (const auto &name : names) {
			parts << u"border-%1-radius: %2px"_q.arg(name).arg(
				int(radii[i++].toDouble()));
		}
	} else if (data.value(u"radius"_q).toDouble() > 0.) {
		parts << u"border-radius: %1px"_q.arg(
			int(data.value(u"radius"_q).toDouble()));
	}
	const auto stroke = data.value(u"stroke"_q).toArray();
	if (stroke.size() == 2) {
		parts << u"border: %1px solid %2"_q
			.arg(int(stroke[0].toDouble()))
			.arg(ColorText(stroke[1].toInteger()));
	}
	if (color.isValid()) {
		parts << u"color: "_q + ColorText(color.toLongLong());
	} else if (button) {
		parts << u"color: "_q + st::activeButtonFg->c.name(QColor::HexArgb);
	} else if (qobject_cast<QLabel*>(widget)
		|| qobject_cast<QAbstractButton*>(widget)) {
		parts << u"color: "_q + st::windowFg->c.name(QColor::HexArgb);
	}
	widget->setStyleSheet(u"#%1 { %2 }"_q.arg(
		widget->objectName(),
		parts.join(u"; "_q)));
	if (const auto field = dynamic_cast<Kit::Field*>(widget)) {
		field->refreshColors();
	}
}

void ApplyBackground(QWidget *widget, const QJsonObject &data) {
	widget->setProperty("exdBg", data);
	RefreshStyle(widget);
}

void ApplyFont(QWidget *widget, Fn<void(QFont&)> change) {
	auto font = widget->font();
	change(font);
	widget->setFont(font);
	if (const auto label = dynamic_cast<TextLabel*>(widget)) {
		label->refresh();
	}
}

[[nodiscard]] QPixmap CanvasPixmap(int64 id);

[[nodiscard]] bool ApplyProp(
		QWidget *widget,
		int64 id,
		const QString &name,
		const QJsonValue &value) {
	const auto label = dynamic_cast<TextLabel*>(widget);
	const auto image = dynamic_cast<ImageLabel*>(widget);
	const auto edit = dynamic_cast<Kit::Field*>(widget);
	if (name == u"alpha"_q
		|| name == u"scale_x"_q
		|| name == u"scale_y"_q
		|| name == u"rotation"_q
		|| name == u"blur"_q
		|| name == u"shadow"_q) {
		const auto effect = EffectFor(widget);
		*effect->field(name) = value.toDouble();
		effect->changed();
	} else if (name == u"translation_x"_q) {
		SetTranslation(widget, value.toDouble(), std::nullopt, 0, nullptr);
	} else if (name == u"translation_y"_q) {
		SetTranslation(widget, std::nullopt, value.toDouble(), 0, nullptr);
	} else if (name == u"clickable"_q) {
		if (!qobject_cast<QAbstractButton*>(widget)) {
			FilterFor(widget, id)->click = value.toBool();
			widget->setCursor(value.toBool()
				? Qt::PointingHandCursor
				: Qt::ArrowCursor);
		}
	} else if (name == u"long_clickable"_q) {
		FilterFor(widget, id)->hold = value.toBool();
	} else if (name == u"touchable"_q) {
		FilterFor(widget, id)->touch = value.toBool();
	} else if (name == u"focus_watch"_q) {
		FilterFor(widget, id)->focus = value.toBool();
	} else if (name == u"layout_watch"_q) {
		FilterFor(widget, id)->layout = value.toBool();
	} else if (name == u"canvas"_q) {
		const auto filter = FilterFor(widget, id);
		filter->canvas = CanvasPixmap(value.toInteger());
		widget->update();
	} else if (name == u"accent"_q || name == u"track"_q) {
		widget->setProperty(
			(name == u"accent"_q) ? "exdAccent" : "exdTrack",
			value.isDouble() ? QVariant(value.toInteger()) : QVariant());
		const auto pick = [&](const char *key, const style::color &fallback) {
			const auto set = widget->property(key);
			return set.isValid()
				? ColorText(set.toLongLong())
				: fallback->c.name(QColor::HexArgb);
		};
		const auto accent = pick("exdAccent", st::windowActiveTextFg);
		const auto track = pick("exdTrack", st::windowBgOver);
		if (qobject_cast<QProgressBar*>(widget)) {
			widget->setStyleSheet(u"QProgressBar { border: none;"
				" border-radius: 2px; background: %1; }"
				" QProgressBar::chunk { border-radius: 2px;"
				" background: %2; }"_q.arg(track, accent));
		} else if (qobject_cast<QCheckBox*>(widget)) {
			RefreshStyle(widget);
			widget->setStyleSheet(widget->styleSheet()
				+ u" QCheckBox::indicator { width: 16px; height: 16px;"
				" border-radius: 5px; border: 2px solid %1; }"
				" QCheckBox::indicator:checked { background: %2;"
				" border-color: %2; }"_q.arg(track, accent));
		} else if (qobject_cast<QSlider*>(widget)) {
			widget->setStyleSheet(u"QSlider::groove:horizontal {"
				" height: 4px; border-radius: 2px; background: %1; }"
				" QSlider::sub-page:horizontal { border-radius: 2px;"
				" background: %2; }"
				" QSlider::handle:horizontal { width: 14px; margin: -5px 0;"
				" border-radius: 7px; background: %2; }"_q.arg(track, accent));
		}
	} else if (name == u"compound"_q) {
		const auto list = value.toArray();
		const auto filter = FilterFor(widget, id);
		if (!widget->property("exdPadding").isValid()) {
			widget->setProperty(
				"exdPadding",
				QVariant::fromValue(widget->contentsMargins()));
		}
		for (auto i = 0; i != 4; ++i) {
			filter->compound[i] = CanvasPixmap(list[i].toInteger());
		}
		const auto gap = list[4].toInt();
		const auto extra = [&](int index, bool wide) {
			const auto &image = filter->compound[index];
			return image.isNull()
				? 0
				: ((wide ? image.width() : image.height()) + gap);
		};
		const auto base = widget->property("exdPadding").value<QMargins>();
		widget->setContentsMargins(base + QMargins(
			extra(0, true),
			extra(1, false),
			extra(2, true),
			extra(3, false)));
		widget->updateGeometry();
		widget->update();
	} else if (name == u"scroll_v"_q || name == u"scroll_h"_q) {
		if (const auto area = qobject_cast<QScrollArea*>(widget)) {
			const auto policy = value.toBool()
				? Qt::ScrollBarAsNeeded
				: Qt::ScrollBarAlwaysOff;
			if (name == u"scroll_v"_q) {
				area->setVerticalScrollBarPolicy(policy);
			} else {
				area->setHorizontalScrollBarPolicy(policy);
			}
		}
	} else if (name == u"link_color"_q || name == u"highlight_color"_q) {
		auto palette = widget->palette();
		palette.setColor(
			(name == u"link_color"_q) ? QPalette::Link : QPalette::Highlight,
			FromArgb(value.toInteger()));
		widget->setPalette(palette);
	} else if (name == u"corners"_q) {
		if (image) {
			image->setRadii(value.toArray());
		}
	} else if (name == u"animation"_q) {
		if (image) {
			image->setAnimation(value.toObject());
		}
	} else if (name == u"animation_play"_q) {
		if (image) {
			image->playAnimation(value.toBool());
		}
	} else if (name == u"animation_frame"_q) {
		if (image) {
			image->showFrame(value.toInt());
		}
	} else if (name == u"editor_watch"_q) {
		FilterFor(widget, id)->keys = value.toBool();
	} else if (name == u"enabled"_q) {
		widget->setEnabled(value.toBool(true));
	} else if (name == u"tooltip"_q) {
		widget->setToolTip(value.toString());
		widget->setAccessibleName(value.toString());
	} else if (name == u"all_caps"_q) {
		widget->setProperty("exdCaps", value.toBool());
		if (label) {
			label->refresh();
		} else {
			ApplyFont(widget, [&](QFont &font) {
				font.setCapitalization(value.toBool()
					? QFont::AllUppercase
					: QFont::MixedCase);
			});
		}
	} else if (name == u"ellipsize"_q) {
		widget->setProperty("exdEllipsize", value.toInt());
		if (label) {
			label->refresh();
			label->updateGeometry();
		}
	} else if (name == u"letter_spacing"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setLetterSpacing(
				QFont::PercentageSpacing,
				100. + value.toDouble() * 100.);
		});
	} else if (name == u"italic"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setItalic(value.toBool());
		});
	} else if (name == u"underline"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setUnderline(value.toBool());
		});
	} else if (name == u"strike"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setStrikeOut(value.toBool());
		});
	} else if (name == u"hint_color"_q) {
		auto palette = widget->palette();
		palette.setColor(
			QPalette::PlaceholderText,
			FromArgb(value.toInteger()));
		widget->setPalette(palette);
	} else if (name == u"selectable"_q) {
		if (label) {
			label->setTextInteractionFlags(value.toBool()
				? Qt::TextSelectableByMouse
				: Qt::NoTextInteraction);
		}
	} else if (name == u"min_width"_q) {
		widget->setMinimumWidth(value.toInt());
	} else if (name == u"min_height"_q) {
		widget->setMinimumHeight(value.toInt());
	} else if (name == u"max_width"_q) {
		widget->setMaximumWidth((value.toInt() > 0)
			? value.toInt()
			: QWIDGETSIZE_MAX);
	} else if (name == u"scale_type"_q) {
		if (image) {
			image->setMode(value.toString());
		}
	} else if (name == u"tint"_q) {
		if (image) {
			image->setTint(value.isDouble()
				? std::make_optional(FromArgb(value.toInteger()))
				: std::nullopt);
		}
	} else if (name == u"password"_q) {
		if (edit) {
			edit->setPassword(value.toBool());
		}
	} else if (name == u"max_length"_q) {
		if (edit) {
			edit->setMaxLength(value.toInt(32767));
		}
	} else if (name == u"selection"_q) {
		const auto range = value.toArray();
		if (edit && range.size() == 2) {
			edit->setRange(range[0].toInt(), range[1].toInt());
		}
	} else if (name == u"focus"_q) {
		if (value.toBool()) {
			widget->setFocusPolicy(Qt::StrongFocus);
			widget->setFocus();
		} else {
			widget->clearFocus();
		}
	} else {
		return false;
	}
	return true;
}

void ApplyState(QWidget *widget, const QJsonObject &node) {
	const auto id = int64(node.value(u"id"_q).toDouble());
	if (id > 0) {
		[[maybe_unused]] const auto filter = FilterFor(widget, id);
	}
	const auto state = node.value(u"state"_q).toObject();
	for (auto i = state.begin(); i != state.end(); ++i) {
		[[maybe_unused]] const auto known = ApplyProp(
			widget,
			id,
			i.key(),
			i.value());
	}
	const auto visibility = node.value(u"visibility"_q).toInt(0);
	if (visibility != 0) {
		auto policy = widget->sizePolicy();
		policy.setRetainSizeWhenHidden(visibility == 4);
		widget->setSizePolicy(policy);
		widget->hide();
	}
}

[[nodiscard]] QWidget *BuildNode(
	const QJsonObject &node,
	QWidget *parent);

void AddChild(
		const QJsonObject &entry,
		not_null<QBoxLayout*> layout,
		not_null<QWidget*> parent,
		bool frame,
		int index) {
	{
		const auto params = entry.value(u"params"_q).toObject();
		auto child = BuildNode(entry.value(u"view"_q).toObject(), parent);
		if (!child) {
			return;
		}
		ApplySize(child, params);
		const auto gravity = params.value(u"gravity"_q);
		const auto margins = params.value(u"margins"_q).toArray();
		auto wrapped = child;
		if (margins.size() == 4
			&& (margins[0].toInt() || margins[1].toInt()
				|| margins[2].toInt() || margins[3].toInt())) {
			auto holder = new QWidget(parent);
			holder->setProperty("exdHolder", true);
			auto inner = new QVBoxLayout(holder);
			inner->setContentsMargins(
				margins[0].toInt(), margins[1].toInt(),
				margins[2].toInt(), margins[3].toInt());
			inner->setSpacing(0);
			inner->addWidget(child);
			child->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
			ApplySize(holder, params);
			wrapped = holder;
		}
		if (wrapped != child) {
			for (const auto name : { "exdTx", "exdTy" }) {
				if (child->property(name).isValid()) {
					wrapped->setProperty(name, child->property(name));
					child->setProperty(name, QVariant());
				}
			}
			wrapped->show();
		}
		auto stretch = 0;
		const auto weight = params.value(u"weight"_q).toDouble();
		if (!frame && weight > 0.) {
			stretch = std::max(1, int(std::round(weight * 100.)));
			const auto horizontal
				= (layout->direction() == QBoxLayout::LeftToRight)
				|| (layout->direction() == QBoxLayout::RightToLeft);
			const auto policy = wrapped->sizePolicy();
			if (horizontal && params.value(u"w"_q).toInt(-2) == 0) {
				wrapped->setSizePolicy(
					QSizePolicy::Ignored,
					policy.verticalPolicy());
			} else if (!horizontal && params.value(u"h"_q).toInt(-2) == 0) {
				wrapped->setSizePolicy(
					policy.horizontalPolicy(),
					QSizePolicy::Ignored);
			}
		}
		const auto at = (index < 0 || index > layout->count())
			? layout->count()
			: index;
		if (frame && gravity.isDouble()) {
			layout->insertWidget(at, wrapped, 0, AlignmentFromGravity(gravity.toInt()));
		} else if (!frame && parent->property("exdChildGravity").isValid()) {
			layout->insertWidget(at, wrapped, stretch, AlignmentFromGravity(
				parent->property("exdChildGravity").toInt()));
		} else {
			layout->insertWidget(at, wrapped, stretch);
		}
	}
}

void BuildChildren(
		const QJsonObject &node,
		not_null<QBoxLayout*> layout,
		not_null<QWidget*> parent,
		bool frame) {
	if (node.contains(u"child_gravity"_q)) {
		parent->setProperty(
			"exdChildGravity",
			node.value(u"child_gravity"_q).toInt());
	}
	for (const auto &value : node.value(u"children"_q).toArray()) {
		AddChild(value.toObject(), layout, parent, frame, -1);
	}
}

[[nodiscard]] QBoxLayout *MakeLayout(const QJsonObject &node) {
	const auto type = node.value(u"type"_q).toString();
	const auto vertical = (type != u"linearlayout"_q)
		|| (node.value(u"orientation"_q).toInt(0) == 1);
	auto layout = (type == u"framelayout"_q)
		? static_cast<QBoxLayout*>(new FrameBoxLayout())
		: vertical
		? static_cast<QBoxLayout*>(new QVBoxLayout())
		: static_cast<QBoxLayout*>(new QHBoxLayout());
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	return layout;
}

void ApplyCommon(QWidget *widget, const QJsonObject &node) {
	Widgets[int64(node.value(u"id"_q).toDouble())] = widget;
	const auto padding = node.value(u"padding"_q).toArray();
	if (padding.size() == 4 && widget->layout()) {
		widget->layout()->setContentsMargins(
			padding[0].toInt(), padding[1].toInt(),
			padding[2].toInt(), padding[3].toInt());
	}
	ApplyBackground(widget, node.value(u"bg"_q).toObject());
	const auto visibility = node.value(u"visibility"_q).toInt(0);
	if (widget->parentWidget()) {
		widget->setVisible(visibility == 0);
	} else if (visibility != 0) {
		widget->hide();
	}
}

[[nodiscard]] QPixmap CanvasPixmap(int64 id) {
	{
		QMutexLocker lock(&CanvasMutex);
		const auto it = Canvases.find(id);
		if (it != Canvases.end()) {
			return QPixmap::fromImage(it->second);
		}
	}
	return QPixmap();
}

[[nodiscard]] QWidget *BuildWidget(
		const QJsonObject &node,
		QWidget *parent) {
	const auto id = int64(node.value(u"id"_q).toDouble());
	const auto type = node.value(u"type"_q).toString();
	LOG(("PluginViews: build type=%1 id=%2 children=%3").arg(
		type).arg(id).arg(node.value(u"children"_q).toArray().size()));
	if (type == u"scrollview"_q) {
		auto area = new Ui::ScrollArea(parent);
		const auto inner = BuildNode(
			node.value(u"children"_q).toArray().at(0)
				.toObject().value(u"view"_q).toObject(),
			nullptr);
		if (inner) {
			area->setWidget(inner);
			area->setWidgetResizable(true);
			inner->setAutoFillBackground(false);
		}
		area->setAutoFillBackground(false);
		area->viewport()->setAutoFillBackground(false);
		area->setFrameShape(QFrame::NoFrame);
		area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		ApplyCommon(area, node);
		Widgets[id] = area;
		return area;
	}
	if (type == u"textview"_q || type == u"edittext"_q) {
		if (type == u"edittext"_q) {
			auto edit = new Kit::Field(parent, [=](const QString &text) {
				Exd::Plugins::Call(u"text_changed"_q, QJsonObject{
					{ u"id"_q, double(id) },
					{ u"text"_q, text },
				});
			}, [] {
				QTimer::singleShot(0, qApp, [] { RemeasureAll(); });
			});
			edit->setSingle(node.value(u"single_line"_q).toBool(false));
			if (const auto lines = node.value(u"max_lines"_q).toInt(0)
				; lines > 0) {
				edit->setMaxLines(lines);
			}
			edit->setInitial(node.value(u"text"_q).toString());
			edit->setPlaceholder(node.value(u"hint"_q).toString());
			edit->setObjectName(u"exd%1"_q.arg(id));
			if (const auto size = node.value(u"size"_q); size.isDouble()) {
				ApplyFont(edit, [&](QFont &font) {
					font.setPixelSize(std::max(size.toInt(), 1));
				});
			}
			if (const auto color = node.value(u"color"_q); color.isDouble()) {
				edit->setProperty("exdColor", color.toInteger());
			}
			ApplySize(edit, QJsonObject());
			ApplyBackground(edit, node.value(u"bg"_q).toObject());
			Widgets[id] = edit;
			return edit;
		}
		auto label = new TextLabel(parent);
		label->setObjectName(u"exd%1"_q.arg(id));
		label->setTextFormat(Qt::PlainText);
		const auto single = node.value(u"single_line"_q).toBool(false)
			|| (node.value(u"max_lines"_q).toInt(0) == 1);
		label->setWordWrap(!single);
		auto font = st::normalFont->f;
		font.setPixelSize(label->fontInfo().pixelSize());
		const auto size = node.value(u"size"_q);
		if (size.isDouble()) {
			font.setPixelSize(std::max(size.toInt(), 1));
		}
		font.setBold(node.value(u"bold"_q).toBool(false));
		label->setFont(font);
		label->setSource(node.value(u"text"_q).toString());
		const auto color = node.value(u"color"_q);
		if (color.isDouble()) {
			label->setProperty("exdColor", color.toInteger());
		}
		const auto gravity = node.value(u"gravity"_q);
		if (gravity.isDouble()) {
			label->setAlignment(AlignmentFromGravity(gravity.toInt()));
		}
		const auto padding = node.value(u"padding"_q).toArray();
		if (padding.size() == 4) {
			label->setContentsMargins(
				padding[0].toInt(), padding[1].toInt(),
				padding[2].toInt(), padding[3].toInt());
		}
		ApplySize(label, QJsonObject());
		ApplyBackground(label, node.value(u"bg"_q).toObject());
		Widgets[id] = label;
		return label;
	}
	if (type == u"button"_q) {
		auto button = new Kit::Button(parent, node);
		button->setObjectName(u"exd%1"_q.arg(id));
		button->setCursor(Qt::PointingHandCursor);
		const auto color = node.value(u"color"_q);
		if (color.isDouble()) {
			button->setProperty("exdColor", color.toInteger());
		}
		if (const auto size = node.value(u"size"_q); size.isDouble()) {
			ApplyFont(button, [&](QFont &font) {
				font.setPixelSize(std::max(size.toInt(), 1));
			});
		}
		QObject::connect(button, &QPushButton::clicked, [=] {
			Exd::Plugins::Call(u"view_click"_q, QJsonObject{
				{ u"id"_q, double(id) },
			});
		});
		ApplySize(button, QJsonObject());
		ApplyBackground(button, node.value(u"bg"_q).toObject());
		Widgets[id] = button;
		return button;
	}
	if (type == u"checkbox"_q || type == u"switch"_q) {
		auto box = new Kit::Check(
			parent,
			node.value(u"text"_q).toString(),
			node.value(u"checked"_q).toBool(),
			type == u"switch"_q);
		const auto color = node.value(u"color"_q);
		if (color.isDouble()) {
			box->setProperty("exdColor", color.toInteger());
		}
		box->setObjectName(u"exd%1"_q.arg(id));
		RefreshStyle(box);
		QObject::connect(box, &QCheckBox::toggled, [=](bool checked) {
			Exd::Plugins::Call(u"view_checked"_q, QJsonObject{
				{ u"id"_q, double(id) },
				{ u"checked"_q, checked },
			});
		});
		ApplySize(box, QJsonObject());
		Widgets[id] = box;
		return box;
	}
	if (type == u"seekbar"_q) {
		const auto slider = node.value(u"telegram_seek"_q).toBool()
			? new PluginSeekBar(parent, node)
			: new PluginSeekBar(parent, node, true);
		slider->setRange(
			node.value(u"min"_q).toInt(0),
			node.value(u"max"_q).toInt(100));
		slider->setValue(node.value(u"progress"_q).toInt(0));
		QObject::connect(slider, &QSlider::valueChanged, [=](int value) {
			Exd::Plugins::Call(u"view_progress"_q, QJsonObject{
				{ u"id"_q, double(id) },
				{ u"progress"_q, value },
			});
		});
		QObject::connect(slider, &QSlider::sliderPressed, [=] {
			Exd::Plugins::Call(u"view_progress"_q, QJsonObject{
				{ u"id"_q, double(id) },
				{ u"progress"_q, slider->value() },
				{ u"phase"_q, u"start"_q },
			});
		});
		QObject::connect(slider, &QSlider::sliderReleased, [=] {
			Exd::Plugins::Call(u"view_progress"_q, QJsonObject{
				{ u"id"_q, double(id) },
				{ u"progress"_q, slider->value() },
				{ u"phase"_q, u"stop"_q },
			});
		});
		ApplySize(slider, QJsonObject());
		Widgets[id] = slider;
		return slider;
	}
	if (type == u"progressbar"_q) {
		auto bar = new QProgressBar(parent);
		bar->setTextVisible(false);
		bar->setFixedHeight(4);
		if (node.value(u"indeterminate"_q).toBool()) {
			bar->setRange(0, 0);
		} else {
			bar->setRange(node.value(u"min"_q).toInt(0), node.value(u"max"_q).toInt(100));
			bar->setValue(node.value(u"progress"_q).toInt(0));
		}
		bar->setStyleSheet(u"QProgressBar { border: none; border-radius: 2px; background: %1; }"
			" QProgressBar::chunk { border-radius: 2px; background: %2; }"_q.arg(
				st::windowBgOver->c.name(QColor::HexArgb),
				st::windowActiveTextFg->c.name(QColor::HexArgb)));
		ApplySize(bar, QJsonObject());
		Widgets[id] = bar;
		return bar;
	}
	if (type == u"imageview"_q) {
		auto label = new ImageLabel(parent);
		label->setObjectName(u"exd%1"_q.arg(id));
		const auto bitmap = node.value(u"bitmap"_q);
		if (bitmap.isDouble()) {
			label->setSource(CanvasPixmap(int64(bitmap.toDouble())));
		}
		const auto padding = node.value(u"padding"_q).toArray();
		if (padding.size() == 4) {
			label->setContentsMargins(
				padding[0].toInt(), padding[1].toInt(),
				padding[2].toInt(), padding[3].toInt());
		}
		ApplySize(label, QJsonObject());
		ApplyBackground(label, node.value(u"bg"_q).toObject());
		Widgets[id] = label;
		return label;
	}
	if (type == u"md3_header"_q) {
		const auto header = new Kit::Header(
			parent,
			node.value(u"text"_q).toString());
		Widgets[id] = header;
		return header;
	}
	if (type == u"md3_row"_q) {
		const auto row = new Kit::Row(parent, node);
		if (const auto color = node.value(u"color"_q); color.isDouble()) {
			row->setProperty("exdColor", color.toInteger());
		}
		QObject::connect(row, &QAbstractButton::clicked, [=] {
			const auto toggles = row->toggles();
			if (toggles) {
				row->setToggled(!row->toggled());
			}
			auto data = QJsonObject{ { u"id"_q, double(id) } };
			if (toggles) {
				data.insert(u"checked"_q, row->toggled());
			}
			Exd::Plugins::Call(
				toggles ? u"view_checked"_q : u"view_click"_q,
				data);
		});
		Widgets[id] = row;
		return row;
	}
	if (type == u"md3_chips"_q) {
		const auto chips = new Kit::Chips(parent, node);
		chips->chosen = [=](int index) {
			Exd::Plugins::Call(u"view_progress"_q, QJsonObject{
				{ u"id"_q, double(id) },
				{ u"progress"_q, index },
			});
		};
		Widgets[id] = chips;
		return chips;
	}
	const auto card = node.value(u"card"_q).toBool();
	auto widget = card
		? static_cast<QWidget*>(new Kit::Card(parent))
		: new QWidget(parent);
	if (!card) {
		widget->setObjectName(u"exd%1"_q.arg(id));
		widget->setAttribute(Qt::WA_StyledBackground);
	}
	auto layout = MakeLayout(node);
	const auto frame = type == u"framelayout"_q;
	widget->setProperty("exdFrame", frame);
	widget->setProperty(
		"exdVertical",
		(type != u"linearlayout"_q)
			|| (node.value(u"orientation"_q).toInt(0) == 1));
	BuildChildren(node, layout, widget, frame);
	widget->setLayout(layout);
	ApplyCommon(widget, node);
	Widgets[id] = widget;
	return widget;
}

[[nodiscard]] QWidget *BuildNode(
		const QJsonObject &node,
		QWidget *parent) {
	const auto result = BuildWidget(node, parent);
	if (result) {
		ApplyState(result, node);
	}
	return result;
}

void RebuildChildren(QWidget *widget, const QJsonObject &payload) {
	const auto children = payload.value(u"children"_q).toArray();
	for (const auto &value : children) {
		const auto view = value.toObject().value(u"view"_q).toObject();
		const auto id = int64(view.value(u"id"_q).toDouble());
		const auto it = Widgets.find(id);
		if (it != Widgets.end() && it->second) {
			it->second->deleteLater();
			Widgets.erase(it);
		}
	}
	const auto padding = widget->layout()
		? widget->layout()->contentsMargins()
		: QMargins();
	delete widget->layout();
	const auto leftovers = widget->findChildren<QWidget*>(
		QString(),
		Qt::FindDirectChildrenOnly);
	for (auto child : leftovers) {
		child->deleteLater();
	}
	const auto frame = widget->property("exdFrame").toBool();
	const auto vertical = !widget->property("exdVertical").isValid()
		|| widget->property("exdVertical").toBool();
	auto layout = frame
		? static_cast<QBoxLayout*>(new FrameBoxLayout())
		: vertical
		? static_cast<QBoxLayout*>(new QVBoxLayout())
		: static_cast<QBoxLayout*>(new QHBoxLayout());
	layout->setContentsMargins(padding);
	layout->setSpacing(0);
	BuildChildren(payload, layout, widget, frame);
	widget->setLayout(layout);
}

void RunAnimation(QWidget *widget, const QJsonObject &op) {
	auto group = new QParallelAnimationGroup(widget);
	group->setObjectName(u"exdAnimation"_q);
	const auto duration = int(op.value(u"duration"_q).toInt());
	const auto names = {
		u"alpha"_q, u"scale_x"_q, u"scale_y"_q, u"rotation"_q,
	};
	for (const auto &name : names) {
		const auto value = op.value(name);
		if (!value.isDouble()) {
			continue;
		}
		const auto effect = EffectFor(widget);
		const auto field = QString(name);
		auto change = new QVariantAnimation(group);
		change->setDuration(duration);
		change->setStartValue(*effect->field(field));
		change->setEndValue(value.toDouble());
		change->setEasingCurve(QEasingCurve(QEasingCurve::OutQuad));
		QObject::connect(
			change,
			&QVariantAnimation::valueChanged,
			effect,
			[=](const QVariant &now) {
				*effect->field(field) = now.toDouble();
				effect->changed();
			});
		group->addAnimation(change);
	}
	const auto tx = op.value(u"tx"_q);
	const auto ty = op.value(u"ty"_q);
	if (tx.isDouble() || ty.isDouble()) {
		SetTranslation(
			widget,
			tx.isDouble() ? std::make_optional(tx.toDouble()) : std::nullopt,
			ty.isDouble() ? std::make_optional(ty.toDouble()) : std::nullopt,
			duration,
			group);
	}
	group->start(QAbstractAnimation::DeleteWhenStopped);
}

void ApplyUpdate(const QJsonObject &payload) {
	const auto id = int64(payload.value(u"id"_q).toDouble());
	LOG(("PluginViews: op=%1 id=%2").arg(
		payload.value(u"op"_q).toString()).arg(id));
	const auto op = payload.value(u"op"_q).toString();
	if (op == u"add_view"_q) {
		const auto parentIt = Widgets.find(
			int64(payload.value(u"parent"_q).toDouble()));
		if (parentIt == Widgets.end() || !parentIt->second) {
			return;
		}
		const auto parentWidget = parentIt->second;
		if (auto layout = qobject_cast<QBoxLayout*>(parentWidget->layout())) {
			AddChild(
				payload,
				layout,
				parentWidget,
				parentWidget->property("exdFrame").toBool(),
				payload.value(u"index"_q).toInt(layout->count()));
			layout->activate();
		}
		return;
	}
	auto it = Widgets.find(id);
	if (it == Widgets.end() || !it->second) {
		return;
	}
	auto widget = it->second;
	if (op == u"md3"_q) {
		if (const auto row = dynamic_cast<Kit::Row*>(widget.data())) {
			row->apply(payload);
		} else if (const auto list = dynamic_cast<Kit::Chips*>(widget.data())) {
			list->apply(payload);
		} else if (const auto header = dynamic_cast<Kit::Header*>(
				widget.data())) {
			header->setText(payload.value(u"text"_q).toString());
		}
		return;
	}
	if (op == u"seek_style"_q) {
		if (const auto slider = dynamic_cast<PluginSeekBar*>(widget.data())) {
			slider->applyStyle(payload);
		}
		return;
	}
	if (op == u"checked"_q) {
		if (const auto box = qobject_cast<QCheckBox*>(widget.data())) {
			const auto blocker = QSignalBlocker(box);
			box->setChecked(payload.value(u"value"_q).toBool());
			if (const auto check = dynamic_cast<Kit::Check*>(box)) {
				check->sync();
			}
		} else if (const auto row = dynamic_cast<Kit::Row*>(widget.data())) {
			row->setToggled(payload.value(u"value"_q).toBool());
		}
		return;
	} else if (op == u"progress"_q || op == u"max"_q || op == u"min"_q
		|| op == u"indeterminate"_q) {
		const auto value = payload.value(u"value"_q).toInt();
		if (const auto slider = qobject_cast<QSlider*>(widget.data())) {
			const auto blocker = QSignalBlocker(slider);
			if (op == u"progress"_q) {
				if (const auto seek = dynamic_cast<PluginSeekBar*>(slider)) {
					seek->moveTo(value, payload.value(u"animated"_q).toBool());
				} else {
					slider->setValue(value);
				}
			} else if (op == u"max"_q) {
				slider->setMaximum(value);
			} else if (op == u"min"_q) {
				slider->setMinimum(value);
			}
		} else if (const auto bar = qobject_cast<QProgressBar*>(widget.data())) {
			if (op == u"progress"_q) {
				bar->setValue(value);
			} else if (op == u"max"_q) {
				bar->setMaximum(value);
			} else if (op == u"min"_q) {
				bar->setMinimum(value);
			} else {
				bar->setRange(0, payload.value(u"value"_q).toBool() ? 0 : 100);
			}
		}
		return;
	}
	if (ApplyProp(widget, id, op, payload.value(u"value"_q))) {
		return;
	}
	if (op == u"visibility"_q) {
		const auto value = payload.value(u"value"_q).toInt();
		auto policy = widget->sizePolicy();
		policy.setRetainSizeWhenHidden(value == 4);
		widget->setSizePolicy(policy);
		widget->setVisible(value == 0);
	} else if (op == u"child_gravity"_q) {
		if (auto layout = widget->layout()) {
			const auto alignment = AlignmentFromGravity(
				payload.value(u"value"_q).toInt());
			for (auto i = 0; i != layout->count(); ++i) {
				layout->itemAt(i)->setAlignment(alignment);
			}
		}
	} else if (op == u"params"_q) {
		ApplySize(widget, payload);
		if (auto layout = widget->layout()) {
			const auto gravity = payload.value(u"gravity"_q);
			if (gravity.isDouble() && layout->count()) {
				layout->itemAt(0)->setAlignment(
					AlignmentFromGravity(gravity.toInt()));
			}
		}
	} else if (op == u"text"_q) {
		if (const auto label = dynamic_cast<TextLabel*>(widget.data())) {
			label->setSource(payload.value(u"value"_q).toString());
		} else if (const auto edit = dynamic_cast<Kit::Field*>(widget.data())) {
			edit->setText(payload.value(u"value"_q).toString());
		} else if (auto button = qobject_cast<QAbstractButton*>(widget)) {
			button->setText(payload.value(u"value"_q).toString());
		}
	} else if (op == u"color"_q) {
		widget->setProperty("exdColor", payload.value(u"value"_q).toInteger());
		RefreshStyle(widget);
	} else if (op == u"size"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setPixelSize(std::max(payload.value(u"value"_q).toInt(), 1));
		});
	} else if (op == u"bold"_q) {
		ApplyFont(widget, [&](QFont &font) {
			font.setBold(payload.value(u"value"_q).toBool());
		});
	} else if (op == u"gravity"_q) {
		if (auto label = qobject_cast<QLabel*>(widget)) {
			label->setAlignment(AlignmentFromGravity(payload.value(u"value"_q).toInt()));
		}
	} else if (op == u"single_line"_q) {
		if (const auto edit = dynamic_cast<Kit::Field*>(widget.data())) {
			edit->setSingle(payload.value(u"value"_q).toBool());
		} else if (auto label = qobject_cast<QLabel*>(widget)) {
			label->setWordWrap(!payload.value(u"value"_q).toBool());
		}
	} else if (op == u"max_lines"_q) {
		if (const auto edit = dynamic_cast<Kit::Field*>(widget.data())) {
			edit->setMaxLines(payload.value(u"value"_q).toInt());
		} else if (auto label = qobject_cast<QLabel*>(widget)) {
			const auto lines = payload.value(u"value"_q).toInt();
			const auto margins = label->contentsMargins();
			label->setWordWrap(lines != 1);
			label->setMaximumHeight((lines > 1)
				? (label->fontMetrics().lineSpacing() * lines
					+ margins.top()
					+ margins.bottom())
				: QWIDGETSIZE_MAX);
		}
	} else if (op == u"hint"_q) {
		if (const auto edit = dynamic_cast<Kit::Field*>(widget.data())) {
			edit->setPlaceholder(payload.value(u"value"_q).toString());
		}
	} else if (op == u"bitmap"_q) {
		if (const auto image = dynamic_cast<ImageLabel*>(widget.data())) {
			image->setSource(CanvasPixmap(
				int64(payload.value(u"value"_q).toDouble())));
		}
	} else if (op == u"bg"_q) {
		ApplyBackground(widget, payload.value(u"value"_q).toObject());
	} else if (op == u"padding"_q) {
		const auto padding = payload.value(u"value"_q).toArray();
		if (padding.size() == 4 && widget->layout()) {
			widget->layout()->setContentsMargins(
				padding[0].toInt(), padding[1].toInt(),
				padding[2].toInt(), padding[3].toInt());
		} else if (padding.size() == 4) {
			const auto was = widget->property("exdPadding");
			const auto margins = QMargins(
				padding[0].toInt(), padding[1].toInt(),
				padding[2].toInt(), padding[3].toInt());
			const auto extra = was.isValid()
				? (widget->contentsMargins() - was.value<QMargins>())
				: QMargins();
			if (was.isValid()) {
				widget->setProperty("exdPadding", QVariant::fromValue(margins));
			}
			widget->setContentsMargins(margins + extra);
		}
	} else if (op == u"orientation"_q) {
		const auto vertical = payload.value(u"value"_q).toInt(0) == 1;
		const auto old = widget->layout();
		const auto padding = old ? old->contentsMargins() : QMargins();
		auto items = std::vector<QPair<QWidget*, QMargins>>();
		if (old) {
			for (auto i = 0; i != old->count(); ++i) {
				const auto item = old->takeAt(0);
				if (item->widget()) {
					items.emplace_back(item->widget(), item->widget()->contentsMargins());
				}
			}
			delete old;
		}
		widget->setProperty("exdVertical", vertical);
		auto layout = widget->property("exdFrame").toBool()
			? static_cast<QBoxLayout*>(new FrameBoxLayout(widget))
			: vertical
			? static_cast<QBoxLayout*>(new QVBoxLayout(widget))
			: static_cast<QBoxLayout*>(new QHBoxLayout(widget));
		layout->setContentsMargins(padding);
		layout->setSpacing(0);
		for (auto &[child, margins] : items) {
			layout->addWidget(child);
		}
		widget->setLayout(layout);
	} else if (op == u"children"_q) {
		RebuildChildren(widget, payload);
	} else if (op == u"animate"_q) {
		RunAnimation(widget, payload);
	} else if (op == u"animate_cancel"_q) {
		const auto groups = widget->findChildren<QParallelAnimationGroup*>(
			u"exdAnimation"_q,
			Qt::FindDirectChildrenOnly);
		for (const auto group : groups) {
			group->stop();
		}
	} else if (op == u"bring_to_front"_q) {
		widget->raise();
	} else if (op == u"scroll_to"_q) {
		if (auto area = qobject_cast<QScrollArea*>(widget)) {
			area->verticalScrollBar()->setValue(payload.value(u"y"_q).toInt());
		}
	}
}

void EnsureMetrics() {
	QMutexLocker lock(&MetricsMutex);
	if (DpScale > 0.) {
		return;
	}
	const auto window = Core::App().activePrimaryWindow();
	const auto screen = QGuiApplication::primaryScreen();
	const auto size = screen ? screen->availableSize() : QSize(1080, 1920);
	const auto usable = window ? window->widget()->size() : size;
	DpScale = style::ConvertScale(100) / 100.;
	WidthPx = std::min(usable.width(), size.width());
	HeightPx = std::min(usable.height(), size.height());
}

[[nodiscard]] QTransform ReadMatrix(const QJsonArray &m) {
	return (m.size() < 6)
		? QTransform()
		: QTransform(
			m[0].toDouble(), m[3].toDouble(), m[6].toDouble(0.),
			m[1].toDouble(), m[4].toDouble(), m[7].toDouble(0.),
			m[2].toDouble(), m[5].toDouble(), m[8].toDouble(1.));
}

[[nodiscard]] QRectF ReadRect(const QJsonArray &r) {
	return QRectF(
		QPointF(r[0].toDouble(), r[1].toDouble()),
		QPointF(r[2].toDouble(), r[3].toDouble()));
}

[[nodiscard]] QPainterPath ReadPath(const QJsonObject &data) {
	auto result = QPainterPath();
	result.setFillRule(data.value(u"even_odd"_q).toBool()
		? Qt::OddEvenFill
		: Qt::WindingFill);
	for (const auto &value : data.value(u"parts"_q).toArray()) {
		const auto row = value.toArray();
		const auto kind = row[0].toString();
		const auto at = [&](int index) { return row[index].toDouble(); };
		if (kind == u"M"_q) {
			result.moveTo(at(1), at(2));
		} else if (kind == u"L"_q) {
			result.lineTo(at(1), at(2));
		} else if (kind == u"Q"_q) {
			result.quadTo(at(1), at(2), at(3), at(4));
		} else if (kind == u"C"_q) {
			result.cubicTo(at(1), at(2), at(3), at(4), at(5), at(6));
		} else if (kind == u"Z"_q) {
			result.closeSubpath();
		} else if (kind == u"R"_q) {
			result.addRect(QRectF(QPointF(at(1), at(2)), QPointF(at(3), at(4))));
		} else if (kind == u"O"_q) {
			result.addEllipse(QRectF(QPointF(at(1), at(2)), QPointF(at(3), at(4))));
		} else if (kind == u"RR"_q) {
			result.addRoundedRect(
				QRectF(QPointF(at(1), at(2)), QPointF(at(3), at(4))),
				at(5),
				at(6));
		} else if (kind == u"A"_q) {
			const auto rect = QRectF(
				QPointF(at(1), at(2)),
				QPointF(at(3), at(4)));
			if (row[7].toBool()) {
				result.arcMoveTo(rect, -at(5));
			}
			result.arcTo(rect, -at(5), -at(6));
		}
	}
	return data.contains(u"matrix"_q)
		? ReadMatrix(data.value(u"matrix"_q).toArray()).map(result)
		: result;
}

[[nodiscard]] QImage CanvasImage(int64 id) {
	QMutexLocker lock(&CanvasMutex);
	const auto i = Canvases.find(id);
	return (i != Canvases.end()) ? i->second : QImage();
}

[[nodiscard]] QBrush ReadShader(const QJsonObject &data) {
	const auto kind = data.value(u"kind"_q).toString();
	const auto c = data.value(u"coords"_q).toArray();
	auto result = QBrush();
	if (kind == u"bitmap"_q) {
		result = QBrush(CanvasImage(data.value(u"bitmap"_q).toInteger()));
	} else {
		auto linear = QLinearGradient();
		auto radial = QRadialGradient();
		auto sweep = QConicalGradient();
		if (kind == u"linear"_q) {
			linear = QLinearGradient(
				c[0].toDouble(), c[1].toDouble(),
				c[2].toDouble(), c[3].toDouble());
		} else if (kind == u"radial"_q) {
			radial = QRadialGradient(
				QPointF(c[0].toDouble(), c[1].toDouble()),
				c[2].toDouble());
		} else {
			sweep = QConicalGradient(c[0].toDouble(), c[1].toDouble(), 0.);
		}
		auto gradient = (kind == u"linear"_q)
			? static_cast<QGradient*>(&linear)
			: (kind == u"radial"_q)
			? static_cast<QGradient*>(&radial)
			: static_cast<QGradient*>(&sweep);
		const auto colors = data.value(u"colors"_q).toArray();
		const auto stops = data.value(u"stops"_q).toArray();
		for (auto i = 0; i != colors.size(); ++i) {
			const auto position = (i < stops.size())
				? stops[i].toDouble()
				: (i / double(std::max(int(colors.size()) - 1, 1)));
			gradient->setColorAt(
				std::clamp(
					(kind == u"sweep"_q) ? (1. - position) : position,
					0.,
					1.),
				FromArgb(colors[i].toInteger()));
		}
		const auto tile = data.value(u"tile"_q).toInt();
		gradient->setSpread((tile == 1)
			? QGradient::RepeatSpread
			: (tile == 2)
			? QGradient::ReflectSpread
			: QGradient::PadSpread);
		result = QBrush(*gradient);
	}
	if (data.contains(u"matrix"_q)) {
		result.setTransform(ReadMatrix(data.value(u"matrix"_q).toArray()));
	}
	return result;
}

[[nodiscard]] QPainter::CompositionMode ReadMode(const QString &name) {
	static const auto modes = base::flat_map<QString, QPainter::CompositionMode>{
		{ u"CLEAR"_q, QPainter::CompositionMode_Clear },
		{ u"SRC"_q, QPainter::CompositionMode_Source },
		{ u"DST"_q, QPainter::CompositionMode_Destination },
		{ u"SRC_OVER"_q, QPainter::CompositionMode_SourceOver },
		{ u"DST_OVER"_q, QPainter::CompositionMode_DestinationOver },
		{ u"SRC_IN"_q, QPainter::CompositionMode_SourceIn },
		{ u"DST_IN"_q, QPainter::CompositionMode_DestinationIn },
		{ u"SRC_OUT"_q, QPainter::CompositionMode_SourceOut },
		{ u"DST_OUT"_q, QPainter::CompositionMode_DestinationOut },
		{ u"SRC_ATOP"_q, QPainter::CompositionMode_SourceAtop },
		{ u"DST_ATOP"_q, QPainter::CompositionMode_DestinationAtop },
		{ u"XOR"_q, QPainter::CompositionMode_Xor },
		{ u"ADD"_q, QPainter::CompositionMode_Plus },
		{ u"MULTIPLY"_q, QPainter::CompositionMode_Multiply },
		{ u"SCREEN"_q, QPainter::CompositionMode_Screen },
		{ u"OVERLAY"_q, QPainter::CompositionMode_Overlay },
		{ u"DARKEN"_q, QPainter::CompositionMode_Darken },
		{ u"LIGHTEN"_q, QPainter::CompositionMode_Lighten },
	};
	const auto i = modes.find(name);
	return (i != modes.end())
		? i->second
		: QPainter::CompositionMode_SourceOver;
}

void PaintShape(
		QPainter &p,
		const QString &name,
		const QJsonObject &op,
		const QJsonObject &paint,
		const QColor &color) {
	if (name == u"rrect"_q) {
		p.drawRoundedRect(
			ReadRect(op.value(u"rect"_q).toArray()),
			op.value(u"rx"_q).toDouble(),
			op.value(u"ry"_q).toDouble());
	} else if (name == u"rect"_q) {
		p.drawRect(ReadRect(op.value(u"rect"_q).toArray()));
	} else if (name == u"oval"_q) {
		p.drawEllipse(ReadRect(op.value(u"rect"_q).toArray()));
	} else if (name == u"path"_q) {
		p.drawPath(ReadPath(op.value(u"path"_q).toObject()));
	} else if (name == u"points"_q) {
		const auto list = op.value(u"points"_q).toArray();
		for (auto i = 0; i + 1 < list.size(); i += 2) {
			p.drawPoint(QPointF(list[i].toDouble(), list[i + 1].toDouble()));
		}
	} else if (name == u"circle"_q) {
		p.drawEllipse(
			QPointF(op.value(u"cx"_q).toDouble(), op.value(u"cy"_q).toDouble()),
			op.value(u"radius"_q).toDouble(),
			op.value(u"radius"_q).toDouble());
	} else if (name == u"line"_q) {
		const auto from = op.value(u"from"_q).toArray();
		const auto to = op.value(u"to"_q).toArray();
		p.drawLine(
			QPointF(from[0].toDouble(), from[1].toDouble()),
			QPointF(to[0].toDouble(), to[1].toDouble()));
	} else if (name == u"arc"_q) {
		const auto rect = ReadRect(op.value(u"rect"_q).toArray());
		const auto start = int(-op.value(u"start"_q).toDouble() * 16.);
		const auto sweep = int(-op.value(u"sweep"_q).toDouble() * 16.);
		if (op.value(u"center"_q).toBool()) {
			p.drawPie(rect, start, sweep);
		} else if (p.brush().style() != Qt::NoBrush) {
			p.drawChord(rect, start, sweep);
		} else {
			p.drawArc(rect, start, sweep);
		}
	} else if (name == u"text"_q) {
		auto font = QGuiApplication::font();
		const auto family = paint.value(u"family"_q).toString();
		if (!family.isEmpty()) {
			font.setFamily(family);
		}
		font.setPixelSize(std::max(
			int(base::SafeRound(paint.value(u"text_size"_q).toDouble(16.))),
			1));
		font.setBold(paint.value(u"bold"_q).toBool(false));
		font.setItalic(paint.value(u"italic"_q).toBool());
		font.setUnderline(paint.value(u"underline"_q).toBool());
		font.setStrikeOut(paint.value(u"strike"_q).toBool());
		if (const auto spacing = paint.value(u"spacing"_q).toDouble()) {
			font.setLetterSpacing(
				QFont::PercentageSpacing,
				100. + spacing * 100.);
		}
		p.setFont(font);
		const auto text = op.value(u"text"_q).toString();
		const auto align = paint.value(u"text_align"_q).toInt(0);
		const auto width = QFontMetricsF(font).horizontalAdvance(text);
		const auto shift = (align == 1) ? (width / 2.) : (align == 2) ? width : 0.;
		const auto point = QPointF(
			op.value(u"x"_q).toDouble() - shift,
			op.value(u"y"_q).toDouble());
		if (paint.value(u"style"_q).toInt() || paint.contains(u"shader"_q)) {
			auto path = QPainterPath();
			path.addText(point, font, text);
			p.drawPath(path);
		} else {
			p.setPen(color);
			p.drawText(point, text);
		}
	} else if (name == u"bitmap"_q) {
		auto image = CanvasImage(op.value(u"bitmap"_q).toInteger());
		if (image.isNull()) {
			return;
		}
		const auto filter = paint.value(u"filter"_q).toArray();
		if (filter.size() == 2) {
			QPainter q(&image);
			q.setCompositionMode(ReadMode(filter[1].toString()));
			q.fillRect(image.rect(), FromArgb(filter[0].toInteger()));
		}
		p.save();
		p.setOpacity(p.opacity() * color.alphaF());
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		if (op.contains(u"matrix"_q)) {
			p.setTransform(ReadMatrix(op.value(u"matrix"_q).toArray()), true);
		}
		const auto target = op.value(u"target"_q).toArray();
		const auto source = op.value(u"source"_q).toArray();
		if (target.size() == 4) {
			p.drawImage(
				ReadRect(target),
				image,
				(source.size() == 4) ? ReadRect(source) : QRectF(image.rect()));
		} else {
			p.drawImage(
				QPointF(op.value(u"x"_q).toDouble(), op.value(u"y"_q).toDouble()),
				image);
		}
		p.restore();
	}
}

void PaintOps(QPainter &p, const QJsonArray &ops) {
	auto saved = 0;
	for (const auto &value : ops) {
		const auto op = value.toObject();
		const auto name = op.value(u"op"_q).toString();
		if (name == u"save"_q) {
			p.save();
			++saved;
			if (op.contains(u"alpha"_q)) {
				p.setOpacity(p.opacity() * op.value(u"alpha"_q).toDouble(1.));
			}
			continue;
		} else if (name == u"restore"_q) {
			if (saved > 0) {
				p.restore();
				--saved;
			}
			continue;
		} else if (name == u"concat"_q) {
			p.setTransform(ReadMatrix(op.value(u"matrix"_q).toArray()), true);
			continue;
		} else if (name == u"clip"_q) {
			const auto path = ReadPath(op.value(u"path"_q).toObject());
			if (op.value(u"out"_q).toBool()) {
				auto whole = QPainterPath();
				whole.addRect(QRectF(-1e5, -1e5, 2e5, 2e5));
				p.setClipPath(whole.subtracted(path), Qt::IntersectClip);
			} else {
				p.setClipPath(path, Qt::IntersectClip);
			}
			continue;
		} else if (name == u"fill"_q) {
			p.save();
			p.setCompositionMode(ReadMode(op.value(u"mode"_q).toString()));
			p.resetTransform();
			p.fillRect(
				QRect(0, 0, p.device()->width(), p.device()->height()),
				FromArgb(op.value(u"color"_q).toInteger()));
			p.restore();
			continue;
		} else if (name == u"blur"_q) {
			if (const auto image = dynamic_cast<QImage*>(p.device())) {
				const auto radius = std::clamp(op.value(u"radius"_q).toInt(8), 1, 64);
				auto blurred = Images::BlurLargeImage(image->copy(), radius);
				p.save();
				p.setCompositionMode(QPainter::CompositionMode_Source);
				p.drawImage(QPoint(), blurred);
				p.restore();
			}
			continue;
		}
		const auto paint = op.value(u"paint"_q).toObject();
		const auto color = FromArgb(paint.value(u"color"_q).toInteger(0xFF000000));
		const auto style = paint.value(u"style"_q).toInt(0);
		const auto shader = paint.value(u"shader"_q).toObject();
		const auto brush = shader.isEmpty()
			? QBrush(color)
			: ReadShader(shader);
		auto pen = QPen(brush, std::max(paint.value(u"stroke_width"_q).toDouble(1.), 0.));
		const auto cap = paint.value(u"cap"_q).toInt();
		const auto join = paint.value(u"join"_q).toInt();
		pen.setCapStyle((cap == 1)
			? Qt::RoundCap
			: (cap == 2)
			? Qt::SquareCap
			: Qt::FlatCap);
		pen.setJoinStyle((join == 1)
			? Qt::RoundJoin
			: (join == 2)
			? Qt::BevelJoin
			: Qt::MiterJoin);
		const auto dash = paint.value(u"dash"_q).toArray();
		if (!dash.isEmpty() && pen.widthF() > 0.) {
			auto pattern = QList<qreal>();
			for (const auto &length : dash) {
				pattern.push_back(length.toDouble() / pen.widthF());
			}
			if (pattern.size() % 2) {
				pattern += pattern;
			}
			pen.setDashPattern(pattern);
			pen.setDashOffset(
				paint.value(u"dash_phase"_q).toDouble() / pen.widthF());
		}
		const auto stroked = (style != 0)
			|| (name == u"line"_q)
			|| (name == u"points"_q);
		const auto setup = [&](QPainter &q) {
			q.setPen(stroked ? pen : QPen(Qt::NoPen));
			q.setBrush((style == 1) ? QBrush(Qt::NoBrush) : brush);
			q.setRenderHint(QPainter::Antialiasing);
		};
		p.save();
		const auto shadow = paint.value(u"shadow"_q).toArray();
		if (shadow.size() == 4 && shadow[0].toDouble() > 0.) {
			auto layer = QImage(
				QSize(p.device()->width(), p.device()->height()),
				QImage::Format_ARGB32_Premultiplied);
			layer.fill(Qt::transparent);
			{
				QPainter q(&layer);
				q.setTransform(p.transform());
				q.translate(shadow[1].toDouble(), shadow[2].toDouble());
				setup(q);
				PaintShape(q, name, op, paint, color);
				q.resetTransform();
				q.setCompositionMode(QPainter::CompositionMode_SourceIn);
				q.fillRect(layer.rect(), FromArgb(shadow[3].toInteger()));
			}
			layer = Images::BlurLargeImage(
				std::move(layer),
				std::clamp(int(shadow[0].toDouble()), 1, 64));
			const auto transform = p.transform();
			p.resetTransform();
			p.drawImage(0, 0, layer);
			p.setTransform(transform);
		}
		if (paint.contains(u"mode"_q)) {
			p.setCompositionMode(ReadMode(paint.value(u"mode"_q).toString()));
		}
		setup(p);
		PaintShape(p, name, op, paint, color);
		p.restore();
	}
	while (saved-- > 0) {
		p.restore();
	}
}

[[nodiscard]] int64 ColorByName(const QString &name) {
	const auto latin = name.toLatin1();
	const auto index = style::internal::GetPaletteIndex(
		QLatin1String(latin.constData(), latin.size()));
	const auto c = (index >= 0)
		? style::main_palette::get()->colorAtIndex(index)->c
		: st::windowFg->c;
	return int64((uint32(c.alpha()) << 24)
		| (uint32(c.red()) << 16)
		| (uint32(c.green()) << 8)
		| uint32(c.blue()));
}

void PlaceOverlay(OverlayEntry &entry) {
	const auto frame = entry.frame.data();
	const auto holder = entry.holder.data();
	if (!frame || !holder || !frame->parentWidget()) {
		return;
	}
	const auto outer = frame->parentWidget()->size();
	const auto width = (entry.width > 0)
		? std::min(entry.width, outer.width())
		: (entry.width == -1)
		? outer.width()
		: std::min(
			outer.width(),
			std::max(holder->naturalWidth(outer.width()), 1));
	holder->resizeToWidth(width);
	const auto height = (entry.height > 0)
		? std::min(entry.height, outer.height())
		: (entry.height == -1)
		? outer.height()
		: std::min(holder->height(), outer.height());
	const auto horizontal = entry.gravity & 0x07;
	const auto vertical = entry.gravity & 0x70;
	const auto left = (horizontal == 0x03)
		? entry.x
		: (horizontal == 0x05)
		? (outer.width() - width - entry.x)
		: ((outer.width() - width) / 2 + entry.x);
	const auto top = (vertical == 0x30)
		? entry.y
		: (vertical == 0x50)
		? (outer.height() - height - entry.y)
		: ((outer.height() - height) / 2 + entry.y);
	frame->setGeometry(
		std::clamp(left, 0, std::max(outer.width() - width, 0)),
		std::clamp(top, 0, std::max(outer.height() - height, 0)),
		width,
		height);
	holder->setGeometry(0, 0, width, std::max(holder->height(), height));
	frame->raise();
}

void RemeasureAll() {
	for (auto &pair : Sheets) {
		if (pair.second.holder && pair.second.root) {
			pair.second.holder->remeasure();
		}
	}
	for (auto &pair : Overlays) {
		PlaceOverlay(pair.second);
	}
}

void ReadOverlayGeometry(OverlayEntry &entry, const QJsonObject &data) {
	entry.x = int(data.value(u"x"_q).toDouble());
	entry.y = int(data.value(u"y"_q).toDouble());
	entry.width = int(data.value(u"width"_q).toDouble(-2));
	entry.height = int(data.value(u"height"_q).toDouble(-2));
	entry.gravity = int(data.value(u"gravity"_q).toDouble());
}

} // namespace

void StoreCanvas(int64 id, QImage image) {
	QMutexLocker lock(&CanvasMutex);
	Canvases[id] = std::move(image);
	if (Canvases.size() > 4096) {
		Canvases.erase(Canvases.begin());
	}
}

void Paint(QPainter &p, const QJsonArray &ops) {
	PaintOps(p, ops);
}

QWidget *Build(const QJsonObject &node, QWidget *parent) {
	EnsureMetrics();
	return BuildNode(node, parent);
}

void AddSiteViews(
		not_null<Ui::GenericBox*> box,
		const QString &site,
		QJsonObject args) {
	args.insert(u"element"_q, double(Exd::Widgets::WidgetId(box.get())));
	const auto result = Exd::Plugins::RunSite(site, std::move(args));
	for (const auto &value : result.value(u"views"_q).toArray()) {
		const auto root = Build(value.toObject(), nullptr);
		if (!root) {
			continue;
		}
		auto holder = object_ptr<SheetHolder>(new SheetHolder(box));
		const auto raw = holder.data();
		raw->setContent(root);
		box->addRow(std::move(holder), QMargins());
	}
}

bool FillBox(not_null<Ui::GenericBox*> box, int64 id, const QJsonObject &rootJson) {
	EnsureMetrics();
	auto root = BuildNode(rootJson, nullptr);
	if (!root) {
		return false;
	}
	Sheets[id].root = root;
	auto holder = object_ptr<SheetHolder>(new SheetHolder(box));
	const auto holderRaw = holder.data();
	holderRaw->setContent(root);
	box->addRow(std::move(holder), QMargins());
	Sheets[id].holder = holderRaw;
	Sheets[id].close = crl::guard(holderRaw, [=] {
		box->closeBox();
	});
	QObject::connect(holderRaw, &QObject::destroyed, [=] {
		Exd::Plugins::Call(u"event"_q, QJsonObject{
			{ u"type"_q, u"sheet_closed"_q },
			{ u"id"_q, double(id) },
		});
		Sheets.erase(id);
	});
	return true;
}

void ShowOverlay(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = int64(data.value(u"id"_q).toDouble());
	const auto rootJson = data.value(u"root"_q).toObject();
	const auto plugin = Exd::CrashLog::CurrentPluginId();
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller) {
			return;
		}
		const auto body = controller->widget()->bodyWidget();
		if (!body) {
			return;
		}
		EnsureMetrics();
		Exd::CrashLog::EnterPluginUi(plugin);
		auto root = BuildNode(rootJson, nullptr);
		if (!root) {
			Exd::CrashLog::LeavePluginUi();
			return;
		}
		if (const auto old = Overlays.find(id); old != Overlays.end()) {
			delete old->second.frame.data();
			Overlays.erase(old);
		}
		const auto frame = Ui::CreateChild<Ui::RpWidget>(body);
		const auto holder = Ui::CreateChild<SheetHolder>(frame);
		holder->setContent(root);
		auto &entry = Overlays[id];
		entry.frame = frame;
		entry.holder = holder;
		ReadOverlayGeometry(entry, data);
		body->sizeValue() | rpl::on_next([=] {
			if (const auto i = Overlays.find(id); i != Overlays.end()) {
				PlaceOverlay(i->second);
			}
		}, frame->lifetime());
		QObject::connect(frame, &QObject::destroyed, [=] {
			Exd::CrashLog::LeavePluginUi();
			Overlays.erase(id);
			Exd::Plugins::Call(u"event"_q, QJsonObject{
				{ u"type"_q, u"sheet_closed"_q },
				{ u"id"_q, double(id) },
			});
		});
		frame->show();
		holder->show();
		PlaceOverlay(entry);
	});
}

void UpdateOverlay(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = int64(data.value(u"id"_q).toDouble());
	crl::on_main([=] {
		if (const auto i = Overlays.find(id); i != Overlays.end()) {
			ReadOverlayGeometry(i->second, data);
			PlaceOverlay(i->second);
		}
	});
}

void RemoveOverlay(int64 id) {
	crl::on_main([=] {
		if (const auto i = Overlays.find(id); i != Overlays.end()) {
			delete i->second.frame.data();
		}
	});
}

void ShowSheet(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = int64(data.value(u"id"_q).toDouble());
	const auto rootJson = data.value(u"root"_q).toObject();
	const auto title = data.value(u"title"_q).toString();
	const auto owner = data.value(u"plugin"_q).toString();
	const auto plugin = owner.isEmpty()
		? Exd::CrashLog::CurrentPluginId()
		: owner;
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller) {
			return;
		}
		EnsureMetrics();
		Exd::CrashLog::EnterPluginUi(plugin);
		auto root = BuildNode(rootJson, nullptr);
		if (!root) {
			Exd::CrashLog::LeavePluginUi();
			return;
		}
		Sheets[id].root = root;
		const auto width = SheetWidth();
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setStyle(st::localAutomationBox);
			box->setNoContentMargin(true);
			box->setWidth(width);
			if (!title.isEmpty()) {
				box->setTitle(rpl::single(title));
			}
			auto holder = object_ptr<SheetHolder>(new SheetHolder(box));
			const auto holderRaw = holder.data();
			holderRaw->setContent(root);
			box->addRow(std::move(holder), QMargins());
			Sheets[id].holder = holderRaw;
			Sheets[id].close = crl::guard(holderRaw, [=] {
				box->closeBox();
			});
			QObject::connect(holderRaw, &QObject::destroyed, [=] {
				Exd::CrashLog::LeavePluginUi();
				LOG(("PluginViews: sheet holder destroyed id=%1").arg(id));
				Exd::Plugins::Call(u"event"_q, QJsonObject{
					{ u"type"_q, u"sheet_closed"_q },
					{ u"id"_q, double(id) },
				});
				Sheets.erase(id);
			});
			for (const auto delay : { 100, 1000, 4000 }) {
				QTimer::singleShot(delay, crl::guard(holderRaw, [=] {
					LOG(("PluginViews: sheet check id=%1 delay=%2"
						" holder=%3x%4 pos=%5,%6 visible=%7 root=%8x%9"
						" window=%10x%11").arg(
							id
						).arg(delay
						).arg(holderRaw->width()
						).arg(holderRaw->height()
						).arg(holderRaw->x()
						).arg(holderRaw->y()
						).arg(holderRaw->isVisible()
						).arg(root->width()
						).arg(root->height()
						).arg(holderRaw->window()->width()
						).arg(holderRaw->window()->height()));
				}));
			}
		}));
	});
}

void Update(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	crl::on_main([=] {
		ApplyUpdate(data);
		RemeasureAll();
	});
}

void DismissSheet(int64 id) {
	crl::on_main([=] {
		const auto it = Sheets.find(id);
		if (it != Sheets.end() && it->second.close) {
			it->second.close();
		}
		Sheets.erase(id);
	});
}

void RenderCanvas(int64 id, int width, int height, const QString &ops) {
	if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
		return;
	}
	auto image = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	{
		QPainter p(&image);
		p.setRenderHint(QPainter::Antialiasing);
		PaintOps(p, QJsonDocument::fromJson(ops.toUtf8()).array());
	}
	QMutexLocker lock(&CanvasMutex);
	Canvases[id] = std::move(image);
	if (Canvases.size() > 4096) {
		Canvases.erase(Canvases.begin());
	}
}

void ReleaseCanvas(int64 id) {
	QMutexLocker lock(&CanvasMutex);
	Canvases.erase(id);
}

namespace {

struct FrameSource {
	std::unique_ptr<Ui::FrameGenerator> generator;
	int index = 0;
};

QMutex FramesMutex;
base::flat_map<QString, FrameSource> FrameSources;

[[nodiscard]] FrameSource *FindFrames(const QString &path) {
	const auto i = FrameSources.find(path);
	if (i != FrameSources.end()) {
		return &i->second;
	}
	auto generator = MakeFrames(path);
	if (!generator || !generator->count()) {
		return nullptr;
	} else if (FrameSources.size() > 15) {
		FrameSources.erase(FrameSources.begin());
	}
	return &FrameSources.emplace(
		path,
		FrameSource{ std::move(generator) }).first->second;
}

} // namespace

QString FramesInfo(const QString &path) {
	QMutexLocker lock(&FramesMutex);
	const auto source = FindFrames(path);
	return source
		? QString::fromUtf8(QJsonDocument(QJsonObject{
			{ u"frames"_q, source->generator->count() },
			{ u"rate"_q, source->generator->rate() },
		}).toJson(QJsonDocument::Compact))
		: u"{}"_q;
}

bool RenderFrame(const QString &path, int index, QSize size, int64 id) {
	if (size.isEmpty() || size.width() > 4096 || size.height() > 4096) {
		return false;
	}
	QMutexLocker lock(&FramesMutex);
	const auto source = FindFrames(path);
	if (!source) {
		return false;
	}
	index = std::clamp(index, 0, std::max(source->generator->count() - 1, 0));
	if (index < source->index) {
		source->generator->jumpToStart();
		source->index = 0;
	}
	auto image = QImage();
	while (source->index <= index) {
		const auto frame = source->generator->renderNext(
			std::move(image),
			size,
			Qt::KeepAspectRatio);
		if (frame.image.isNull()) {
			return false;
		}
		image = frame.image;
		++source->index;
	}
	StoreCanvas(id, image.convertToFormat(
		QImage::Format_ARGB32_Premultiplied));
	return true;
}

double MeasureText(const QString &text, int sizePx, bool bold) {
	auto font = QGuiApplication::font();
	font.setPixelSize(std::max(1, sizePx));
	font.setBold(bold);
	return QFontMetricsF(font).horizontalAdvance(text);
}

QString UiMetrics() {
	EnsureMetrics();
	QJsonObject data;
	{
		QMutexLocker lock(&MetricsMutex);
		data = QJsonObject{
			{ u"dp"_q, DpScale },
			{ u"width"_q, SheetWidth() },
			{ u"height"_q, HeightPx },
		};
	}
	return QJsonDocument(data).toJson(QJsonDocument::Compact);
}

QString ViewGeometry(int64 id) {
	QMutexLocker lock(&GeometryMutex);
	const auto i = Geometries.find(id);
	if (i == Geometries.end()) {
		return QString();
	}
	auto values = QStringList();
	for (const auto value : i->second) {
		values.push_back(QString::number(value));
	}
	return values.join(',');
}

int64 ThemeColor(const QString &name) {
	return ColorByName(name);
}

} // namespace Exd::Views
