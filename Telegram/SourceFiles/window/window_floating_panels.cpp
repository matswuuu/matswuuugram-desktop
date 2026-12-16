/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "window/window_floating_panels.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "ui/chat/chat_theme.h"
#include "mainwindow.h"
#include "ui/image/image_prepare.h"
#include "ui/painter.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"
#include "styles/style_window.h"

namespace Window {
namespace {

constexpr auto kOutlineLineWidths = 1.5;
constexpr auto kTintAlpha = 0.62;
constexpr auto kCardTintAlpha = 0.45;
constexpr auto kOutlineAlpha = 0.28;
constexpr auto kBlurDownscale = 4;

[[nodiscard]] float64 OutlineWidth() {
	return st::lineWidth * kOutlineLineWidths;
}

void PaintTintedWallpaper(
		QPainter &p,
		Ui::ChatTheme *theme,
		QSize fill,
		QRect rect) {
	if (theme) {
		SectionWidget::PaintBackground(p, theme, fill, rect);
	} else {
		p.fillRect(rect, st::windowBg);
	}
	auto tint = st::windowBg->c;
	tint.setAlphaF(kTintAlpha);
	p.fillRect(rect, tint);
}

struct BlurredWallpaper {
	std::weak_ptr<Ui::ChatTheme> theme;
	QSize fill;
	QImage image;
	bool dirty = true;
	rpl::lifetime lifetime;
};

[[nodiscard]] const QImage &BlurredWallpaperFor(
		const std::shared_ptr<Ui::ChatTheme> &theme,
		QSize fill) {
	static const auto cache = [] {
		const auto result = new BlurredWallpaper();
		style::PaletteChanged(
		) | rpl::on_next([=] {
			result->dirty = true;
		}, result->lifetime);
		return result;
	}();
	static auto themeLifetime = rpl::lifetime();
	if (cache->theme.lock() != theme) {
		cache->theme = theme;
		cache->dirty = true;
		themeLifetime.destroy();
		theme->repaintBackgroundRequests(
		) | rpl::on_next([=] {
			cache->dirty = true;
		}, themeLifetime);
	}
	if (cache->dirty || cache->fill != fill) {
		cache->dirty = false;
		cache->fill = fill;
		const auto size = QSize(
			std::max(fill.width() / kBlurDownscale, 1),
			std::max(fill.height() / kBlurDownscale, 1));
		auto image = QImage(size, QImage::Format_ARGB32_Premultiplied);
		image.fill(st::windowBg->c);
		{
			auto q = QPainter(&image);
			q.setRenderHint(QPainter::SmoothPixmapTransform);
			q.scale(1. / kBlurDownscale, 1. / kBlurDownscale);
			SectionWidget::PaintBackground(
				q,
				theme.get(),
				fill,
				QRect(QPoint(), fill));
		}
		cache->image = Images::BlurLargeImage(
			std::move(image),
			std::max(st::floatingPanelsBlur / kBlurDownscale, 1));
	}
	return cache->image;
}

void PaintBlurredWallpaper(
		QPainter &p,
		const std::shared_ptr<Ui::ChatTheme> &theme,
		QSize fill,
		QRect rect) {
	if (!theme) {
		p.fillRect(rect, st::windowBg);
	} else {
		const auto &image = BlurredWallpaperFor(theme, fill);
		const auto sx = image.width() / float64(fill.width());
		const auto sy = image.height() / float64(fill.height());
		auto hq = PainterHighQualityEnabler(p);
		p.drawImage(
			QRectF(rect),
			image,
			QRectF(
				rect.x() * sx,
				rect.y() * sy,
				rect.width() * sx,
				rect.height() * sy));
	}
	auto tint = st::windowBg->c;
	tint.setAlphaF(kTintAlpha);
	p.fillRect(rect, tint);
}

} // namespace

int FloatingPanelsGap() {
	return Core::App().settings().floatingPanels()
		? st::floatingPanelsGap
		: 0;
}

bool PaintFloatingCardBackground(
		QPainter &p,
		not_null<SessionController*> controller,
		not_null<QWidget*> widget,
		QRect clip) {
	const auto body = controller->widget()->bodyWidget();
	if (!FloatingPanelsGap() || !body->isAncestorOf(widget)) {
		return false;
	}
	const auto shift = widget->mapTo(body, QPoint());
	p.save();
	p.translate(-shift);
	clip.translate(shift);
	PaintBlurredWallpaper(
		p,
		controller->defaultChatTheme(),
		body->size(),
		clip);
	auto tint = st::windowBg->c;
	tint.setAlphaF(kCardTintAlpha);
	p.fillRect(clip, tint);
	p.restore();
	return true;
}

void PaintFloatingRoundedCard(
		QPainter &p,
		not_null<SessionController*> controller,
		not_null<QWidget*> widget,
		QRect card,
		int radius) {
	auto path = QPainterPath();
	path.addRoundedRect(card, radius, radius);
	p.save();
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setClipPath(path, Qt::IntersectClip);
		if (!PaintFloatingCardBackground(p, controller, widget, card)) {
			p.fillRect(card, st::windowBg);
		}
	}
	p.restore();
	PaintFloatingCardOutline(p, card, radius);
}

