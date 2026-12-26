/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_HUBCOMMANDS_H
#define HAVE_QUICKDC_QUI_HUBCOMMANDS_H

#include <core/coretypes.h>

#include <QDialog>
#include <QStringList>

class QMenu;

namespace Qdc {

class HubBridge;

/**
 * Add what @a hub offers to do about @a user to the end of @a menu, under a heading that
 * says whose they are: the hub names its own entries, and may name one as ours are named.
 * Nothing is added where it offers nothing.
 */
void addHubCommands(QMenu* menu, HubBridge* hub, const UserInfo& user);

/** What a hub's command asks before it is sent. */
class HubCommandDialog final : public QDialog {
	Q_OBJECT

public:
	HubCommandDialog(const HubCommand& command, const QString& hubName, const UserInfo& user,
	                 QWidget* parent = nullptr);

	/** In the order of the command's questions. */
	QStringList answers() const;

private:
	QList<QWidget*> m_fields;
};

}

#endif // HAVE_QUICKDC_QUI_HUBCOMMANDS_H
