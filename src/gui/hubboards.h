/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_HUBBOARDS_H
#define HAVE_QUICKDC_QUI_HUBBOARDS_H

#include <QWidget>

class QListWidget;
class QPushButton;

namespace Qdc {

class ConfigBridge;

/**
 * The bulletin boards the local hub offers under BBS0, to add, change and remove.
 *
 * Each is a [Local hub board NAME] group of the application store, which the hub
 * reads again on every change: a board added here is offered to everyone on the
 * hub at once, and one removed is gone from everyone following it.
 */
class HubBoards final : public QWidget {
	Q_OBJECT

public:
	HubBoards(ConfigBridge* config, QWidget* parent = nullptr);

	/** The board names as the configuration has them, sorted. */
	QStringList boards() const;

	void load();

private:
	void edit(const QString& name);
	void remove(const QString& name);
	QString selected() const;

	ConfigBridge* m_config;
	QListWidget* m_list;
	QPushButton* m_add;
	QPushButton* m_edit;
	QPushButton* m_remove;
};

}

#endif // HAVE_QUICKDC_QUI_HUBBOARDS_H
