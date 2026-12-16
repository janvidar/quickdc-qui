/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "about.h"

#include <core/home.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QSysInfo>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

const QString HOMEPAGE = QStringLiteral(QUICKDC_QUI_HOMEPAGE);
const QString BUGTRACKER = QStringLiteral(QUICKDC_QUI_BUGTRACKER);

QString channel()
{
	return qApp ? qApp->property("quickdcChannel").toString() : QString();
}

QString version()
{
	const QString name = channel();
	return name.isEmpty() ? QApplication::applicationVersion()
	                      : QApplication::tr("%1 (%2)").arg(QApplication::applicationVersion(), name);
}

QLabel* selectable(const QString& text, QWidget* parent)
{
	QLabel* label = new QLabel(text, parent);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	label->setWordWrap(true);
	return label;
}

}

QString Qdc::AboutDialog::details()
{
	return QStringLiteral("QuickDC %1\nQt %2 (built with %3)\n%4 (%5)\nHome: %6")
		.arg(version(), QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR),
		     QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
		     QDir::toNativeSeparators(Home::absolute()));
}

Qdc::AboutDialog::AboutDialog(QWidget* parent)
	: QDialog(parent)
{
	setWindowTitle(tr("About QuickDC"));

	QLabel* icon = new QLabel(this);
	const QIcon appIcon = QApplication::windowIcon();
	if (!appIcon.isNull()) icon->setPixmap(appIcon.pixmap(64, 64));

	QLabel* name = new QLabel(QStringLiteral("QuickDC"), this);
	QFont big = name->font();
	big.setPointSize(big.pointSize() + 6);
	big.setBold(true);
	name->setFont(big);

	QLabel* release = selectable(version().isEmpty() ? QString() : tr("Version %1").arg(version()), this);
	release->setObjectName(QStringLiteral("aboutVersion"));

	QVBoxLayout* title = new QVBoxLayout;
	title->setSpacing(2);
	title->addWidget(name);
	title->addWidget(release);

	QHBoxLayout* top = new QHBoxLayout;
	top->setSpacing(16);
	if (!appIcon.isNull()) top->addWidget(icon, 0, Qt::AlignTop);
	top->addLayout(title, 1);

	QLabel* what = selectable(tr("A client for the Direct Connect file sharing networks, ADC and NMDC."), this);

	QLabel* home = selectable(tr("Keeps its files in %1").arg(QDir::toNativeSeparators(Home::absolute())), this);
	home->setObjectName(QStringLiteral("mutedText"));

	QLabel* qt = selectable(tr("Qt %1 on %2").arg(QString::fromLatin1(qVersion()), QSysInfo::prettyProductName()), this);
	qt->setObjectName(QStringLiteral("mutedText"));

	QLabel* licence = new QLabel(tr("Free software under the "
		"<a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">GNU General Public License</a>, "
		"version 3 or later. There is no warranty."), this);
	licence->setWordWrap(true);
	licence->setOpenExternalLinks(true);

	QLabel* links = new QLabel(tr("<a href=\"%1\">Website and source</a> · <a href=\"%2\">Report a problem</a>")
		.arg(HOMEPAGE.toHtmlEscaped(), BUGTRACKER.toHtmlEscaped()), this);
	links->setObjectName(QStringLiteral("aboutLinks"));
	links->setOpenExternalLinks(true);

	QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	QPushButton* copy = buttons->addButton(tr("Copy details"), QDialogButtonBox::ActionRole);
	copy->setObjectName(QStringLiteral("aboutCopy"));
	QPushButton* shortcuts = buttons->addButton(tr("Keyboard shortcuts"), QDialogButtonBox::HelpRole);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(copy, &QPushButton::clicked, this, [] { QApplication::clipboard()->setText(details()); });
	connect(shortcuts, &QPushButton::clicked, this, &AboutDialog::shortcutsRequested);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(24, 24, 24, 16);
	layout->setSpacing(10);
	layout->addLayout(top);
	layout->addSpacing(6);
	layout->addWidget(what);
	layout->addWidget(licence);
	layout->addWidget(links);
	layout->addSpacing(6);
	layout->addWidget(home);
	layout->addWidget(qt);
	layout->addSpacing(6);
	layout->addWidget(buttons);

	setMinimumWidth(440);
}

Qdc::ShortcutsDialog::ShortcutsDialog(const QList<QAction*>& actions, QWidget* parent)
	: QDialog(parent)
{
	setWindowTitle(tr("Keyboard shortcuts"));

	QTreeWidget* list = new QTreeWidget(this);
	list->setObjectName(QStringLiteral("shortcutList"));
	list->setColumnCount(2);
	list->setHeaderLabels({tr("Action"), tr("Keys")});
	list->setRootIsDecorated(false);
	list->setSelectionMode(QAbstractItemView::NoSelection);
	list->setFocusPolicy(Qt::NoFocus);

	for (const QAction* action : actions)
	{
		QStringList keys;
		for (const QKeySequence& key : action->shortcuts())
			/* Shift and Tab arrive as Backtab, which is not what anybody presses. */
			if (!key.isEmpty())
				keys.append(key.toString(QKeySequence::NativeText).replace(QStringLiteral("Backtab"), QStringLiteral("Tab")));
		if (keys.isEmpty()) continue;

		QString text = action->text();
		text.remove(QLatin1Char('&'));
		if (text.endsWith(QChar(0x2026))) text.chop(1);

		new QTreeWidgetItem(list, {text, keys.join(tr(" or "))});
	}

	list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

	QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->addWidget(list);
	layout->addWidget(buttons);

	resize(460, 420);
}
