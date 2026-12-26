/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "noticeline.h"

#include <algorithm>

#include <QLabel>
#include <QVBoxLayout>

namespace {

/* About fifteen characters a second, on top of the time it takes to notice there is something. */
constexpr int READ_MS = 65;

/* A hub words some of these, and may go on for as long as it likes. */
constexpr int LONGEST_TEXT = 400;

}

Qdc::NoticeLine::NoticeLine(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("noticeLine"));
	setAttribute(Qt::WA_StyledBackground, true);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(10, 4, 10, 4);
	layout->setSpacing(2);

	m_expiry.setSingleShot(true);
	m_expiry.setTimerType(Qt::PreciseTimer);
	connect(&m_expiry, &QTimer::timeout, this, &NoticeLine::expire);

	hide();
}

int Qdc::NoticeLine::shownFor(const QString& text)
{
	return static_cast<int>(std::min<qint64>(SHORTEST_MS + qint64(text.size()) * READ_MS, LONGEST_MS));
}

void Qdc::NoticeLine::add(const QString& text)
{
	QString shown = text.simplified();
	if (shown.isEmpty()) return;
	if (shown.size() > LONGEST_TEXT) shown = shown.left(LONGEST_TEXT) + QChar(0x2026);

	for (qsizetype n = 0; n < m_notices.size(); ++n)
		if (m_notices.at(n).text == shown) { drop(n); break; }
	while (m_notices.size() >= MOST) drop(0);

	QLabel* label = new QLabel(shown, this);
	label->setObjectName(QStringLiteral("noticeLineText"));
	label->setTextFormat(Qt::PlainText);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	label->setWordWrap(true);
	layout()->addWidget(label);

	m_notices.append({shown, label, QDeadlineTimer(shownFor(shown), Qt::PreciseTimer)});

	setVisible(true);
	expire();
}

QStringList Qdc::NoticeLine::texts() const
{
	QStringList all;
	for (const Notice& one : m_notices) all << one.text;
	return all;
}

void Qdc::NoticeLine::drop(qsizetype at)
{
	/* Later: it may be the one a mouse is selecting in. */
	QLabel* label = m_notices.takeAt(at).label;
	label->hide();
	layout()->removeWidget(label);
	label->deleteLater();
}

void Qdc::NoticeLine::expire()
{
	for (qsizetype n = m_notices.size() - 1; n >= 0; --n)
		if (m_notices.at(n).until.hasExpired()) drop(n);

	if (m_notices.isEmpty())
	{
		m_expiry.stop();
		hide();
		return;
	}

	qint64 next = LONGEST_MS;
	for (const Notice& one : std::as_const(m_notices)) next = std::min(next, one.until.remainingTime());
	m_expiry.start(static_cast<int>(std::max<qint64>(next, 1)));
}
