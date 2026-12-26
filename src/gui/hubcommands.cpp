/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "hubcommands.h"

#include "richtext.h"
#include "widgets.h"

#include <core/hubbridge.h>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

/* An ampersand in a menu marks the next letter as its key unless it is doubled. */
QString menuText(const QString& name)
{
	return Qdc::RichText::displayText(name).replace(QLatin1Char('&'), QLatin1String("&&"));
}

QString nameOf(Qdc::HubBridge* hub)
{
	const QString name = Qdc::RichText::displayText(hub->hubName());
	return name.isEmpty() ? Qdc::RichText::displayText(hub->url()) : name;
}

void run(Qdc::HubBridge* hub, const Qdc::HubCommand& command, const Qdc::UserInfo& user, QWidget* parent)
{
	if (command.questions.isEmpty())
	{
		hub->runCommand(command.id, user, {});
		return;
	}

	auto* dialog = new Qdc::HubCommandDialog(command, nameOf(hub), user, parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	QObject::connect(dialog, &QDialog::accepted, hub, [hub, dialog, id = command.id, user] {
		hub->runCommand(id, user, dialog->answers());
	});
	dialog->open();
}

}

void Qdc::addHubCommands(QMenu* menu, HubBridge* hub, const UserInfo& user)
{
	if (!hub) return;

	QHash<QStringList, QMenu*> submenus;
	bool headed = false;

	for (const HubCommand& command : hub->commands())
	{
		if (!command.onUser) continue;

		if (!headed)
		{
			menu->addSeparator();
			menu->addAction(QObject::tr("From the hub"))->setEnabled(false);
			headed = true;
		}

		QMenu* into = menu;
		QStringList path;
		for (const QString& name : command.path.first(command.path.size() - 1))
		{
			path << name;
			QMenu*& submenu = submenus[path];
			if (!submenu) submenu = into->addMenu(menuText(name));
			into = submenu;
		}

		if (command.separator)
		{
			into->addSeparator();
			continue;
		}

		QAction* action = into->addAction(menuText(command.path.last()));
		QObject::connect(action, &QAction::triggered, hub,
		                 [hub, command, user, parent = QPointer<QWidget>(menu->parentWidget())] {
			run(hub, command, user, parent);
		});
	}
}

Qdc::HubCommandDialog::HubCommandDialog(const HubCommand& command, const QString& hubName,
                                        const UserInfo& user, QWidget* parent)
	: QDialog(parent)
{
	setWindowTitle(RichText::displayText(command.path.last()));

	QFormLayout* form = new QFormLayout;

	QLabel* who = new QLabel(RichText::displayText(user.nick), this);
	who->setTextFormat(Qt::PlainText);
	form->addRow(tr("User"), who);

	for (const HubCommandQuestion& question : command.questions)
	{
		const QString text = RichText::displayText(question.text);

		QWidget* field;
		if (question.choices.isEmpty())
		{
			QLineEdit* edit = new QLineEdit(this);
			edit->setMinimumWidth(320);
			field = edit;
		}
		else
		{
			QComboBox* box = new QComboBox(this);
			for (const QString& choice : question.choices) box->addItem(RichText::displayText(choice), choice);
			box->setCurrentIndex(question.chosen);
			field = box;
		}
		field->setAccessibleName(text);
		m_fields << field;

		QLabel* label = new QLabel(text, this);
		label->setTextFormat(Qt::PlainText);
		label->setWordWrap(true);
		form->addRow(label, field);
	}

	QLabel* note = makeNote(QString(), this);
	note->setTextFormat(Qt::PlainText);
	note->setWordWrap(true);
	note->setText(tr("%1 asks for this, and is sent what you answer.").arg(hubName));

	QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Send"));
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	QVBoxLayout* column = new QVBoxLayout(this);
	column->addLayout(form);
	column->addWidget(note);
	column->addWidget(buttons);

	m_fields.first()->setFocus();
}

QStringList Qdc::HubCommandDialog::answers() const
{
	QStringList given;
	for (QWidget* field : m_fields)
	{
		if (const QComboBox* box = qobject_cast<QComboBox*>(field)) given << box->currentData().toString();
		else given << static_cast<QLineEdit*>(field)->text();
	}
	return given;
}
