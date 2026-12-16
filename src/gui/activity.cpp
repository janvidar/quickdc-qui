/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "activity.h"

#include <core/transferbridge.h>

namespace {

constexpr int POLL_MS = 2000;

/* Longer than a queue takes to move on to its next file, or a peer to answer for the next chunk. */
constexpr int GRACE_MS = 30000;

}

Qdc::TransferActivity::TransferActivity(TransferBridge* transfers, QObject* parent)
	: QObject(parent)
	, m_transfers(transfers)
	, m_grace(GRACE_MS)
{
	m_poll.setInterval(POLL_MS);
	if (!m_transfers) return;

	connect(&m_poll, &QTimer::timeout, m_transfers, &TransferBridge::refresh);
	connect(m_transfers, &TransferBridge::snapshotChanged, this, &TransferActivity::look);

	connect(m_transfers, &TransferBridge::transferStarted, this, [this] {
		m_stopsAt.setRemainingTime(m_grace);
		setMoving(true);
		m_transfers->refresh();
	});

	for (auto ended : {&TransferBridge::transferFinished, &TransferBridge::transferStopped,
	                   &TransferBridge::transferError})
		connect(m_transfers, ended, m_transfers, &TransferBridge::refresh);
}

void Qdc::TransferActivity::look()
{
	bool any = false;
	for (const TransferInfo& transfer : m_transfers->activeTransfers())
		if (!transfer.finished) any = true;

	if (any) m_stopsAt.setRemainingTime(m_grace);
	if (any || !m_stopsAt.hasExpired()) setMoving(true);
	else setMoving(false);

	if (m_moving) emit updated();
}

void Qdc::TransferActivity::setMoving(bool moving)
{
	if (moving && !m_poll.isActive()) m_poll.start();
	if (!moving) m_poll.stop();

	if (moving == m_moving) return;
	m_moving = moving;
	emit movingChanged(moving);
}
