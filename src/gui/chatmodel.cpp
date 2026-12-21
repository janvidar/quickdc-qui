/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "chatmodel.h"

#include "richtext.h"

Qdc::ChatModel::ChatModel(QObject* parent)
	: QAbstractListModel(parent)
{
}

int Qdc::ChatModel::rowCount(const QModelIndex& parent) const
{
	/* A list has no children, so anything below the root has no rows. */
	return parent.isValid() ? 0 : static_cast<int>(m_messages.size());
}

QVariant Qdc::ChatModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size())
		return QVariant();

	const ChatMessage& message = m_messages.at(index.row());

	switch (role)
	{
		case MessageRole:
			return QVariant::fromValue(message);

		case FoldedRole:
		{
			const Fold& fold = m_folds.at(index.row());
			return message.suppressed && !fold.open && (!fold.more.isEmpty() || isLong(message));
		}

		case MoreRole:
			return static_cast<int>(m_folds.at(index.row()).more.size());

		case FoldableRole:
		{
			const int head = openedHead(index.row());
			return head >= 0 && index.row() == head + m_folds.at(head).span;
		}

		case Qt::DisplayRole:
		{
			/*
			 * Not what the delegate paints; this is for accessibility and for
			 * anything that copies rows as text. Markup comes off, so what is read
			 * aloud or pasted elsewhere is prose rather than asterisks.
			 */
			const QString text = message.richText
				? RichText::toPlainText(message.text) : message.text;

			/*
			 * The speaker is disarmed and the message is not. A name is a label in front
			 * of a line and has to be able to be trusted as one, where the line itself is
			 * what somebody said: bounding it or flattening its newlines would put a
			 * truncated message on the clipboard.
			 */
			return message.fromHub.isEmpty()
				? QStringLiteral("%1: %2")
					.arg(RichText::displayText(message.from.nick), text)
				: QStringLiteral("%1: %2")
					.arg(RichText::displayText(message.fromHub), text);
		}

		default:
			return QVariant();
	}
}

bool Qdc::ChatModel::isLong(const ChatMessage& message)
{
	return message.text.size() > LONG_LINE || message.text.trimmed().contains(QLatin1Char('\n'));
}

void Qdc::ChatModel::append(const ChatMessage& message)
{
	const int row = static_cast<int>(m_messages.size());

	if (message.suppressed && row > 0)
	{
		const ChatMessage& last = m_messages.at(row - 1);
		Fold& fold = m_folds[row - 1];
		const bool same = last.suppressed && !fold.open && last.fromHub.isEmpty() && message.fromHub.isEmpty()
			&& last.privateMessage == message.privateMessage
			&& (last.from.sourceId.isEmpty() ? last.from.nick == message.from.nick
			                                 : last.from.sourceId == message.from.sourceId);
		if (same)
		{
			fold.more.append(message);
			emit dataChanged(index(row - 1), index(row - 1));
			return;
		}
	}

	beginInsertRows(QModelIndex(), row, row);
	m_messages.append(message);
	m_folds.append(Fold());
	endInsertRows();

	trim();
}

void Qdc::ChatModel::clear()
{
	if (m_messages.isEmpty()) return;

	beginResetModel();
	m_messages.clear();
	m_folds.clear();
	endResetModel();
}

void Qdc::ChatModel::expand(int row)
{
	if (row < 0 || row >= m_messages.size() || m_folds.at(row).open) return;

	const QList<ChatMessage> more = m_folds.at(row).more;
	m_folds[row] = Fold();
	m_folds[row].open = true;
	emit dataChanged(index(row), index(row));

	if (more.isEmpty()) return;

	m_folds[row].span = static_cast<int>(more.size());

	beginInsertRows(QModelIndex(), row + 1, row + static_cast<int>(more.size()));
	for (int n = 0; n < more.size(); ++n)
	{
		m_messages.insert(row + 1 + n, more.at(n));
		Fold opened;
		opened.open = true;
		opened.back = n + 1;
		m_folds.insert(row + 1 + n, opened);
	}
	endInsertRows();

	trim();
}

int Qdc::ChatModel::openedHead(int row) const
{
	if (row < 0 || row >= m_folds.size() || !m_folds.at(row).open) return -1;

	/* Its head may have been trimmed away, which leaves nothing to fold into. */
	const int head = row - m_folds.at(row).back;
	if (head < 0 || !m_folds.at(head).open || m_folds.at(head).back != 0) return -1;
	return row <= head + m_folds.at(head).span ? head : -1;
}

int Qdc::ChatModel::collapse(int row)
{
	const int head = openedHead(row);
	if (head < 0) return -1;

	const int span = m_folds.at(head).span;
	Fold folded;
	folded.more = m_messages.mid(head + 1, span);

	if (span > 0)
	{
		beginRemoveRows(QModelIndex(), head + 1, head + span);
		m_messages.remove(head + 1, span);
		m_folds.remove(head + 1, span);
		endRemoveRows();
	}

	m_folds[head] = folded;
	emit dataChanged(index(head), index(head));
	return head;
}

void Qdc::ChatModel::setCapacity(int capacity)
{
	m_capacity = qMax(1, capacity);
	trim();
}

int Qdc::ChatModel::capacity() const
{
	return m_capacity;
}

const Qdc::ChatMessage& Qdc::ChatModel::at(int row) const
{
	/*
	 * Callers come from the delegate, which is only ever asked about rows the
	 * view believes exist. A static empty message rather than an assertion, so a
	 * stale index paints nothing instead of taking the process down.
	 */
	static const ChatMessage empty;

	if (row < 0 || row >= m_messages.size()) return empty;
	return m_messages.at(row);
}

void Qdc::ChatModel::trim()
{
	const int excess = static_cast<int>(m_messages.size()) - m_capacity;
	if (excess <= 0) return;

	/* One removal for the whole excess, so the view relayouts once. */
	beginRemoveRows(QModelIndex(), 0, excess - 1);
	m_messages.remove(0, excess);
	m_folds.remove(0, excess);
	endRemoveRows();
}
