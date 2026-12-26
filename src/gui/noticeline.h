/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_NOTICELINE_H
#define HAVE_QUICKDC_QUI_NOTICELINE_H

#include <QDeadlineTimer>
#include <QList>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class QLabel;

namespace Qdc {

/**
 * What QuickDC itself has to say about a conversation, between the feed and the box.
 *
 * A status rather than something said, so it is no line of the conversation: each goes
 * by itself after a while, and with none to show there is nothing here at all.
 */
class NoticeLine final : public QWidget {
	Q_OBJECT

public:
	explicit NoticeLine(QWidget* parent = nullptr);

	/** Show 'text' for as long as it takes to read. One being shown already starts over. */
	void add(const QString& text);

	/** What is shown now, oldest first. */
	QStringList texts() const;

	/** How long 'text' is shown: longer the more there is to read, and never past LONGEST_MS. */
	static int shownFor(const QString& text);

	static constexpr int SHORTEST_MS = 10000;
	static constexpr int LONGEST_MS = 30000;

	/** More at once than this, and the oldest makes room. */
	static constexpr int MOST = 3;

private:
	struct Notice {
		QString text;
		QLabel* label = nullptr;
		QDeadlineTimer until;
	};

	void expire();
	void drop(qsizetype at);

	QList<Notice> m_notices;
	QTimer m_expiry;
};

}

#endif // HAVE_QUICKDC_QUI_NOTICELINE_H
