/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "hubboards.h"

#include "widgets.h"

#include <core/configbridge.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace {

/* As the hub reads them: core/network/adc/server/boards.cpp. */
const QString PREFIX = QStringLiteral("Local hub board ");
const QString TITLE = QStringLiteral("Title");
const QString DESCRIPTION = QStringLiteral("Description");
const QString USER_PERMISSIONS = QStringLiteral("User permissions");
const QString MAX_ENTRIES = QStringLiteral("Max entries");

constexpr int MAX_BOARDS = 64;
constexpr int MAX_NAME = 64;
constexpr int DEFAULT_ENTRIES = 512;

/* BBS0's permission bits: subscribe 1, start a thread 2, reply 4, withdraw one's own 8. */
constexpr int OPEN = 1 | 2 | 4 | 8;
constexpr int REPLIES = 1 | 4 | 8;
constexpr int READ_ONLY = 1;

QString groupOf(const QString& name) { return PREFIX + name; }

/** A board name made of a title: what BBS0 allows of it, lower case, words joined by '-'. */
QString nameFrom(const QString& title)
{
	QString name;
	bool gap = false;
	for (const QChar c : title.trimmed().toLower())
	{
		if (c.isSpace() || c == QLatin1Char('-')) { gap = !name.isEmpty(); continue; }
		if (!((c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
		      || c == QLatin1Char('.') || c == QLatin1Char('_'))) continue;
		if (gap) name += QLatin1Char('-');
		gap = false;
		name += c;
	}
	return name.left(MAX_NAME);
}

}

Qdc::HubBoards::HubBoards(ConfigBridge* config, QWidget* parent)
	: QWidget(parent)
	, m_config(config)
	, m_list(new QListWidget(this))
	, m_add(new QPushButton(tr("Add..."), this))
	, m_edit(new QPushButton(tr("Change..."), this))
	, m_remove(new QPushButton(tr("Remove"), this))
{
	m_list->setObjectName(QStringLiteral("localHubBoards"));
	m_list->setMinimumHeight(90);
	m_list->setMaximumHeight(160);
	m_add->setObjectName(QStringLiteral("localHubBoardAdd"));
	m_edit->setObjectName(QStringLiteral("localHubBoardEdit"));
	m_remove->setObjectName(QStringLiteral("localHubBoardRemove"));

	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->addWidget(m_add);
	buttons->addWidget(m_edit);
	buttons->addWidget(m_remove);
	buttons->addStretch(1);

	QVBoxLayout* column = new QVBoxLayout(this);
	column->setContentsMargins(0, 0, 0, 0);
	column->addWidget(m_list);
	column->addLayout(buttons);

	connect(m_add, &QPushButton::clicked, this, [this] { edit(QString()); });
	connect(m_edit, &QPushButton::clicked, this, [this] { if (!selected().isEmpty()) edit(selected()); });
	connect(m_list, &QListWidget::itemActivated, this, [this] { if (!selected().isEmpty()) edit(selected()); });
	connect(m_remove, &QPushButton::clicked, this, [this] { if (!selected().isEmpty()) remove(selected()); });
	connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
		m_edit->setEnabled(row >= 0);
		m_remove->setEnabled(row >= 0);
	});

	if (m_config)
		connect(m_config, &ConfigBridge::changed, this, [this](ConfigStore store, const QString& group) {
			if (store == ConfigStore::Application && group.startsWith(PREFIX)) load();
		});

	load();
}

QStringList Qdc::HubBoards::boards() const
{
	QStringList names;
	if (!m_config) return names;

	for (const QString& group : m_config->groups(ConfigStore::Application))
		if (group.startsWith(PREFIX) && group.size() > PREFIX.size())
			names.append(group.mid(PREFIX.size()));
	names.sort();
	return names;
}

