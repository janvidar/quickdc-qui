/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_SETTINGSVIEW_H
#define HAVE_QUICKDC_QUI_SETTINGSVIEW_H

#include "view.h"

#include <core/dropbridge.h>
#include <core/uisettings.h>

#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTimer;

namespace Qdc {

class ChoiceCards;
class ConnectionDiagram;
class HubBoards;
class HubPicture;
class SpeedDial;
class TransferBridge;
class SettingsSection;
class UpdatePicture;
class ThemePicker;

class ConfigBridge;
class HubDirectory;
class SuppressedUsers;
struct PeerPort;
class ReachabilityPanel;
class UpdateBridge;
class Shares;

/**
 * The configuration, a page per subject, applied as it is changed: a text field when
 * it is left, anything else at once. Each field is bound to its setting once, and
 * follows the setting when it changes from elsewhere unless it is being edited.
 */
class SettingsView final : public View {
	Q_OBJECT

public:
	SettingsView(ConfigBridge* config, Shares* shares, DropBridge* drop = nullptr,
	             QWidget* parent = nullptr);

	QString title() const override;
	Glyph glyph() const override;

	/** Every field from the configuration as it stands. */
	void load();

	/** The public hub lists shown on the Connection page are this one's. */
	void setHubDirectory(HubDirectory* directory);

	/** The people not to be notified about, listed on the Notifications page to be removed. */
	void setSuppressedUsers(SuppressedUsers* suppressed);

	/** What the Updates page checks with and reports on; none leaves it without. */
	void setUpdates(UpdateBridge* updates);

	/** Where the speed dials read how fast things move now; none leaves them showing the limit alone. */
	void setTransfers(TransferBridge* transfers);

signals:
	/** The Notifications page's button: show one, to see what they look like. */
	void testNotificationRequested();

	/** The buttons beside the version, where a window without a menu bar offers them. */
	void aboutRequested();
	void shortcutsRequested();

private:
	QWidget* buildIdentity();
	QWidget* buildConnection();
	/** What the web proxy does as it stands, or nothing for none. */
	static QString webProxyHint(const QString& proxy);
	QWidget* buildLocalHub();
	QWidget* buildTransfers();
	/** One direction's speed limit: its dial, and the switch and figure under it. */
	QLayout* speedLimit(QWidget* page, bool upload);
	SettingsSection* buildSharedFolders(QWidget* page);
	QWidget* buildChat();
	QWidget* buildNotifications();
	QWidget* buildAppearance();
	QWidget* buildUpdates();
	QWidget* buildStartup();
	SettingsSection* buildDiagnostics(QWidget* page);

	void addPage(const QString& name, QWidget* content);

	/** A collapsed "More settings" disclosure over 'content', placed where it is added. */
	QWidget* advancedSection(QWidget* content);

	QLabel* makeHint(const QString& text, QWidget* parent);

	void bind(QLineEdit* field, const Settings::Text& setting);
	void bind(QSpinBox* field, const Settings::Number& setting, int scale = 1);
	void bind(QCheckBox* field, const Settings::Flag& setting);

	void showUpdateState();

	void applyConnectionMode();
	void submitConnectionMode();
	void showPeerPort();

	void refreshShareList();
	void chooseDirectory(const QString& title, const QString& start,
	                     std::function<void(const QString&)> chosen);
	void addShare();
	void removeSelectedShare();
	void renameSelectedShare();
	void chooseDownloadDirectory();

	ConfigBridge* m_config;
	Shares* m_shares;
	DropBridge* m_drop;

	QListWidget* m_pages;
	QStackedWidget* m_stack;
	QLabel* m_status;

	/** Each puts one field back to what its setting says. */
	std::vector<std::function<void()>> m_loaders;

	QLabel* m_clientId = nullptr;

	ChoiceCards* m_mode = nullptr;
	ConnectionDiagram* m_diagram = nullptr;
	QFormLayout* m_connectionForm = nullptr;
	QLayout* m_portRow = nullptr;
	QWidget* m_advancedMore = nullptr;
	QCheckBox* m_builtInTor = nullptr;
	QLabel* m_torStatus = nullptr;
	QWidget* m_torProxy = nullptr;
	QWidget* m_torControl = nullptr;
	QWidget* m_torPassword = nullptr;
	QLabel* m_onionAddress = nullptr;
	QWidget* m_webSection = nullptr;
	QLabel* m_modeHint = nullptr;
	QSpinBox* m_port = nullptr;
	QLabel* m_portStatus = nullptr;
	QLabel* m_automaticPort = nullptr;
	QCheckBox* m_useUpnp = nullptr;
	QCheckBox* m_forceActive = nullptr;
	ReachabilityPanel* m_reachability = nullptr;

	QCheckBox* m_localHub = nullptr;
	QWidget* m_localHubFields = nullptr;
	QLabel* m_localHubHint = nullptr;
	QLabel* m_hubOnion = nullptr;
	QLabel* m_hubOnionLabel = nullptr;
	HubPicture* m_hubPicture = nullptr;
	QCheckBox* m_listed = nullptr;
	HubBoards* m_hubBoards = nullptr;
	QWidget* m_listingFields = nullptr;
	QLabel* m_listingStatus = nullptr;

	/* The public hub lists, which the core keeps: changed at once, not on Save. */
	HubDirectory* m_directory = nullptr;
	QListWidget* m_hubLists = nullptr;
	QLineEdit* m_hubListUrl = nullptr;
	QPushButton* m_hubListRemove = nullptr;

	SuppressedUsers* m_suppressed = nullptr;
	QListWidget* m_suppressedList = nullptr;
	QPushButton* m_suppressedRemove = nullptr;
	QLabel* m_suppressedNone = nullptr;
	void showSuppressed();
	void showHubLists();
	QWidget* buildHubLists(QWidget* page);
	void showListing(const PeerPort& port);

	QLineEdit* m_downloadDir = nullptr;
	SpeedDial* m_dials[2] = {nullptr, nullptr};
	TransferBridge* m_transfers = nullptr;
	QTimer* m_ratePoll = nullptr;
	ThemePicker* m_theme = nullptr;

	UpdateBridge* m_updates = nullptr;
	QLabel* m_updateState = nullptr;
	UpdatePicture* m_updatePicture = nullptr;
	QPushButton* m_checkUpdates = nullptr;

	QListWidget* m_shareList = nullptr;
	QPushButton* m_removeShare = nullptr;
	QPushButton* m_renameShare = nullptr;

	bool m_loading = false;

	/* Connection modes sent and not yet answered; until then the core's last word is older than the page. */
	int m_modeUnanswered = 0;
};

}

#endif // HAVE_QUICKDC_QUI_SETTINGSVIEW_H
