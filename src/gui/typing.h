/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_TYPING_H
#define HAVE_QUICKDC_QUI_TYPING_H

#include <core/coretypes.h>

#include <functional>

#include <QElapsedTimer>
#include <QLabel>
#include <QObject>
#include <QList>
#include <QTimer>

namespace Qdc {

/**
 * Turns what happens in a composer into the few states worth telling a conversation.
 *
 * Few, because hubs count these against a flood limit of their own - uhub's default is
 * five in five seconds - and a hub's refusal does not say what it was about. So a state
 * is told only when it is another one, typing again only with REST_MS since the last,
 * and an emptied box only once it has stayed that way.
 */
class TypingSender final : public QObject {
	Q_OBJECT

public:
	explicit TypingSender(QObject* parent = nullptr);

	/** Whether typing may be told of at all, asked each time. Always, until set. */
	void setAllowed(std::function<bool()> allowed);

	/** What is in the box was changed by whoever is writing in it. */
	void edited(bool empty);

	/** What was in the box went out as a message, which ends the typing by itself. */
	void sent();

	/** The conversation is going away. */
	void leave();

	/** No key for this long is a pause. */
	static constexpr int PAUSE_MS = 5000;
	static constexpr int REST_MS = 2000;

	/** Told again this often while it goes on, since the far end stops believing it. */
	static constexpr int REPEAT_MS = 20000;

signals:
	void stateChanged(Qdc::ChatState state);

private:
	void tell(ChatState state);
	void settle();

	std::function<bool()> m_allowed;
	QTimer m_pause{this};
	QElapsedTimer m_told;

	/** The last told. Active is also what somebody never told of is taken to be. */
	ChatState m_state = ChatState::Active;

	/** A message went after the last Composing, so the far end no longer shows it. */
	bool m_sent = false;
	bool m_empty = true;
};

/**
 * The line under a conversation saying who is typing in it.
 *
 * Its height is the same with nobody typing, so that the feed above does not move
 * every time somebody starts.
 */
class TypingLine final : public QLabel {
	Q_OBJECT

public:
	explicit TypingLine(QWidget* parent = nullptr);

	void setState(const UserInfo& user, ChatState state);

	/** They said it, or they left. */
	void remove(const QString& userId);
	void removeAll();

	/** How long somebody is believed to be typing without saying so again. */
	static constexpr int BELIEVED_MS = 60000;

private:
	struct Typist {
		QString id;
		QString nick;
		QElapsedTimer since;
	};

	void refresh();
	void expire();

	/** In the order they started. */
	QList<Typist> m_typists;
	QTimer m_expiry;
};

}

#endif // HAVE_QUICKDC_QUI_TYPING_H
