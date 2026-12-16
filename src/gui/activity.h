/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_ACTIVITY_H
#define HAVE_QUICKDC_QUI_ACTIVITY_H

#include <QDeadlineTimer>
#include <QObject>
#include <QTimer>

namespace Qdc {

class TransferBridge;

/**
 * Whether files are moving, whatever is on screen.
 *
 * A transfer's start and end are pushed by the core but its progress is not, and
 * only a view showing transfers asks for it - so with none on screen the bridge's
 * figures stop where they were. This asks for them while anything moves, and says
 * when moving starts and when it has stopped for good: a gap between one chunk and
 * the next, or one file and the next in the queue, is not stopping.
 */
class TransferActivity final : public QObject {
	Q_OBJECT

public:
	explicit TransferActivity(TransferBridge* transfers, QObject* parent = nullptr);

	bool moving() const { return m_moving; }

	/** For tests: how long nothing may move before it counts as stopped. */
	void setGrace(int milliseconds) { m_grace = milliseconds; }

signals:
	void movingChanged(bool moving);

	/** Fresh figures in the bridge, while moving. */
	void updated();

private:
	void look();
	void setMoving(bool moving);

	TransferBridge* m_transfers;
	QTimer m_poll;
	QDeadlineTimer m_stopsAt;
	int m_grace;
	bool m_moving = false;
};

}

#endif // HAVE_QUICKDC_QUI_ACTIVITY_H
