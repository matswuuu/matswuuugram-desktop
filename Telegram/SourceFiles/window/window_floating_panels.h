/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/rp_widget.h"
#include "ui/widgets/shadow.h"

namespace Ui {
class ChatTheme;
} // namespace Ui

namespace Window {

class SessionController;

[[nodiscard]] int FloatingPanelsGap();

// Paints the see-through background of a floating card: the wallpaper
// pinned to the window, darkened, with the card tint on top.
// Returns false when the card should paint its usual solid background.
bool PaintFloatingCardBackground(
	QPainter &p,
	not_null<SessionController*> controller,
	not_null<QWidget*> widget,
	QRect clip);

void PaintFloatingCardOutline(QPainter &p, QRect card, int radius);

// The same background as a rounded card with the accent outline.
void PaintFloatingRoundedCard(
	QPainter &p,
	not_null<SessionController*> controller,
	not_null<QWidget*> widget,
	QRect card,
	int radius);

// Paints the wallpaper between the floating panels (cards), their shadows,
// rounded corners and outlines, over the window content.
class FloatingPanels final : public Ui::RpWidget {
public:
	explicit FloatingPanels(QWidget *parent);

	void setTheme(std::shared_ptr<Ui::ChatTheme> theme);
	void setCards(std::vector<QRect> cards);

private:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;

	[[nodiscard]] QRegion computeDecoration() const;
	void paintPart(QPainter &p, QRect rect);

	std::shared_ptr<Ui::ChatTheme> _theme;
	std::vector<QRect> _cards;
	QRegion _decoration;
	Ui::BoxShadow _shadow;
	rpl::lifetime _themeLifetime;

};

} // namespace Window
