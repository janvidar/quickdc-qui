/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "widgets.h"

#include <QEvent>
#include <QLabel>

QLabel* Qdc::makeNote(const QString& text, QWidget* parent)
{
	QLabel* note = new QLabel(text, parent);
	note->setWordWrap(true);

	note->setObjectName(QStringLiteral("mutedText"));

	QFont smaller = note->font();
	smaller.setPointSize(qMax(1, smaller.pointSize() - 1));
	note->setFont(smaller);

	return note;
}

namespace {

class FitsItsText final : public QObject
{
public:
	explicit FitsItsText(QWidget* content) : QObject(content), m_content(content) { }

	bool eventFilter(QObject*, QEvent* event) override
	{
		if (event->type() == QEvent::LayoutRequest)
		{
			const int height = m_content->heightForWidth(m_content->width());
			if (height > 0 && height != m_content->minimumHeight()) m_content->setMinimumHeight(height);
		}
		return false;
	}

private:
	QWidget* m_content;
};

}

void Qdc::fitToText(QWidget* holder, QWidget* content)
{
	holder->installEventFilter(new FitsItsText(content));
}