void PaintFloatingCardOutline(QPainter &p, QRect card, int radius) {
	auto hq = PainterHighQualityEnabler(p);
	const auto outline = OutlineWidth();
	const auto half = outline / 2.;
	auto color = st::windowBgActive->c;
	color.setAlphaF(color.alphaF() * kOutlineAlpha);
	p.setPen(QPen(color, outline));
	p.setBrush(Qt::NoBrush);
	p.drawRoundedRect(
		QRectF(card).marginsRemoved({ half, half, half, half }),
		radius - half,
		radius - half);
}

FloatingPanels::FloatingPanels(QWidget *parent)
: RpWidget(parent)
, _shadow(st::floatingPanelsShadow) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
	hide();

	style::PaletteChanged(
	) | rpl::on_next([=] {
		update(_decoration);
	}, lifetime());
}

void FloatingPanels::setTheme(std::shared_ptr<Ui::ChatTheme> theme) {
	if (_theme == theme) {
		return;
	}
	_theme = std::move(theme);
	_themeLifetime.destroy();
	if (_theme) {
		_theme->repaintBackgroundRequests(
		) | rpl::on_next([=] {
			parentWidget()->update();
		}, _themeLifetime);
	}
	update(_decoration);
}

void FloatingPanels::setCards(std::vector<QRect> cards) {
	if (_cards == cards) {
		return;
	}
	_cards = std::move(cards);
	const auto was = base::take(_decoration);
	_decoration = computeDecoration();
	setVisible(!_cards.empty());
	update(was + _decoration);
}

QRegion FloatingPanels::computeDecoration() const {
	if (_cards.empty()) {
		return {};
	}
	const auto radius = st::floatingPanelsRadius;
	const auto edge = int(std::ceil(OutlineWidth())) + 1;
	auto result = QRegion(rect());
	for (const auto &card : _cards) {
		result -= QRegion(card.marginsRemoved({ edge, radius, edge, radius }));
		result -= QRegion(card.marginsRemoved({ radius, edge, radius, edge }));
	}
	return result;
}

void FloatingPanels::resizeEvent(QResizeEvent *e) {
	_decoration = computeDecoration();
}

void FloatingPanels::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	for (const auto &rect : (e->region() & _decoration)) {
		paintPart(p, rect);
	}
}

void FloatingPanels::paintPart(QPainter &p, QRect rect) {
	const auto ratio = style::DevicePixelRatio();
	auto image = QImage(
		rect.size() * ratio,
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(ratio);
	image.fill(st::windowBg->c);

	auto q = QPainter(&image);
	q.translate(-rect.topLeft());
	PaintTintedWallpaper(q, _theme.get(), size(), rect);

	const auto radius = st::floatingPanelsRadius;
	const auto extend = _shadow.extend();
	for (const auto &card : _cards) {
		if (card.marginsAdded(extend).intersects(rect)) {
			_shadow.paint(q, card, radius);
		}
	}

	auto hq = PainterHighQualityEnabler(q);
	q.setPen(Qt::NoPen);
	q.setBrush(Qt::black);
	q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
	for (const auto &card : _cards) {
		if (card.intersects(rect)) {
			q.drawRoundedRect(card, radius, radius);
		}
	}
	q.setCompositionMode(QPainter::CompositionMode_SourceOver);

	const auto outline = OutlineWidth();
	auto color = st::windowBgActive->c;
	color.setAlphaF(color.alphaF() * kOutlineAlpha);
	q.setPen(QPen(color, outline));
	q.setBrush(Qt::NoBrush);
	const auto half = outline / 2.;
	for (const auto &card : _cards) {
		if (card.intersects(rect)) {
			q.drawRoundedRect(
				QRectF(card).marginsRemoved({ half, half, half, half }),
				radius - half,
				radius - half);
		}
	}
	q.end();

	p.drawImage(rect.topLeft(), image);
}

} // namespace Window
