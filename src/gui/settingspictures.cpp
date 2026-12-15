/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "settingspictures.h"

#include "glyphs.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <cmath>
#include <iterator>

namespace {

QFont scaled(QFont font, int delta, bool bold = false)
{
	font.setPointSize(qMax(1, font.pointSize() + delta));
	font.setBold(bold);
	return font;
}

/* The same nickname gets the same colour wherever it is drawn. */
QColor colourFor(const QString& name, const Qdc::Theme& t)
{
	const QColor palette[] = {t.accent, t.presenceOperator, t.success, t.star, t.danger, t.presence};
	return palette[qHash(name) % std::size(palette)];
}

QString initialOf(const QString& name)
{
	for (const QChar c : name)
		if (c.isLetterOrNumber()) return QString(c).toUpper();
	return QStringLiteral("?");
}

void avatar(QPainter& painter, const QPointF& centre, qreal radius, const QString& name, const Qdc::Theme& t)
{
	const QColor fill = colourFor(name, t);
	painter.setPen(Qt::NoPen);
	painter.setBrush(fill);
	painter.drawEllipse(centre, radius, radius);

	QFont font = painter.font();
	font.setBold(true);
	font.setPixelSize(qMax(6, int(radius)));
	painter.setFont(font);
	painter.setPen(fill.lightnessF() > 0.6 ? QColor(Qt::black) : QColor(Qt::white));
	painter.drawText(QRectF(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius),
	                 Qt::AlignCenter, initialOf(name));
}

/* An arrow up or down, centred on 'c'. */
void arrow(QPainter& painter, const QPointF& c, qreal size, bool up, const QColor& ink)
{
	const qreal d = up ? -1 : 1;
	painter.setPen(QPen(ink, qMax(1.5, size / 6), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.setBrush(Qt::NoBrush);
	painter.drawLine(QPointF(c.x(), c.y() - d * size / 2), QPointF(c.x(), c.y() + d * size / 2));
	painter.drawPolyline(QPolygonF{QPointF(c.x() - size / 3, c.y() + d * size / 6),
	                               QPointF(c.x(), c.y() + d * size / 2),
	                               QPointF(c.x() + size / 3, c.y() + d * size / 6)});
}

void folder(QPainter& painter, const QRectF& box, const QColor& ink, const QColor& fill)
{
	QPainterPath path;
	const qreal tab = box.width() * 0.4;
	path.moveTo(box.left(), box.top() + 3);
	path.quadTo(box.left(), box.top(), box.left() + 3, box.top());
	path.lineTo(box.left() + tab, box.top());
	path.lineTo(box.left() + tab + 4, box.top() + 4);
	path.lineTo(box.right() - 3, box.top() + 4);
	path.quadTo(box.right(), box.top() + 4, box.right(), box.top() + 7);
	path.lineTo(box.right(), box.bottom() - 3);
	path.quadTo(box.right(), box.bottom(), box.right() - 3, box.bottom());
	path.lineTo(box.left() + 3, box.bottom());
	path.quadTo(box.left(), box.bottom(), box.left(), box.bottom() - 3);
	path.closeSubpath();
	painter.setPen(QPen(ink, 1.8));
	painter.setBrush(fill);
	painter.drawPath(path);
}

/* A landscape, which is what a picture looks like before anybody has said what is in it. */
void landscape(QPainter& painter, const QRectF& box, const Qdc::Theme& t)
{
	painter.save();
	QPainterPath clip;
	clip.addRoundedRect(box, t.radiusMedium, t.radiusMedium);
	painter.setClipPath(clip);

	QLinearGradient sky(box.topLeft(), box.bottomLeft());
	sky.setColorAt(0, t.accent.lighter(150));
	sky.setColorAt(1, t.accent.lighter(110));
	painter.fillRect(box, sky);

	painter.setPen(Qt::NoPen);
	painter.setBrush(t.star);
	painter.drawEllipse(QPointF(box.right() - box.width() * 0.22, box.top() + box.height() * 0.3), box.height() * 0.12, box.height() * 0.12);

	painter.setBrush(t.success.darker(130));
	painter.drawPolygon(QPolygonF{QPointF(box.left(), box.bottom()),
	                              QPointF(box.left() + box.width() * 0.35, box.top() + box.height() * 0.38),
	                              QPointF(box.left() + box.width() * 0.7, box.bottom())});
	painter.setBrush(t.success);
	painter.drawPolygon(QPolygonF{QPointF(box.left() + box.width() * 0.35, box.bottom()),
	                              QPointF(box.left() + box.width() * 0.68, box.top() + box.height() * 0.55),
	                              QPointF(box.right() + 4, box.bottom())});
	painter.restore();
}

}

Qdc::ChoicePicture Qdc::sectionPicture(SectionArt art)
{
	return [art](QPainter& painter, const QRectF& box, const Theme& t) {
		const QPointF c = box.center();
		switch (art)
		{
		case SectionArt::Key:
		{
			painter.setPen(QPen(t.accent, 2.4, Qt::SolidLine, Qt::RoundCap));
			painter.setBrush(Qt::NoBrush);
			painter.drawEllipse(QPointF(c.x() - 8, c.y()), 7, 7);
			painter.drawLine(QPointF(c.x() - 1, c.y()), QPointF(c.x() + 14, c.y()));
			painter.drawLine(QPointF(c.x() + 9, c.y()), QPointF(c.x() + 9, c.y() + 6));
			painter.drawLine(QPointF(c.x() + 14, c.y()), QPointF(c.x() + 14, c.y() + 7));
			break;
		}
		case SectionArt::Folder:
		case SectionArt::Downloads:
		{
			folder(painter, QRectF(c.x() - 15, c.y() - 11, 30, 22), t.accent, t.selection);
			arrow(painter, QPointF(c.x(), c.y() + 2), 11, art == SectionArt::Folder, t.accent);
			break;
		}
		case SectionArt::Board:
			paint_glyph(painter, Glyph::Board, QRectF(c.x() - 14, c.y() - 14, 28, 28), t.accent);
			break;
		case SectionArt::Shield:
		{
			QPainterPath shield;
			shield.moveTo(c.x(), c.y() - 15);
			shield.lineTo(c.x() + 12, c.y() - 10);
			shield.quadTo(c.x() + 12, c.y() + 8, c.x(), c.y() + 15);
			shield.quadTo(c.x() - 12, c.y() + 8, c.x() - 12, c.y() - 10);
			shield.closeSubpath();
			painter.setPen(QPen(t.accent, 2));
			painter.setBrush(t.selection);
			painter.drawPath(shield);
			paint_glyph(painter, Glyph::Check, QRectF(c.x() - 7, c.y() - 7, 14, 14), t.accent);
			break;
		}
		case SectionArt::Bell:
		{
			QPainterPath bell;
			bell.moveTo(c.x() - 11, c.y() + 7);
			bell.quadTo(c.x() - 8, c.y() + 3, c.x() - 8, c.y() - 3);
			bell.cubicTo(c.x() - 8, c.y() - 14, c.x() + 8, c.y() - 14, c.x() + 8, c.y() - 3);
			bell.quadTo(c.x() + 8, c.y() + 3, c.x() + 11, c.y() + 7);
			bell.closeSubpath();
			painter.setPen(QPen(t.accent, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			painter.setBrush(t.selection);
			painter.drawPath(bell);
			painter.setBrush(t.accent);
			painter.setPen(Qt::NoPen);
			painter.drawEllipse(QPointF(c.x(), c.y() + 10), 3, 3);
			break;
		}
		}
	};
}

Qdc::SettingsPicture::SettingsPicture(int height, QWidget* parent)
	: QWidget(parent)
	, m_height(height)
{
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize Qdc::SettingsPicture::sizeHint() const
{
	return QSize(520, m_height);
}

QSize Qdc::SettingsPicture::minimumSizeHint() const
{
	return QSize(120, m_height);
}

void Qdc::SettingsPicture::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	paint(painter, theme());
}

void Qdc::SettingsPicture::changeEvent(QEvent* event)
{
	if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange
	    || event->type() == QEvent::EnabledChange)
		update();
	QWidget::changeEvent(event);
}

void Qdc::SettingsPicture::refresh()
{
	setAccessibleDescription(summary());
	update();
}

Qdc::ProfilePreview::ProfilePreview(QWidget* parent)
	: SettingsPicture(104, parent)
{
	setObjectName(QStringLiteral("profilePreview"));
	refresh();
}

void Qdc::ProfilePreview::setProfile(const QString& nickname, const QString& description, const QString& email)
{
	m_nickname = nickname;
	m_description = description;
	m_email = email;
	refresh();
}

QString Qdc::ProfilePreview::summary() const
{
	QString says = tr("Others see you as %1").arg(m_nickname);
	if (!m_description.isEmpty()) says += QStringLiteral(", ") + m_description;
	if (!m_email.isEmpty()) says += QStringLiteral(", ") + m_email;
	return says + QLatin1Char('.');
}

void Qdc::ProfilePreview::paint(QPainter& painter, const Theme& t)
{
	const QRectF all = QRectF(rect()).adjusted(1, 1, -1, -1);
	const QFont base = font();
	const QFont bold = scaled(base, 0, true);
	const QFont small = scaled(base, -1);

	/* Left: a user list with you in it. */
	const QRectF list(all.left(), all.top(), qMin(200.0, all.width() * 0.4), all.height());
	painter.setPen(QPen(t.border, 1));
	painter.setBrush(t.content);
	painter.drawRoundedRect(list, t.radiusLarge, t.radiusLarge);

	const QString others[] = {tr("aurora"), m_nickname, tr("zeppelin")};
	const qreal row = (list.height() - 8) / 3;
	for (int n = 0; n < 3; ++n)
	{
		const QRectF line(list.left() + 4, list.top() + 4 + n * row, list.width() - 8, row);
		const bool you = n == 1;
		if (you)
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(t.selection);
			painter.drawRoundedRect(line, t.radiusSmall, t.radiusSmall);
		}
		paint_glyph(painter, Glyph::Person, QRectF(line.left() + 6, line.center().y() - 7, 14, 14),
		            you ? t.accent : t.presence);
		painter.setFont(you ? bold : base);
		painter.setPen(you ? t.selectionText : t.contentMuted);
		const QRectF text(line.left() + 26, line.top(), line.width() - 30, line.height());
		painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
		                 QFontMetricsF(painter.font()).elidedText(others[n], Qt::ElideRight, text.width()));
	}

	/* Right: the card hovering over your row shows. */
	const QRectF card(list.right() + 14, all.top(), all.right() - list.right() - 14, all.height());
	painter.setPen(QPen(t.accent, 1.5));
	painter.setBrush(t.contentAlt);
	painter.drawRoundedRect(card, t.radiusLarge, t.radiusLarge);

	painter.setPen(Qt::NoPen);
	painter.setBrush(t.accent);
	painter.drawPolygon(QPolygonF{QPointF(card.left(), card.center().y() - 6),
	                              QPointF(card.left() - 7, card.center().y()),
	                              QPointF(card.left(), card.center().y() + 6)});

	const qreal radius = 24;
	const QPointF face(card.left() + 16 + radius, card.center().y());
	avatar(painter, face, radius, m_nickname, t);

	const qreal textLeft = face.x() + radius + 14;
	const qreal width = card.right() - textLeft - 12;
	const QFont name = scaled(base, 2, true);
	const QFontMetricsF nameMetrics(name);
	const QFontMetricsF smallMetrics(small);

	QStringList lines{m_description, m_email};
	lines.removeAll(QString());
	const qreal height = nameMetrics.height() + lines.size() * (smallMetrics.height() + 2);
	qreal y = card.center().y() - height / 2;

	painter.setFont(name);
	painter.setPen(t.contentText);
	painter.drawText(QRectF(textLeft, y, width, nameMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
	                 nameMetrics.elidedText(m_nickname, Qt::ElideRight, width));
	y += nameMetrics.height() + 2;

	painter.setFont(small);
	painter.setPen(t.contentMuted);
	for (const QString& line : lines)
	{
		painter.drawText(QRectF(textLeft, y, width, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
		                 smallMetrics.elidedText(line, Qt::ElideRight, width));
		y += smallMetrics.height() + 2;
	}
}

Qdc::HubPicture::HubPicture(QWidget* parent)
	: SettingsPicture(128, parent)
{
	setObjectName(QStringLiteral("localHubPicture"));
	refresh();
}

void Qdc::HubPicture::setRunning(bool running) { m_running = running; refresh(); }
void Qdc::HubPicture::setName(const QString& name) { m_name = name; refresh(); }
void Qdc::HubPicture::setCapacity(int users) { m_capacity = users; refresh(); }
void Qdc::HubPicture::setPort(quint16 port) { m_port = port; refresh(); }

QString Qdc::HubPicture::summary() const
{
	if (!m_running) return tr("%1 is not running.").arg(m_name);
	return m_port ? tr("%1 is running on port %2, for up to %3 users.").arg(m_name).arg(m_port).arg(m_capacity)
	              : tr("%1 is running, for up to %2 users.").arg(m_name).arg(m_capacity);
}

void Qdc::HubPicture::paint(QPainter& painter, const Theme& t)
{
	const QRectF all = QRectF(rect()).adjusted(1, 1, -1, -1);
	const QPointF hub(all.left() + 90, all.center().y());
	const qreal orbit = 48;

	const QColor line = m_running ? t.accent : t.border;
	const int people = 6;
	for (int n = 0; n < people; ++n)
	{
		const qreal angle = qDegreesToRadians(-90.0 + n * 360.0 / people);
		const QPointF at(hub.x() + orbit * qCos(angle), hub.y() + orbit * 0.9 * qSin(angle));

		QPen pen(line, 1.6, m_running ? Qt::SolidLine : Qt::DashLine, Qt::RoundCap);
		painter.setPen(pen);
		painter.drawLine(hub, at);

		painter.setPen(QPen(t.border, 1));
		painter.setBrush(t.content);
		painter.drawEllipse(at, 11, 11);
		paint_glyph(painter, Glyph::Person, QRectF(at.x() - 7, at.y() - 7, 14, 14),
		            m_running ? t.presence : t.contentMuted);
	}

	const QRectF tile(hub.x() - 20, hub.y() - 20, 40, 40);
	painter.setPen(QPen(m_running ? t.accent : t.border, 1.5));
	painter.setBrush(m_running ? t.selection : t.contentAlt);
	painter.drawRoundedRect(tile, t.radiusLarge, t.radiusLarge);
	paint_glyph(painter, Glyph::LocalHub, tile.adjusted(9, 9, -9, -9), m_running ? t.accent : t.contentMuted);

	const qreal left = hub.x() + orbit + 34;
	const qreal width = all.right() - left;
	const QFont name = scaled(font(), 2, true);
	const QFont small = scaled(font(), -1);
	const QFontMetricsF nameMetrics(name);
	const QFontMetricsF smallMetrics(small);

	qreal y = all.center().y() - (nameMetrics.height() + 2 * smallMetrics.height() + 10) / 2;
	painter.setFont(name);
	painter.setPen(m_running ? t.contentText : t.contentMuted);
	painter.drawText(QRectF(left, y, width, nameMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
	                 nameMetrics.elidedText(m_name, Qt::ElideRight, width));
	y += nameMetrics.height() + 4;

	/* A pill saying whether it runs. */
	const QString state = m_running ? tr("Running") : tr("Off");
	const qreal pillWidth = smallMetrics.horizontalAdvance(state) + 22;
	const QRectF pill(left, y, pillWidth, smallMetrics.height() + 4);
	painter.setPen(Qt::NoPen);
	painter.setBrush(m_running ? t.success : t.contentAlt);
	painter.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
	painter.setBrush(m_running ? t.content : t.contentMuted);
	painter.drawEllipse(QPointF(pill.left() + 9, pill.center().y()), 3, 3);
	painter.setFont(small);
	painter.setPen(m_running ? t.content : t.contentMuted);
	painter.drawText(pill.adjusted(15, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, state);
	y += pill.height() + 6;

	painter.setPen(t.contentMuted);
	const QString detail = m_running
		? (m_port ? tr("Port %1 · up to %2 users").arg(m_port).arg(m_capacity) : tr("Up to %1 users").arg(m_capacity))
		: tr("Turn it on below");
	painter.drawText(QRectF(left, y, width, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
	                 smallMetrics.elidedText(detail, Qt::ElideRight, width));
}

namespace {

constexpr int MOST_SEATS = 10;

}

Qdc::SeatsPicture::SeatsPicture(Kind kind, QWidget* parent)
	: SettingsPicture(34, parent)
	, m_kind(kind)
{
	setObjectName(kind == Kind::Uploads ? QStringLiteral("uploadSeats") : QStringLiteral("downloadSeats"));
	refresh();
}

void Qdc::SeatsPicture::setCount(int count)
{
	m_count = count;
	refresh();
}

QString Qdc::SeatsPicture::summary() const
{
	if (m_kind == Kind::Uploads)
		return m_count ? tr("Up to %n people can download from you at once.", nullptr, m_count)
		               : tr("Anybody who asks can download from you at once.");
	return tr("Up to %n downloads run at once.", nullptr, m_count);
}

void Qdc::SeatsPicture::paint(QPainter& painter, const Theme& t)
{
	const bool upload = m_kind == Kind::Uploads;
	const QColor ink = upload ? t.accent : t.success;
	const qreal size = height() - 6;
	const qreal step = size + 6;

	if (!m_count)
	{
		const QRectF seat(1, 3, size, size);
		painter.setPen(QPen(ink, 1.5));
		painter.setBrush(t.selection);
		painter.drawRoundedRect(seat, t.radiusMedium, t.radiusMedium);
		QFont big = font();
		big.setPixelSize(int(size * 0.7));
		big.setBold(true);
		painter.setFont(big);
		painter.drawText(seat, Qt::AlignCenter, QStringLiteral("∞"));
		return;
	}

	const int shown = qMin(m_count, MOST_SEATS);
	for (int n = 0; n < shown; ++n)
	{
		const QRectF seat(1 + n * step, 3, size, size);
		painter.setPen(QPen(ink, 1.5));
		painter.setBrush(t.selection);
		painter.drawRoundedRect(seat, t.radiusMedium, t.radiusMedium);
		arrow(painter, seat.center(), size * 0.55, upload, ink);
	}

	if (m_count > shown)
	{
		painter.setFont(scaled(font(), 0, true));
		painter.setPen(t.contentMuted);
		painter.drawText(QRectF(1 + shown * step, 0, 80, height()), Qt::AlignLeft | Qt::AlignVCenter,
		                 QStringLiteral("+%1").arg(m_count - shown));
	}
}

namespace {

/* The dial's span, from a trickle to more than a fast line carries, on a scale of powers. */
constexpr double DIAL_LOW = 16.0 * 1024;
constexpr double DIAL_HIGH = 1024.0 * 1024 * 1024;
constexpr int DIAL_HEIGHT = 136;

double dialFraction(double rate)
{
	if (rate <= DIAL_LOW) return 0.02;
	return qBound(0.02, std::log(rate / DIAL_LOW) / std::log(DIAL_HIGH / DIAL_LOW), 1.0);
}

QString rateText(quint64 rate)
{
	/* Whole figures where the limit was given in whole units, which is how the field takes it. */
	quint64 unit = 1;
	while (rate >= unit * 1024 && unit < quint64(1) << 30) unit *= 1024;
	const int precision = rate % unit == 0 ? 0 : 1;
	return QCoreApplication::translate("Qdc::SpeedDial", "%1/s")
		.arg(QLocale().formattedDataSize(qint64(rate), precision));
}

}

Qdc::SpeedDial::SpeedDial(bool upload, QWidget* parent)
	: SettingsPicture(DIAL_HEIGHT, parent)
	, m_upload(upload)
{
	setObjectName(upload ? QStringLiteral("uploadDial") : QStringLiteral("downloadDial"));
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	refresh();
}

QSize Qdc::SpeedDial::sizeHint() const
{
	return QSize(200, DIAL_HEIGHT);
}

void Qdc::SpeedDial::setLimit(quint64 bytesPerSecond)
{
	m_limit = bytesPerSecond;
	refresh();
}

void Qdc::SpeedDial::setCurrent(quint64 bytesPerSecond)
{
	if (m_current == bytesPerSecond) return;
	m_current = bytesPerSecond;
	update();
}

QString Qdc::SpeedDial::summary() const
{
	if (!m_limit) return m_upload ? tr("Uploads are not limited.") : tr("Downloads are not limited.");
	return m_upload ? tr("Uploads together go no faster than %1.").arg(rateText(m_limit))
	                : tr("Downloads together go no faster than %1.").arg(rateText(m_limit));
}

void Qdc::SpeedDial::paint(QPainter& painter, const Theme& t)
{
	const qreal radius = qMin(width() / 2.0 - 12, 78.0);
	const QPointF centre(width() / 2.0, 12 + radius);
	const QRectF ring(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius);
	const qreal thickness = 10;

	QPen track(t.border, thickness, Qt::SolidLine, Qt::RoundCap);
	painter.setPen(track);
	painter.drawArc(ring, 180 * 16, -180 * 16);

	const QColor ink = m_upload ? t.accent : t.success;
	const double fraction = m_limit ? dialFraction(double(m_limit)) : 1.0;
	QColor open = ink;
	open.setAlphaF(0.35);
	QPen filled(m_limit ? ink : open, thickness, Qt::SolidLine, Qt::RoundCap);
	painter.setPen(filled);
	painter.drawArc(ring, 180 * 16, -int(180 * 16 * fraction));

	/* Ticks at each thousandfold step, so a figure has something to sit against. */
	painter.setPen(QPen(t.contentMuted, 1));
	for (double at = DIAL_LOW * 64; at < DIAL_HIGH; at *= 16)
	{
		const qreal angle = M_PI * (1.0 - dialFraction(at));
		const QPointF dir(qCos(angle), -qSin(angle));
		painter.drawLine(centre + dir * (radius - thickness), centre + dir * (radius - thickness - 5));
	}

	/* What moves now, on a thin track inside the limit's. */
	if (m_current && *m_current)
	{
		const qreal inset = thickness / 2 + 5;
		const QRectF inner = ring.adjusted(inset, inset, -inset, -inset);
		QColor moving = ink;
		moving.setAlphaF(0.75);
		painter.setPen(QPen(moving, 4, Qt::SolidLine, Qt::RoundCap));
		painter.drawArc(inner, 180 * 16, -int(180 * 16 * dialFraction(double(*m_current))));
	}

	if (m_limit)
	{
		const qreal angle = M_PI * (1.0 - fraction);
		const QPointF tip = centre + QPointF(qCos(angle), -qSin(angle)) * (radius - thickness - 6);
		painter.setPen(QPen(t.contentText, 2.5, Qt::SolidLine, Qt::RoundCap));
		painter.drawLine(centre, tip);
		painter.setPen(Qt::NoPen);
		painter.setBrush(t.contentText);
		painter.drawEllipse(centre, 4.5, 4.5);
	}

	arrow(painter, QPointF(centre.x(), centre.y() - radius * 0.55), 14, m_upload, ink);

	const QFont figure = scaled(font(), 1, true);
	painter.setFont(figure);
	painter.setPen(m_limit ? t.contentText : t.contentMuted);
	const QString text = m_limit ? rateText(m_limit) : tr("No limit");
	const QFontMetricsF figureMetrics(figure);
	painter.drawText(QRectF(0, centre.y() + 4, width(), figureMetrics.height()),
	                 Qt::AlignHCenter | Qt::AlignTop, text);

	if (m_current)
	{
		painter.setFont(scaled(font(), -1));
		painter.setPen(t.contentMuted);
		painter.drawText(QRectF(0, centre.y() + 6 + figureMetrics.height(), width(), height()),
		                 Qt::AlignHCenter | Qt::AlignTop,
		                 *m_current ? tr("now %1").arg(rateText(*m_current)) : tr("nothing moving"));
	}
}

Qdc::ChatPicturePreview::ChatPicturePreview(QWidget* parent)
	: SettingsPicture(96, parent)
{
	setObjectName(QStringLiteral("chatPicturePreview"));
	refresh();
}

void Qdc::ChatPicturePreview::setFetching(bool fetching)
{
	m_fetching = fetching;
	refresh();
}

QString Qdc::ChatPicturePreview::summary() const
{
	return m_fetching ? tr("A picture sent in chat shows as it arrives.")
	                  : tr("A picture sent in chat waits for you to fetch it.");
}

void Qdc::ChatPicturePreview::paint(QPainter& painter, const Theme& t)
{
	const QString sender = tr("aurora");
	const QPointF face(18, 18);
	avatar(painter, face, 14, sender, t);

	const QFont bold = scaled(font(), 0, true);
	const QFont small = scaled(font(), -1);
	painter.setFont(bold);
	painter.setPen(t.contentText);
	painter.drawText(QRectF(40, 4, 200, 18), Qt::AlignLeft | Qt::AlignVCenter, sender);
	painter.setFont(font());
	painter.setPen(t.contentText);
	painter.drawText(QRectF(40 + QFontMetricsF(bold).horizontalAdvance(sender) + 8, 4, 300, 18),
	                 Qt::AlignLeft | Qt::AlignVCenter, tr("the view from the top"));

	const QRectF frame(40, 28, 120, height() - 30);
	if (m_fetching)
	{
		landscape(painter, frame, t);
		return;
	}

	QPen dashed(t.border, 1.5, Qt::DashLine);
	painter.setPen(dashed);
	painter.setBrush(t.contentAlt);
	painter.drawRoundedRect(frame, t.radiusMedium, t.radiusMedium);
	arrow(painter, QPointF(frame.center().x(), frame.center().y() - 8), 16, false, t.accent);
	painter.setFont(small);
	painter.setPen(t.accent);
	painter.drawText(frame.adjusted(4, 0, -4, -6), Qt::AlignHCenter | Qt::AlignBottom, tr("Click to fetch"));
}

Qdc::NotificationPreview::NotificationPreview(QWidget* parent)
	: SettingsPicture(92, parent)
{
	setObjectName(QStringLiteral("notificationPreview"));
	refresh();
}

void Qdc::NotificationPreview::setDesktop(bool on) { m_desktop = on; refresh(); }
void Qdc::NotificationPreview::setShowText(bool on) { m_showText = on; refresh(); }
void Qdc::NotificationPreview::setSound(bool on) { m_sound = on; refresh(); }
void Qdc::NotificationPreview::setAttention(bool on) { m_attention = on; refresh(); }

QString Qdc::NotificationPreview::summary() const
{
	QStringList ways;
	if (m_desktop) ways << (m_showText ? tr("a notification with what was said") : tr("a notification saying who, and where"));
	if (m_sound) ways << tr("the alert sound");
	if (m_attention) ways << tr("the taskbar asking for attention");
	if (ways.isEmpty()) return tr("Nothing tells you.");
	return tr("You are told by %1.").arg(QLocale().createSeparatedList(ways));
}

void Qdc::NotificationPreview::paint(QPainter& painter, const Theme& t)
{
	const QRectF toast(1, 1, qMin(340.0, width() - 110.0), height() - 2);
	painter.setPen(m_desktop ? QPen(t.border, 1) : QPen(t.border, 1.2, Qt::DashLine));
	painter.setBrush(m_desktop ? t.contentAlt : t.content);
	painter.drawRoundedRect(toast, t.radiusLarge, t.radiusLarge);

	const QFont bold = scaled(font(), 0, true);
	const QFont small = scaled(font(), -1);

	if (!m_desktop)
	{
		painter.setFont(small);
		painter.setPen(t.contentMuted);
		painter.drawText(toast, Qt::AlignCenter, tr("No notification on the desktop"));
	}
	else
	{
		const QRectF icon(toast.left() + 12, toast.top() + 14, 30, 30);
		painter.setPen(Qt::NoPen);
		painter.setBrush(t.accent);
		painter.drawRoundedRect(icon, t.radiusMedium, t.radiusMedium);
		paint_glyph(painter, Glyph::Hubs, icon.adjusted(6, 6, -6, -6), t.accentText);

		const qreal left = icon.right() + 12;
		const qreal width = toast.right() - left - 10;
		painter.setFont(small);
		painter.setPen(t.contentMuted);
		painter.drawText(QRectF(left, toast.top() + 10, width, 16), Qt::AlignLeft | Qt::AlignVCenter, tr("QuickDC · now"));
		painter.setFont(bold);
		painter.setPen(t.contentText);
		painter.drawText(QRectF(left, toast.top() + 28, width, 18), Qt::AlignLeft | Qt::AlignVCenter,
		                 tr("aurora, in a private message"));
		painter.setFont(font());
		painter.setPen(m_showText ? t.contentText : t.contentMuted);
		const QString body = m_showText ? tr("Are you sharing the whole series?") : tr("Open QuickDC to read it.");
		painter.drawText(QRectF(left, toast.top() + 48, width, 34), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
		                 QFontMetricsF(font()).elidedText(body, Qt::ElideRight, width * 2));
	}

	/* What else happens, lit or not, to the right of it. */
	const qreal x = toast.right() + 22;
	const auto badge = [&](qreal y, bool on, const QString& word, auto&& draw) {
		const QColor ink = on ? t.accent : t.border;
		draw(QPointF(x + 10, y + 10), ink);
		painter.setFont(small);
		painter.setPen(on ? t.contentText : t.contentMuted);
		painter.drawText(QRectF(x + 26, y, 120, 20), Qt::AlignLeft | Qt::AlignVCenter, word);
	};

	badge(16, m_sound, tr("Sound"), [&painter](const QPointF& c, const QColor& ink) {
		painter.setPen(Qt::NoPen);
		painter.setBrush(ink);
		painter.drawPolygon(QPolygonF{c + QPointF(-8, -3), c + QPointF(-4, -3), c + QPointF(1, -8),
		                              c + QPointF(1, 8), c + QPointF(-4, 3), c + QPointF(-8, 3)});
		painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
		painter.setBrush(Qt::NoBrush);
		painter.drawArc(QRectF(c.x() - 3, c.y() - 5, 10, 10), -50 * 16, 100 * 16);
		painter.drawArc(QRectF(c.x() - 5, c.y() - 9, 18, 18), -50 * 16, 100 * 16);
	});

	badge(52, m_attention,
#ifdef Q_OS_MACOS
	      tr("Dock"),
#else
	      tr("Taskbar"),
#endif
	      [&painter](const QPointF& c, const QColor& ink) {
		painter.setPen(QPen(ink, 1.6));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(QRectF(c.x() - 9, c.y() + 1, 18, 7), 2, 2);
		painter.setPen(Qt::NoPen);
		painter.setBrush(ink);
		painter.drawRoundedRect(QRectF(c.x() - 4, c.y() - 9, 8, 8), 2, 2);
		painter.setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap));
		painter.drawLine(c + QPointF(-8, -8), c + QPointF(-6, -6));
		painter.drawLine(c + QPointF(8, -8), c + QPointF(6, -6));
	});
}

Qdc::UpdatePicture::UpdatePicture(QWidget* parent)
	: SettingsPicture(64, parent)
{
	setObjectName(QStringLiteral("updatePicture"));
	setFixedSize(64, 64);
	refresh();
}

QSize Qdc::UpdatePicture::sizeHint() const
{
	return QSize(64, 64);
}

void Qdc::UpdatePicture::setState(UpdateBridge::State state)
{
	m_state = state;
	refresh();
}

QString Qdc::UpdatePicture::summary() const
{
	using State = UpdateBridge::State;
	switch (m_state)
	{
	case State::Idle:     return tr("Not checked yet");
	case State::Checking: return tr("Checking");
	case State::Current:  return tr("Up to date");
	case State::Fetching: return tr("Downloading");
	case State::Ready:    return tr("Ready to restart");
	case State::Failed:   return tr("Could not check");
	}
	return QString();
}

void Qdc::UpdatePicture::paint(QPainter& painter, const Theme& t)
{
	using State = UpdateBridge::State;
	const QRectF circle = QRectF(rect()).adjusted(3, 3, -3, -3);
	const QPointF c = circle.center();

	QColor fill = t.contentAlt;
	QColor ink = t.contentMuted;
	switch (m_state)
	{
	case State::Current:  fill = t.success; ink = t.content; break;
	case State::Checking:
	case State::Fetching: fill = t.selection; ink = t.accent; break;
	case State::Ready:    fill = t.notification; ink = t.notificationText; break;
	case State::Failed:   fill = t.danger; ink = t.content; break;
	case State::Idle:     break;
	}

	painter.setPen(Qt::NoPen);
	painter.setBrush(fill);
	painter.drawEllipse(circle);

	const QRectF mark(c.x() - 15, c.y() - 15, 30, 30);
	switch (m_state)
	{
	case State::Current:
		paint_glyph(painter, Glyph::Check, mark, ink);
		break;
	case State::Checking:
	case State::Ready:
		paint_glyph(painter, Glyph::Update, mark, ink);
		break;
	case State::Fetching:
		arrow(painter, c, 26, false, ink);
		break;
	case State::Failed:
		paint_glyph(painter, Glyph::Close, mark.adjusted(3, 3, -3, -3), ink);
		break;
	case State::Idle:
		painter.setPen(QPen(ink, 2.4, Qt::SolidLine, Qt::RoundCap));
		painter.setBrush(Qt::NoBrush);
		painter.drawEllipse(c, 13, 13);
		painter.drawLine(c, c + QPointF(0, -8));
		painter.drawLine(c, c + QPointF(6, 3));
		break;
	}
}
