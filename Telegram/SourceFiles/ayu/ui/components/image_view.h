// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ui/effects/animations.h"
#include "ui/rp_widget.h"

class ImageView : public Ui::RpWidget {
public:
	ImageView(QWidget *parent);

	void setImage(const QImage &image);
	[[nodiscard]] QImage getImage() const;
	void setBackground(Fn<QImage(QSize)> render);

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

	void computeDiffImages(const QImage &prev, const QImage &curr);

private:
	QImage image;
	QImage prevImage;
	QImage baseImage;
	QImage prevDiffImage;
	QImage newDiffImage;
	Fn<QImage(QSize)> renderBackground;
	QImage backgroundCache;

	Ui::Animations::Simple animation;

};