QString Qdc::HubBoards::selected() const
{
	QListWidgetItem* item = m_list->currentItem();
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void Qdc::HubBoards::load()
{
	const QString was = selected();
	m_list->clear();

	const QStringList names = boards();
	for (const QString& name : names)
	{
		const QString title = m_config->getString(ConfigStore::Application, groupOf(name), TITLE);
		QListWidgetItem* item = new QListWidgetItem(
			title.isEmpty() ? name : tr("%1 (%2)").arg(title, name), m_list);
		item->setData(Qt::UserRole, name);
		item->setToolTip(m_config->getString(ConfigStore::Application, groupOf(name), DESCRIPTION));
		if (name == was) m_list->setCurrentItem(item);
	}

	m_add->setEnabled(names.size() < MAX_BOARDS);
	m_edit->setEnabled(m_list->currentRow() >= 0);
	m_remove->setEnabled(m_list->currentRow() >= 0);
}

void Qdc::HubBoards::edit(const QString& existing)
{
	if (!m_config) return;

	const bool adding = existing.isEmpty();
	const QString group = groupOf(existing);

	QDialog dialog(this);
	dialog.setWindowTitle(adding ? tr("Add a board") : tr("Change a board"));

	QLineEdit* title = new QLineEdit(&dialog);
	title->setObjectName(QStringLiteral("boardTitle"));
	title->setMaxLength(255);
	title->setMinimumWidth(320);

	QLineEdit* name = new QLineEdit(&dialog);
	name->setObjectName(QStringLiteral("boardName"));
	name->setMaxLength(MAX_NAME);
	name->setValidator(new QRegularExpressionValidator(
		QRegularExpression(QStringLiteral("[A-Za-z0-9._-]*")), name));
	name->setToolTip(tr("How clients name the board: letters, digits, '.', '-' and '_'. "
	                    "It cannot be changed afterwards."));

	QLineEdit* description = new QLineEdit(&dialog);
	description->setObjectName(QStringLiteral("boardDescription"));
	description->setMaxLength(255);

	QComboBox* posting = new QComboBox(&dialog);
	posting->setObjectName(QStringLiteral("boardPosting"));
	posting->addItem(tr("Anyone may start threads and reply"), OPEN);
	posting->addItem(tr("Anyone may reply; only you and operators start threads"), REPLIES);
	posting->addItem(tr("Only you and operators may post"), READ_ONLY);

	QSpinBox* kept = new QSpinBox(&dialog);
	kept->setObjectName(QStringLiteral("boardKept"));
	kept->setRange(1, 100000);
	kept->setSuffix(tr(" posts"));
	kept->setToolTip(tr("Beyond this, the oldest posts are dropped from the board"));

	if (adding)
	{
		kept->setValue(DEFAULT_ENTRIES);
		connect(title, &QLineEdit::textEdited, name, [name](const QString& text) {
			if (!name->isModified()) name->setText(nameFrom(text));
		});
	}
	else
	{
		title->setText(m_config->getString(ConfigStore::Application, group, TITLE));
		name->setText(existing);
		name->setReadOnly(true);
		description->setText(m_config->getString(ConfigStore::Application, group, DESCRIPTION));
		kept->setValue(m_config->getNumber(ConfigStore::Application, group, MAX_ENTRIES, DEFAULT_ENTRIES));

		const int mask = m_config->getNumber(ConfigStore::Application, group, USER_PERMISSIONS, OPEN);
		int at = posting->findData(mask);
		if (at < 0)
		{
			posting->addItem(tr("As set in the configuration"), mask);
			at = posting->count() - 1;
		}
		posting->setCurrentIndex(at);
	}

	QLabel* problem = Qdc::makeNote(QString(), &dialog);
	problem->setWordWrap(true);
	problem->hide();

	QFormLayout* form = new QFormLayout;
	form->addRow(tr("Title"), title);
	form->addRow(tr("Name"), name);
	form->addRow(tr("Description"), description);
	form->addRow(tr("Posting"), posting);
	form->addRow(tr("Keep at most"), kept);
	form->addRow(problem);

	QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	QPushButton* ok = buttons->button(QDialogButtonBox::Ok);
	ok->setText(adding ? tr("Add") : tr("Save"));

	QVBoxLayout* column = new QVBoxLayout(&dialog);
	column->addLayout(form);
	column->addWidget(buttons);

	const QStringList taken = boards();
	const auto check = [=] {
		const QString wanted = name->text();
		QString why;
		if (wanted.isEmpty()) why = tr("A board needs a name.");
		else if (adding && taken.contains(wanted)) why = tr("There is a board called %1 already.").arg(wanted);
		problem->setText(why);
		problem->setVisible(!why.isEmpty() && !(wanted.isEmpty() && title->text().trimmed().isEmpty()));
		ok->setEnabled(why.isEmpty());
	};
	connect(title, &QLineEdit::textChanged, &dialog, check);
	connect(name, &QLineEdit::textChanged, &dialog, check);
	check();

	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	if (dialog.exec() != QDialog::Accepted) return;

	/* Title always written, empty or not: a group with no keys is no board at all. */
	m_config->replaceGroup(ConfigStore::Application, groupOf(name->text()), {}, {
		{TITLE, title->text().trimmed()},
		{DESCRIPTION, description->text().trimmed()},
		{USER_PERMISSIONS, QString::number(posting->currentData().toInt())},
		{MAX_ENTRIES, QString::number(kept->value())},
	});
}

void Qdc::HubBoards::remove(const QString& name)
{
	if (!m_config) return;

	const QString title = m_config->getString(ConfigStore::Application, groupOf(name), TITLE);
	const QMessageBox::StandardButton answer = QMessageBox::question(this, tr("Remove the board?"),
		tr("%1 is taken away from everyone following it. Its posts are kept, and come back if a board "
		   "of the same name is added again.").arg(title.isEmpty() ? name : title));
	if (answer != QMessageBox::Yes) return;

	m_config->replaceGroup(ConfigStore::Application, groupOf(name),
		m_config->keys(ConfigStore::Application, groupOf(name)), {});
}
