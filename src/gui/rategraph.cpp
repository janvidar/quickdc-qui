/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "rategraph.h"

#include "theme.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLinearGradient>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace {

/* Gaps up to this long are bridged; past it, nothing was moving. */
constexpr qint64 BRIDGE_SECONDS = 5;

constexpr int GRAPH_HEIGHT = 184;
constexpr int LEGEND_WIDTH = 200;
constexpr quint64 KIB = 1024;

QString rateText(quint64 rate)
{
	quint64 unit = 1;
	while (rate >= unit * 1024 && unit < quint64(1) << 30) unit *= 1024;
	const int precision = rate % unit == 0 ? 0 : 1;
	return QCoreApplication::translate("Qdc::RateGraph", "%1/s")
		.arg(QLocale().formattedDataSize(qint64(rate), precision));
}

/* A power of two of a binary unit, so the lines between fall on round figures. */
quint64 niceCeiling(quint64 rate)
{
	quint64 top = 16 * KIB;
	while (top < rate) top *= 2;
	return top;
}

QFont scaled(QFont font, int delta, bool bold = false)
{
	font.setPointSize(qMax(1, font.pointSize() + delta));
	font.setBold(bold);
	return font;
}

QString agoText(int seconds)
{
	if (seconds <= 0) return QCoreApplication::translate("Qdc::RateGraph", "now");
	if (seconds < 60) return QCoreApplication::translate("Qdc::RateGraph", "%1 s ago").arg(seconds);
	return QCoreApplication::translate("Qdc::RateGraph", "%1:%2 ago")
		.arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

}

Qdc::RateHistory::RateHistory(int seconds)
	: m_span(qMax(2, seconds))
	, m_samples(m_span)
{
}

void Qdc::RateHistory::add(qint64 ms, quint64 down, quint64 up)
{
	const qint64 second = ms / 1000;

	if (m_second && second <= *m_second)
	{
		Sample& last = m_samples.last();
		last.down = std::max(last.down, down);
		last.up = std::max(last.up, up);
		return;
	}

	const qint64 gap = m_second ? second - *m_second : m_span;
	const Sample before = m_samples.last();
	const Sample now{down, up};

	if (gap >= m_span)
	{
		m_samples.fill(Sample{});
	}
	else
	{
		m_samples.remove(0, int(gap));
		for (qint64 step = 1; step < gap; ++step)
		{
			Sample between;
			if (gap <= BRIDGE_SECONDS)
			{
				between.down = before.down + (qint64(down) - qint64(before.down)) * step / gap;
				between.up = before.up + (qint64(up) - qint64(before.up)) * step / gap;
			}
			m_samples.append(between);
		}
		m_samples.append(now);
	}

	m_samples.last() = now;
	m_second = second;
}

quint64 Qdc::RateHistory::peak(bool upload) const
{
	quint64 most = 0;
	for (const Sample& s : m_samples) most = std::max(most, upload ? s.up : s.down);
	return most;
}

quint64 Qdc::RateHistory::total(bool upload) const
{
	quint64 sum = 0;
	for (const Sample& s : m_samples) sum += upload ? s.up : s.down;
	return sum;
}

Qdc::RateGraph::RateGraph(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("rateGraph"));
	setMouseTracking(true);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	changed();
}

QSize Qdc::RateGraph::sizeHint() const
{
	return QSize(600, GRAPH_HEIGHT);
}

QSize Qdc::RateGraph::minimumSizeHint() const
{
	return QSize(LEGEND_WIDTH + 160, GRAPH_HEIGHT);
}

void Qdc::RateGraph::add(qint64 ms, quint64 down, quint64 up)
{
	m_history.add(ms, down, up);
	changed();
}

void Qdc::RateGraph::advance(qint64 ms)
{
	m_history.advance(ms);
	changed();
}

void Qdc::RateGraph::setLimits(quint64 down, quint64 up)
{
	if (down == m_downLimit && up == m_upLimit) return;
	m_downLimit = down;
	m_upLimit = up;
	changed();
}

QString Qdc::RateGraph::summary() const
{
	const RateHistory::Sample now = m_history.samples().last();
	const QString down = now.down ? tr("Downloading at %1").arg(rateText(now.down)) : tr("Nothing downloading");
	const QString up = now.up ? tr("uploading at %1").arg(rateText(now.up)) : tr("nothing uploading");
	return tr("%1, %2; at most %3 down and %4 up in the last %5 minutes.")
		.arg(down, up, rateText(m_history.peak(false)), rateText(m_history.peak(true)))
		.arg(m_history.span() / 60);
}

