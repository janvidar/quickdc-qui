/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "themepicker.h"

#include "glyphs.h"

#include <QButtonGroup>
#include <QEvent>
#include <QGridLayout>
#include <QPainter>
#include <QPainterPath>

namespace {

constexpr int COLUMNS = 3;
constexpr int CARD_WIDTH = 184;
constexpr int MINIATURE_HEIGHT = 116;
constexpr int LABEL_HEIGHT = 28;
constexpr int PADDING = 6;

/** A line of text in miniature: a rounded bar of the ink it would be written in. */
void bar(QPainter& painter, qreal x, qreal y, qreal width, const QColor& ink)
{
	painter.setBrush(ink);
	painter.drawRoundedRect(QRectF(x, y, width, 3.5), 1.75, 1.75);
}

}

Qdc::ThemeSwatch::ThemeSwatch(const Theme& scheme, QWidget* parent)
	: QAbstractButton(parent)
	, m_scheme(scheme)
{
	setCheckable(true);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setObjectName(QStringLiteral("themeSwatch"));
	setScheme(scheme);
}

void Qdc::ThemeSwatch::setScheme(const Theme& scheme)
{
	m_scheme = scheme;
	setText(scheme.name);
	setAccessibleName(scheme.name);
	setToolTip(scheme.name);
	update();
}

QSize Qdc::ThemeSwatch::sizeHint() const
{
	return QSize(CARD_WIDTH, MINIATURE_HEIGHT + LABEL_HEIGHT + 2 * PADDING);
}

void Qdc::ThemeSwatch::changeEvent(QEvent* event)
{
	/* The ring and the label are in the theme in force, which a switch changes under us. */
	if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
	QAbstractButton::changeEvent(event);
}

