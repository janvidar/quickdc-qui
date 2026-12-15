/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_RATEGRAPH_H
#define HAVE_QUICKDC_QUI_RATEGRAPH_H

#include <QVector>
#include <QWidget>

#include <optional>

namespace Qdc {

struct Theme;

/**
 * How fast each direction moved, one reading a second over a fixed span.
 *
 * Readings come when they come: two in one second keep the larger, a short gap is
 * bridged from one side to the other, and a long one - nothing was moving, so
 * nobody asked - reads as nothing moving.
 */
class RateHistory {
public:
	struct Sample {
		quint64 down = 0;
		quint64 up = 0;
	};

	explicit RateHistory(int seconds = 300);

	/** @param ms a steady clock, in milliseconds. */
	void add(qint64 ms, quint64 down, quint64 up);

	/** As if a reading of nothing had come at 'ms'. */
	void advance(qint64 ms) { add(ms, 0, 0); }

	int span() const { return m_span; }

	/** Oldest first, span() of them; the last is now. */
	const QVector<Sample>& samples() const { return m_samples; }

	quint64 peak(bool upload) const;
	quint64 total(bool upload) const;

private:
	int m_span;
	QVector<Sample> m_samples;
	std::optional<qint64> m_second;
};

/** Download and upload speeds over the last few minutes, with the limits where set. */
class RateGraph final : public QWidget {
	Q_OBJECT

public:
	explicit RateGraph(QWidget* parent = nullptr);

	void add(qint64 ms, quint64 down, quint64 up);
	void advance(qint64 ms);

	/** Bytes a second, 0 for none. */
	void setLimits(quint64 down, quint64 up);

	const RateHistory& history() const { return m_history; }

	/** What the graph says, in words: its accessible description, and what tests read. */
	QString summary() const;

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void leaveEvent(QEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	QRectF plotArea() const;
	void changed();

	RateHistory m_history;
	quint64 m_downLimit = 0;
	quint64 m_upLimit = 0;
	std::optional<int> m_hover;
};

}

#endif // HAVE_QUICKDC_QUI_RATEGRAPH_H