void Qdc::RateGraph::changed()
{
	setAccessibleDescription(summary());
	update();
}

QRectF Qdc::RateGraph::plotArea() const
{
	const qreal labels = QFontMetricsF(scaled(font(), -1)).height();
	return QRectF(LEGEND_WIDTH, 14, width() - LEGEND_WIDTH - 16, height() - 20 - labels);
}

void Qdc::RateGraph::paintEvent(QPaintEvent*)
{
	const Theme& t = theme();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);

	const QVector<RateHistory::Sample>& samples = m_history.samples();
	const RateHistory::Sample now = samples.last();
	const QFont small = scaled(font(), -1);
	const QFont figure = scaled(font(), 4, true);

	/* The legend: each direction's colour, how fast it goes now, and what it did lately. */
	const auto legend = [&](qreal top, bool upload) {
		const QColor ink = upload ? t.accent : t.success;
		painter.setPen(Qt::NoPen);
		painter.setBrush(ink);
		painter.drawRoundedRect(QRectF(14, top + 5, 10, 10), 3, 3);

		painter.setFont(scaled(font(), 0, true));
		painter.setPen(t.contentText);
		painter.drawText(QRectF(32, top, LEGEND_WIDTH - 40, 20), Qt::AlignLeft | Qt::AlignVCenter,
		                 upload ? tr("Upload") : tr("Download"));

		const quint64 rate = upload ? now.up : now.down;
		painter.setFont(figure);
		painter.setPen(rate ? t.contentText : t.contentMuted);
		const qreal figureHeight = QFontMetricsF(figure).height();
		painter.drawText(QRectF(32, top + 20, LEGEND_WIDTH - 40, figureHeight),
		                 Qt::AlignLeft | Qt::AlignVCenter, rate ? rateText(rate) : tr("idle"));

		painter.setFont(small);
		painter.setPen(t.contentMuted);
		const quint64 moved = m_history.total(upload);
		const qreal line = QFontMetricsF(small).height();
		const QString first = moved ? tr("peak %1").arg(rateText(m_history.peak(upload)))
		                            : tr("nothing in %1 min").arg(m_history.span() / 60);
		painter.drawText(QRectF(32, top + 20 + figureHeight, LEGEND_WIDTH - 40, line),
		                 Qt::AlignLeft | Qt::AlignVCenter, first);
		if (moved)
		{
			painter.drawText(QRectF(32, top + 20 + figureHeight + line, LEGEND_WIDTH - 40, line),
			                 Qt::AlignLeft | Qt::AlignVCenter,
			                 tr("%1 in %2 min").arg(QLocale().formattedDataSize(qint64(moved), 1))
			                                   .arg(m_history.span() / 60));
		}
	};

	const qreal half = (height() - 12) / 2.0;
	legend(8, false);
	legend(8 + half, true);

	const QRectF plot = plotArea();
	if (plot.width() < 20) return;

	/* A limit counts toward the scale while nothing moves or it is near what does, so a far one does not flatten the curves. */
	const quint64 peak = std::max(m_history.peak(false), m_history.peak(true));
	quint64 highest = peak;
	for (quint64 limit : {m_downLimit, m_upLimit})
		if (limit && (!peak || limit <= peak * 4)) highest = std::max(highest, limit);
	const quint64 top = niceCeiling(highest + highest / 10);

	const qreal step = plot.width() / (samples.size() - 1);
	const auto x = [&](int i) { return plot.left() + i * step; };
	const auto y = [&](quint64 rate) { return plot.bottom() - plot.height() * double(rate) / double(top); };

	/* Quarter lines across, the half and the top labelled; a line a minute down. */
	painter.setFont(small);
	for (int q = 1; q <= 4; ++q)
	{
		const quint64 rate = top * q / 4;
		painter.setPen(QPen(t.border, 1));
		painter.drawLine(QPointF(plot.left(), y(rate)), QPointF(plot.right(), y(rate)));
		if (q % 2 == 0)
		{
			painter.setPen(t.contentMuted);
			painter.drawText(QRectF(plot.left() + 4, y(rate), plot.width(), 16),
			                 Qt::AlignLeft | Qt::AlignTop, rateText(rate));
		}
	}
	painter.setPen(QPen(t.border, 1, Qt::DotLine));
	for (int s = 60; s < samples.size(); s += 60)
		painter.drawLine(QPointF(x(samples.size() - 1 - s), plot.top()), QPointF(x(samples.size() - 1 - s), plot.bottom()));
	painter.setPen(QPen(t.contentMuted, 1));
	painter.drawLine(plot.bottomLeft(), plot.bottomRight());

	painter.setPen(t.contentMuted);
	const QRectF axis(plot.left(), plot.bottom() + 2, plot.width(), height() - plot.bottom() - 2);
	painter.drawText(axis, Qt::AlignLeft | Qt::AlignTop, tr("%1 min ago").arg(m_history.span() / 60));
	painter.drawText(axis, Qt::AlignRight | Qt::AlignTop, tr("now"));

	const auto curve = [&](bool upload) {
		const QColor ink = upload ? t.accent : t.success;
		QPainterPath line;
		for (int i = 0; i < samples.size(); ++i)
		{
			const QPointF at(x(i), y(upload ? samples[i].up : samples[i].down));
			if (i == 0) line.moveTo(at); else line.lineTo(at);
		}

		QPainterPath area = line;
		area.lineTo(plot.bottomRight());
		area.lineTo(plot.bottomLeft());
		area.closeSubpath();

		QLinearGradient fill(plot.topLeft(), plot.bottomLeft());
		QColor strong = ink, faint = ink;
		strong.setAlphaF(0.35);
		faint.setAlphaF(0.04);
		fill.setColorAt(0, strong);
		fill.setColorAt(1, faint);
		painter.setPen(Qt::NoPen);
		painter.setBrush(fill);
		painter.drawPath(area);

		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPath(line);

		const quint64 limit = upload ? m_upLimit : m_downLimit;
		if (limit && limit <= top)
		{
			painter.setPen(QPen(ink, 1, Qt::DashLine));
			painter.drawLine(QPointF(plot.left(), y(limit)), QPointF(plot.right(), y(limit)));
			painter.setFont(small);
			painter.drawText(QRectF(plot.left(), y(limit) - 16, plot.width() - 4, 16),
			                 Qt::AlignRight | Qt::AlignBottom,
			                 upload ? tr("upload limit %1").arg(rateText(limit))
			                        : tr("download limit %1").arg(rateText(limit)));
		}
	};

	curve(false);
	curve(true);

	if (!m_history.peak(false) && !m_history.peak(true))
	{
		painter.setFont(font());
		painter.setPen(t.contentMuted);
		painter.drawText(plot, Qt::AlignCenter, tr("Nothing has moved in the last %1 minutes").arg(m_history.span() / 60));
	}

	if (m_hover)
	{
		const int i = *m_hover;
		const qreal at = x(i);
		painter.setPen(QPen(t.contentMuted, 1));
		painter.drawLine(QPointF(at, plot.top()), QPointF(at, plot.bottom()));
		for (bool upload : {false, true})
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(upload ? t.accent : t.success);
			painter.drawEllipse(QPointF(at, y(upload ? samples[i].up : samples[i].down)), 3.5, 3.5);
		}

		const QStringList lines = {
			agoText(int(samples.size()) - 1 - i),
			tr("Down %1").arg(rateText(samples[i].down)),
			tr("Up %1").arg(rateText(samples[i].up)),
		};
		const QFontMetricsF metrics(small);
		qreal wide = 0;
		for (const QString& line : lines) wide = std::max(wide, metrics.horizontalAdvance(line));
		QRectF box(0, plot.top() + 4, wide + 16, metrics.height() * lines.size() + 10);
		box.moveLeft(at + 8 + box.width() < plot.right() ? at + 8 : at - 8 - box.width());

		painter.setPen(QPen(t.border, 1));
		painter.setBrush(t.content);
		painter.drawRoundedRect(box, 5, 5);
		painter.setFont(small);
		const QColor inks[] = {t.contentMuted, t.success, t.accent};
		for (int n = 0; n < lines.size(); ++n)
		{
			painter.setPen(inks[n]);
			painter.drawText(QRectF(box.left() + 8, box.top() + 5 + n * metrics.height(), wide, metrics.height()),
			                 Qt::AlignLeft | Qt::AlignVCenter, lines[n]);
		}
	}
}

void Qdc::RateGraph::mouseMoveEvent(QMouseEvent* event)
{
	const QRectF plot = plotArea();
	std::optional<int> hover;
	if (plot.contains(event->position()))
	{
		const int last = int(m_history.samples().size()) - 1;
		hover = std::clamp(int(std::lround((event->position().x() - plot.left()) / plot.width() * last)), 0, last);
	}
	if (hover != m_hover)
	{
		m_hover = hover;
		update();
	}
	QWidget::mouseMoveEvent(event);
}

void Qdc::RateGraph::leaveEvent(QEvent* event)
{
	m_hover.reset();
	update();
	QWidget::leaveEvent(event);
}

void Qdc::RateGraph::changeEvent(QEvent* event)
{
	if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
		update();
	QWidget::changeEvent(event);
}