void Qdc::ThemeSwatch::enterEvent(QEnterEvent* event)
{
	m_hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void Qdc::ThemeSwatch::leaveEvent(QEvent* event)
{
	m_hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void Qdc::ThemeSwatch::paintMiniature(QPainter& painter, const QRectF& box) const
{
	const Theme& t = m_scheme;
	painter.setPen(Qt::NoPen);

	QPainterPath outline;
	outline.addRoundedRect(box, 8, 8);
	painter.save();
	painter.setClipPath(outline);

	painter.fillRect(box, t.frame);

	/* The rail: three destinations, the second one current. */
	const qreal railWidth = 20;
	for (int n = 0; n < 3; ++n)
	{
		const QRectF spot(box.left() + 5, box.top() + 10 + n * 16, 10, 10);
		painter.setBrush(n == 1 ? t.railActive : t.railText);
		painter.drawRoundedRect(n == 1 ? spot.adjusted(-2, -2, 2, 2) : spot.adjusted(2, 2, -2, -2), 3, 3);
	}

	/* The sidebar: a heading, a few hubs, one of them open. */
	const QRectF sidebar(box.left() + railWidth, box.top(), 40, box.height());
	painter.fillRect(sidebar, t.sidebar);
	bar(painter, sidebar.left() + 6, sidebar.top() + 9, 18, t.sidebarHeading);
	for (int n = 0; n < 4; ++n)
	{
		const qreal y = sidebar.top() + 20 + n * 12;
		if (n == 0)
		{
			painter.setBrush(t.sidebarActive);
			painter.drawRoundedRect(QRectF(sidebar.left() + 3, y - 3, sidebar.width() - 6, 10), 3, 3);
		}
		bar(painter, sidebar.left() + 7, y, n == 2 ? 20 : 26, n == 0 ? t.sidebarTextActive : t.sidebarText);
	}

	/* The content: a conversation with a notice in it, a muted timestamp, an accent button. */
	const QRectF content = QRectF(sidebar.right(), box.top() + 5, box.right() - sidebar.right() - 5,
	                              box.height() - 10);
	painter.setBrush(t.content);
	painter.drawRoundedRect(content, 5, 5);

	const qreal left = content.left() + 7;
	const qreal width = content.width() - 14;

	painter.setBrush(t.notice);
	painter.drawRoundedRect(QRectF(left - 3, content.top() + 6, width + 6, 10), 2, 2);
	bar(painter, left, content.top() + 9.5, width * 0.6, t.noticeText);

	const qreal lines[][2] = {{0.70, 0.45}, {0.55, 0.80}, {0.62, 0.35}};
	for (int n = 0; n < 3; ++n)
	{
		const qreal y = content.top() + 24 + n * 17;
		painter.setBrush(n == 1 ? t.presenceOperator : t.presence);
		painter.drawEllipse(QRectF(left, y - 1, 6, 6));
		bar(painter, left + 9, y, width * 0.22, t.contentMuted);
		bar(painter, left + 9, y + 6, width * lines[n][0], t.contentText);
	}

	painter.setBrush(t.contentAlt);
	painter.drawRoundedRect(QRectF(left - 3, content.bottom() - 17, width - 22, 12), 3, 3);
	painter.setBrush(t.accent);
	painter.drawRoundedRect(QRectF(content.right() - 27, content.bottom() - 17, 20, 12), 3, 3);
	bar(painter, content.right() - 23, content.bottom() - 12.75, 12, t.accentText);

	painter.setBrush(t.star);
	painter.drawEllipse(QRectF(content.right() - 12, content.top() + 26, 5, 5));

	painter.restore();

	painter.setPen(QPen(t.border.darker(t.contentIsDark() ? 60 : 115), 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
}

void Qdc::ThemeSwatch::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);

	const Theme& shown = theme();
	const QRectF card = QRectF(rect()).adjusted(1, 1, -1, -1);

	if (isChecked() || m_hovered || hasFocus())
	{
		painter.setPen(QPen(isChecked() ? shown.accent : shown.border, isChecked() ? 2 : 1));
		painter.setBrush(isChecked() ? shown.selection : shown.contentAlt);
		painter.drawRoundedRect(card, shown.radiusLarge, shown.radiusLarge);
	}

	const QRectF miniature(card.left() + PADDING, card.top() + PADDING,
	                       card.width() - 2 * PADDING, MINIATURE_HEIGHT);
	paintMiniature(painter, miniature);

	const QRectF label(miniature.left(), miniature.bottom(), miniature.width(), LABEL_HEIGHT);
	QFont font = painter.font();
	font.setBold(isChecked());
	painter.setFont(font);
	painter.setPen(isChecked() ? shown.selectionText : shown.contentText);

	if (isChecked())
	{
		const qreal size = 14;
		const QFontMetricsF metrics(font);
		const qreal textWidth = metrics.horizontalAdvance(text());
		const qreal start = label.center().x() - (textWidth + size + 4) / 2;
		paint_glyph(painter, Glyph::Check, QRectF(start, label.center().y() - size / 2, size, size),
		            shown.accent);
		painter.setPen(shown.selectionText);
		painter.drawText(QRectF(start + size + 4, label.top(), textWidth + 2, label.height()),
		                 Qt::AlignVCenter | Qt::AlignLeft, text());
	}
	else
	{
		painter.drawText(label, Qt::AlignCenter, text());
	}
}

Qdc::ThemePicker::ThemePicker(QWidget* parent)
	: QWidget(parent)
	, m_grid(new QGridLayout(this))
	, m_group(new QButtonGroup(this))
{
	setObjectName(QStringLiteral("appearanceTheme"));
	m_grid->setContentsMargins(0, 0, 0, 0);
	m_grid->setSpacing(8);
	m_group->setExclusive(true);

	connect(m_group, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* button) {
		emit chosen(static_cast<ThemeSwatch*>(button)->scheme().name);
	});
}

void Qdc::ThemePicker::setThemes(const QList<Theme>& themes)
{
	QStringList had;
	for (const ThemeSwatch* swatch : m_swatches) had << swatch->scheme().name;
	QStringList have;
	for (const Theme& scheme : themes) have << scheme.name;

	if (had == have)
	{
		for (int n = 0; n < themes.size(); ++n) m_swatches[n]->setScheme(themes[n]);
		return;
	}

	const QString was = current();
	qDeleteAll(m_swatches);
	m_swatches.clear();

	for (int n = 0; n < themes.size(); ++n)
	{
		ThemeSwatch* swatch = new ThemeSwatch(themes[n], this);
		m_group->addButton(swatch);
		m_grid->addWidget(swatch, n / COLUMNS, n % COLUMNS);
		m_swatches << swatch;
	}

	setCurrent(was);
}

void Qdc::ThemePicker::setCurrent(const QString& name)
{
	for (ThemeSwatch* swatch : m_swatches)
		if (swatch->scheme().name == name) swatch->setChecked(true);
}

QString Qdc::ThemePicker::current() const
{
	for (const ThemeSwatch* swatch : m_swatches)
		if (swatch->isChecked()) return swatch->scheme().name;
	return QString();
}
