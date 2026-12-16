/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_ABOUT_H
#define HAVE_QUICKDC_QUI_ABOUT_H

#include <QDialog>
#include <QList>

class QAction;

namespace Qdc {

/**
 * What this is: the version and where it came from, the home it runs over, the
 * licence, and where to go for more or to report a problem - with the lot
 * copyable in one go, since a report wants exactly that.
 */
class AboutDialog final : public QDialog {
	Q_OBJECT

public:
	explicit AboutDialog(QWidget* parent = nullptr);

	/** Version, channel, Qt, system and home, one per line, as "Copy details" copies them. */
	static QString details();

signals:
	void shortcutsRequested();
};

/**
 * Every shortcut the window has, read from its actions rather than written out a
 * second time, so the list cannot disagree with the keys.
 */
class ShortcutsDialog final : public QDialog {
	Q_OBJECT

public:
	explicit ShortcutsDialog(const QList<QAction*>& actions, QWidget* parent = nullptr);
};

}

#endif // HAVE_QUICKDC_QUI_ABOUT_H
