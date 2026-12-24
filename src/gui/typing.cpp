/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "typing.h"

#include "richtext.h"

#include <algorithm>

Qdc::TypingSender::TypingSender(QObject* parent)
	: QObject(parent)
{
	m_pause.setSingleShot(true);
	m_pause.setInterval(PAUSE_MS);
	connect(&m_pause, &QTimer::timeout, this, &TypingSender::settle);
}

void Qdc::TypingSender::setAllowed(std::function<bool()> allowed)
{
	m_allowed = std::move(allowed);
}

void Qdc::TypingSender::edited(bool empty)
{
	m_empty = empty;
	m_pause.start();

	if (empty || (m_allowed && !m_allowed())) return;
	if (m_told.isValid() && m_told.elapsed() < REST_MS) return;

	if (m_state != ChatState::Composing || m_sent || m_told.elapsed() >= REPEAT_MS)
		tell(ChatState::Composing);
}

void Qdc::TypingSender::sent()
{
	m_empty = true;
	m_sent = true;
	m_pause.start();
}

void Qdc::TypingSender::leave()
{
	m_pause.stop();
	if (m_state != ChatState::Active) tell(ChatState::Gone);
	m_state = ChatState::Active;
}

void Qdc::TypingSender::settle()
{
	/* Never told of having started, there is nothing to end. */
	if (m_state == ChatState::Active) return;

	const ChatState now = m_empty ? ChatState::Active : ChatState::Paused;
	if (now != m_state) tell(now);
}

void Qdc::TypingSender::tell(ChatState state)
{
	m_state = state;
	m_sent = false;
	m_told.start();
	emit stateChanged(state);
}

Qdc::TypingLine::TypingLine(QWidget* parent)
	: QLabel(parent)
{
	setObjectName(QStringLiteral("mutedText"));
	setTextFormat(Qt::PlainText);
	setContentsMargins(10, 1, 10, 1);

	/* A long nickname is cut off rather than holding the window that wide. */
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

	m_expiry.setSingleShot(true);
	connect(&m_expiry, &QTimer::timeout, this, &TypingLine::expire);
	refresh();
}

void Qdc::TypingLine::setState(const UserInfo& user, ChatState state)
{
	if (state != ChatState::Composing)
	{
		remove(user.id);
		return;
	}

	auto known = std::find_if(m_typists.begin(), m_typists.end(),
	                          [&user](const Typist& one) { return one.id == user.id; });
	if (known == m_typists.end()) known = m_typists.insert(m_typists.end(), Typist{user.id, QString(), {}});

	known->nick = user.nick;
	known->since.start();
	refresh();
}

void Qdc::TypingLine::remove(const QString& userId)
{
	if (m_typists.removeIf([&userId](const Typist& one) { return one.id == userId; })) refresh();
}

void Qdc::TypingLine::removeAll()
{
	m_typists.clear();
	refresh();
}

void Qdc::TypingLine::expire()
{
	m_typists.removeIf([](const Typist& one) { return one.since.hasExpired(BELIEVED_MS - 1); });
	refresh();
}

void Qdc::TypingLine::refresh()
{
	if (m_typists.isEmpty())
	{
		m_expiry.stop();
		setText(QStringLiteral(" "));
		return;
	}

	qint64 oldest = 0;
	for (const Typist& one : std::as_const(m_typists)) oldest = std::max(oldest, one.since.elapsed());
	m_expiry.start(static_cast<int>(std::max<qint64>(BELIEVED_MS - oldest, 1)));

	const QString first = RichText::displayText(m_typists.first().nick);
	if (m_typists.size() == 1)
		setText(tr("%1 is typing…").arg(first));
	else if (m_typists.size() == 2)
		setText(tr("%1 and %2 are typing…").arg(first, RichText::displayText(m_typists.at(1).nick)));
	else
		setText(tr("Several people are typing…"));
}
