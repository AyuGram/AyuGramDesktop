// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

class QJsonArray;
class QJsonObject;
class QPainter;
class QWidget;

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Exd::Views {

void Paint(QPainter &p, const QJsonArray &ops);
[[nodiscard]] QWidget *Build(const QJsonObject &node, QWidget *parent);
void AddSiteViews(
	not_null<Ui::GenericBox*> box,
	const QString &site,
	QJsonObject args);
void ShowSheet(const QString &payload);
bool FillBox(not_null<Ui::GenericBox*> box, int64 id, const QJsonObject &rootJson);
void Update(const QString &payload);
void DismissSheet(int64 id);
void ShowOverlay(const QString &payload);
void UpdateOverlay(const QString &payload);
void RemoveOverlay(int64 id);
void RenderCanvas(int64 id, int width, int height, const QString &ops);
void StoreCanvas(int64 id, QImage image);
void ReleaseCanvas(int64 id);
QString FramesInfo(const QString &path);
bool RenderFrame(const QString &path, int index, QSize size, int64 id);
double MeasureText(const QString &text, int sizePx, bool bold);
QString UiMetrics();
QString ViewGeometry(int64 id);
int64 ThemeColor(const QString &name);

} // namespace Exd::Views
