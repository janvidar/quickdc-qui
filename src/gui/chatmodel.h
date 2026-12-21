/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_CHATMODEL_H
#define HAVE_QUICKDC_QUI_CHATMODEL_H

#include <core/coretypes.h>

#include <QAbstractListModel>
#include <QList>

namespace Qdc {

/**
 * The lines in one conversation.
 *
 * A model rather than a growing block of rich text, which is what makes the feed
 * virtualized: the view asks for the rows it is about to paint and no others, so
 * the cost of showing a conversation does not grow with its length.
 *
 * Bounded, because a session that runs for days would otherwise grow without
 * limit. The oldest lines are dropped, which is also why this is not a plain
 * append-only list.
 */
class ChatModel final : public QAbstractListModel {
	Q_OBJECT

public:
	enum Role {
		/** The whole ChatMessage, for the delegate to lay out. */
		MessageRole = Qt::UserRole + 1,

		/**
		 * Whether the row is drawn folded to one line that opens: a line from
		 * somebody suppressed that runs long, or that others of theirs were folded into.
		 */
		FoldedRole,

		/** How many more of their lines are folded into this row. */
		MoreRole,

		/** Whether the row ends an opened one - its last line - and so offers to fold it again. */
		FoldableRole
	};

	/** A suppressed line this long, or of more than one line, is folded. */
	static constexpr int LONG_LINE = 160;

	/** Whether 'message' is long enough to be folded, were it suppressed. */
	static bool isLong(const ChatMessage& message);

	explicit ChatModel(QObject* parent = nullptr);

	int rowCount(const QModelIndex& parent = QModelIndex()) const override;
	QVariant data(const QModelIndex& index, int role) const override;

	/**
	 * A suppressed line that follows another of the same person's, with nobody in
	 * between and the row not yet opened, is folded into that row rather than given
	 * one of its own: a monologue is one row, saying how many lines it holds.
	 */
	void append(const ChatMessage& message);
	void clear();

	/** Open a folded row: its line in full, and every line folded into it in rows of their own. */
	void expand(int row);

	/** Fold again what expand() opened, given any row of it; the row it is folded into is returned, or -1. */
	int collapse(int row);

	/**
	 * How many lines to keep. Older ones are dropped from the front as new ones
	 * arrive.
	 *
	 * The default is a few thousand, which is enough that scrolling back feels
	 * unbounded but small enough that the view's own layout pass stays cheap -
	 * QListView measures every row to know how far it can scroll, so this is the
	 * number that pass is proportional to.
	 */
	void setCapacity(int capacity);
	int capacity() const;

	const ChatMessage& at(int row) const;

private:
	/** Drop from the front until the capacity is met. */
	void trim();

	QList<ChatMessage> m_messages;

	/**
	 * Beside each row: the lines folded into it, and whether it was opened. A row opened
	 * holds in 'span' how many rows came out of it; each of those, 'back' to it.
	 */
	struct Fold {
		QList<ChatMessage> more;
		bool open = false;
		int back = 0;
		int span = 0;
	};

	/** The opened row 'row' belongs to, or -1. */
	int openedHead(int row) const;
	QList<Fold> m_folds;

	int m_capacity = 4000;
};

}

#endif // HAVE_QUICKDC_QUI_CHATMODEL_H
