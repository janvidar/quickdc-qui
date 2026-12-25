/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "settingsview.h"

#include "hubboards.h"
#include "reachabilitypanel.h"
#include "glyphs.h"
#include "richtext.h"
#include "theme.h"
#include "settingspictures.h"
#include "settingswidgets.h"
#include "themepicker.h"
#include "widgets.h"

#include <core/hubdirectory.h>
#include <core/suppressed.h>
#include <core/configbridge.h>
#include <core/dropbridge.h>
#include <core/shares.h>
#include <core/transferbridge.h>
#include <core/updatebridge.h>
#include <core/webproxy.h>
#include <core/home.h>
#include "autostart.h"
#include "translations.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLocale>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace {

/* Every key and default comes from Qdc::Settings, which takes the core's own schema. */
namespace S = Qdc::Settings;

constexpr int KIB = 1024;
constexpr int MIB = 1024 * 1024;

/* A page is a column this wide at most; a form spread over a wide window is hard to read. */
constexpr int PAGE_WIDTH = 640;

constexpr int TEXT_WIDTH = 340;
constexpr int NUMBER_WIDTH = 140;

QFormLayout* makeForm(QWidget* on)
{
	QFormLayout* form = new QFormLayout(on);
	form->setContentsMargins(0, 0, 0, 0);
	form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
	form->setLabelAlignment(Qt::AlignLeft);
	return form;
}

QSpinBox* makeNumber(QWidget* parent, int low, int high, const QString& suffix = QString())
{
	QSpinBox* spin = new QSpinBox(parent);
	spin->setRange(low, high);
	spin->setSuffix(suffix);
	spin->setMinimumWidth(NUMBER_WIDTH);
	spin->setKeyboardTracking(false);
	spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
	return spin;
}

/** The column a page's sections are stacked in. */
QVBoxLayout* stack(QWidget* page)
{
	QVBoxLayout* column = new QVBoxLayout(page);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(14);
	return column;
}

QLineEdit* makeText(QWidget* parent, int maxLength = 255)
{
	QLineEdit* edit = new QLineEdit(parent);
	edit->setMaxLength(maxLength);
	edit->setMinimumWidth(TEXT_WIDTH);
	return edit;
}

}

Qdc::SettingsView::SettingsView(ConfigBridge* config, Shares* shares, DropBridge* drop,
                                QWidget* parent)
	: View(parent)
	, m_config(config)
	, m_shares(shares)
	, m_drop(drop)
	, m_pages(new QListWidget(this))
	, m_stack(new QStackedWidget(this))
	, m_status(new QLabel(this))
{
	m_pages->setObjectName(QStringLiteral("settingsPages"));
	m_pages->setFixedWidth(180);
	m_pages->setFrameShape(QFrame::NoFrame);
	connect(m_pages, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);

	const bool reports = QApplication::instance() && QApplication::instance()->property("quickdcCrashReports").toBool();
	addPage(tr("Identity"), buildIdentity());
	addPage(tr("Connection"), buildConnection());
	addPage(tr("Local hub"), buildLocalHub());
	addPage(tr("Transfers and sharing"), buildTransfers());
	addPage(tr("Chat and boards"), buildChat());
	addPage(tr("Notifications"), buildNotifications());
	addPage(tr("Appearance"), buildAppearance());
	addPage(tr("Window and startup"), buildStartup());
	addPage(reports ? tr("Updates and diagnostics") : tr("Updates"), buildUpdates());
	m_pages->setCurrentRow(0);

	m_status->setObjectName(QStringLiteral("mutedText"));
	m_status->setContentsMargins(16, 0, 16, 12);
	m_status->hide();

	QVBoxLayout* right = new QVBoxLayout;
	right->setContentsMargins(0, 0, 0, 0);
	right->setSpacing(0);
	right->addWidget(m_stack, 1);
	right->addWidget(m_status);

	QHBoxLayout* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(m_pages);
	layout->addLayout(right, 1);

	if (m_drop)
	{
		connect(m_drop, &DropBridge::verdictChanged, m_reachability, &ReachabilityPanel::setVerdict);
		connect(m_drop, &DropBridge::checkFailed, m_reachability, &ReachabilityPanel::setFailure);
		connect(m_drop, &DropBridge::verdictChanged, m_diagram, &ConnectionDiagram::setVerdict);
		connect(m_drop, &DropBridge::checkFailed, m_diagram, [this] { m_diagram->setChecking(false); });
		connect(m_drop, &DropBridge::checkStarted, m_diagram, [this] { m_diagram->setChecking(true); });
		m_diagram->setVerdict(m_drop->verdict(false));
		m_diagram->setVerdict(m_drop->verdict(true));

		/* Only for a run that began: one the bridge declines reports nothing, and would leave this up. */
		connect(m_drop, &DropBridge::checkStarted, this, [this](bool) { m_reachability->setChecking(true); });

		m_reachability->setVerdict(m_drop->verdict(false));
		m_reachability->setVerdict(m_drop->verdict(true));

		connect(m_reachability, &ReachabilityPanel::checkRequested, m_drop, &DropBridge::recheck);
	}
	else
	{
		m_reachability->checkButton()->setEnabled(false);
	}

	if (!m_config)
	{
		m_stack->setEnabled(false);
		m_status->setText(tr("The configuration is not available."));
		m_status->show();
		return;
	}

	connect(m_config, &ConfigBridge::saveFailed, this, [this](ConfigStore store) {
		if (store != ConfigStore::Application) return;
		m_status->setText(tr("The configuration could not be written."));
		m_status->show();
	});

	/* A setting changed elsewhere - qdc, another window, the core itself - shows here too. */
	QTimer* reload = new QTimer(this);
	reload->setSingleShot(true);
	reload->setInterval(0);
	connect(reload, &QTimer::timeout, this, &SettingsView::load);
	connect(m_config, &ConfigBridge::changed, reload, [reload](ConfigStore store, const QString&, const QString&) {
		if (store == ConfigStore::Application) reload->start();
	});
	connect(m_config, &ConfigBridge::connectionModeChanged, this, [this] {
		if (m_modeUnanswered > 0) --m_modeUnanswered;
	});
	connect(m_config, &ConfigBridge::connectionModeChanged, reload, qOverload<>(&QTimer::start));
	connect(m_config, &ConfigBridge::peerPortChanged, this, &SettingsView::showPeerPort);

	load();
}

QString Qdc::SettingsView::title() const
{
	return tr("Settings");
}

Qdc::Glyph Qdc::SettingsView::glyph() const
{
	return Glyph::Settings;
}

void Qdc::SettingsView::addPage(const QString& name, QWidget* content)
{
	content->setFixedWidth(PAGE_WIDTH);

	QWidget* holder = new QWidget(this);
	QLabel* heading = new QLabel(name, holder);
	heading->setObjectName(QStringLiteral("settingsHeading"));

	QVBoxLayout* column = new QVBoxLayout(holder);
	column->setContentsMargins(28, 20, 28, 20);
	column->addWidget(heading);
	column->addWidget(content, 0, Qt::AlignLeft | Qt::AlignTop);
	column->addStretch(1);
	fitToText(holder, content);

	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidget(holder);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);

	m_stack->addWidget(scroll);

	QListWidgetItem* item = new QListWidgetItem(name, m_pages);
	item->setSizeHint(QSize(0, 34));
}

QWidget* Qdc::SettingsView::advancedSection(QWidget* content)
{
	QWidget* section = new QWidget(content->parentWidget());

	QToolButton* toggle = new QToolButton(section);
	toggle->setText(tr("More settings"));
	toggle->setCheckable(true);
	toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	toggle->setArrowType(Qt::RightArrow);
	toggle->setAutoRaise(true);

	content->setParent(section);
	content->hide();

	connect(toggle, &QToolButton::toggled, section, [toggle, content](bool open) {
		toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
		content->setVisible(open);
	});

	QVBoxLayout* layout = new QVBoxLayout(section);
	layout->setContentsMargins(0, 8, 0, 0);
	layout->addWidget(toggle, 0, Qt::AlignLeft);
	layout->addWidget(content);
	return section;
}

QLabel* Qdc::SettingsView::makeHint(const QString& text, QWidget* parent)
{
	QLabel* hint = Qdc::makeNote(text, parent);
	hint->setWordWrap(true);
	return hint;
}

void Qdc::SettingsView::bind(QLineEdit* field, const Settings::Text& setting)
{
	m_loaders.push_back([this, field, setting] {
		if (!field->hasFocus()) field->setText(m_config->read(setting));
	});

	connect(field, &QLineEdit::editingFinished, this, [this, field, setting] {
		const QString value = field->text().trimmed();
		if (!m_loading && value != m_config->read(setting)) m_config->write(setting, value);
	});
}

void Qdc::SettingsView::bind(QSpinBox* field, const Settings::Number& setting, int scale)
{
	m_loaders.push_back([this, field, setting, scale] {
		if (!field->hasFocus()) field->setValue(qMax(field->minimum(), m_config->read(setting) / scale));
	});

	connect(field, &QSpinBox::valueChanged, this, [this, setting, scale](int value) {
		if (!m_loading && value * scale != m_config->read(setting)) m_config->write(setting, value * scale);
	});
}

void Qdc::SettingsView::bind(QCheckBox* field, const Settings::Flag& setting)
{
	m_loaders.push_back([this, field, setting] { field->setChecked(m_config->read(setting)); });

	connect(field, &QCheckBox::toggled, this, [this, setting](bool on) {
		if (!m_loading && on != m_config->read(setting)) m_config->write(setting, on);
	});
}

QWidget* Qdc::SettingsView::buildIdentity()
{
	QWidget* page = new QWidget(this);

	ProfilePreview* preview = new ProfilePreview(page);

	QWidget* fields = new QWidget(page);
	QLineEdit* nickname = makeText(fields, 63);
	nickname->setObjectName(QStringLiteral("identityNickname"));
	nickname->setPlaceholderText(QString::fromUtf8(S::Nickname.fallback));
	QLineEdit* description = makeText(fields);
	description->setObjectName(QStringLiteral("identityDescription"));
	QLineEdit* email = makeText(fields, 127);
	email->setObjectName(QStringLiteral("identityEmail"));

	QFormLayout* form = makeForm(fields);
	form->setContentsMargins(0, 6, 0, 0);
	form->addRow(tr("Nickname"), nickname);
	form->addRow(tr("Description"), description);
	form->addRow(tr("E-mail"), email);

	m_clientId = new QLabel(page);
	m_clientId->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_clientId->setToolTip(tr("Derived from this installation's private key"));
	QFont mono = m_clientId->font();
	mono.setFamily(QStringLiteral("monospace"));
	m_clientId->setFont(mono);

	SettingsSection* profile = new SettingsSection(tr("How others see you"), page,
		tr("Shown to everyone on the hubs you join. A hub can be given another in its own settings."));
	profile->body()->addWidget(preview);
	profile->body()->addWidget(fields);

	SettingsSection* installation = new SettingsSection(tr("This installation"), page,
		tr("What hubs and users know this copy of QuickDC by, whatever nickname it uses."));
	installation->setPicture(sectionPicture(SectionArt::Key));
	installation->form()->addRow(tr("Client ID"), m_clientId);

	QVBoxLayout* column = stack(page);
	column->addWidget(profile);
	column->addWidget(installation);

	bind(nickname, S::Nickname);
	bind(description, S::Description);
	bind(email, S::Email);

	const auto showProfile = [preview, nickname, description, email] {
		const QString name = nickname->text().trimmed();
		preview->setProfile(name.isEmpty() ? nickname->placeholderText() : name,
		                    description->text().trimmed(), email->text().trimmed());
	};
	for (QLineEdit* field : {nickname, description, email})
		connect(field, &QLineEdit::textChanged, preview, showProfile);
	m_loaders.push_back(showProfile);

	m_loaders.push_back([this] {
		const QString cid = m_config->read(S::ClientId);
		m_clientId->setText(cid.isEmpty() ? tr("assigned on first connection") : cid);
	});

	return page;
}

QString Qdc::SettingsView::webProxyHint(const QString& proxy)
{
	if (proxy.isEmpty()) return QString();
	if (!isWebProxyUsable(proxy))
		return tr("This is not a proxy address, so hub lists, updates and crash reports are stopped "
			"until it is fixed. Start it with http:// or socks5://.");

	QString hint = tr("Hub lists, updates and crash reports go through this proxy, and never around it.");
	if (qApp->property("quickdcCrashReports").toBool())
		hint += QLatin1Char(' ') + (crashRoute(proxy).send
			? tr("Crash reports start using a new proxy after a restart.")
			: tr("Crash reports are kept on this computer instead, since sending them would let "
			     "other users of it see the user name and password."));
	return hint;
}

QWidget* Qdc::SettingsView::buildConnection()
{
	QWidget* page = new QWidget(this);

	m_mode = new ChoiceCards(page);
	m_mode->setObjectName(QStringLiteral("connectionMode"));
	m_mode->addChoice(static_cast<int>(NetworkMode::Automatic), tr("Automatic"),
	                  tr("Picks a port, forwards it and checks it for you"),
	                  connectionPicture(NetworkMode::Automatic));
	m_mode->addChoice(static_cast<int>(NetworkMode::Advanced), tr("Advanced"),
	                  tr("You choose the port and the forwarding"),
	                  connectionPicture(NetworkMode::Advanced));
	m_mode->addChoice(static_cast<int>(NetworkMode::Passive), tr("Passive"),
	                  tr("Only connects out, with nothing to set up"),
	                  connectionPicture(NetworkMode::Passive));
	m_mode->addChoice(static_cast<int>(NetworkMode::Tor), tr("Tor"),
	                  tr("Only connects out, and only through Tor"),
	                  connectionPicture(NetworkMode::Tor));

	m_diagram = new ConnectionDiagram(page);

	m_modeHint = makeHint(QString(), page);

	m_automaticPort = new QLabel(page);
	m_automaticPort->setObjectName(QStringLiteral("connectionPortInUse"));

	m_port = makeNumber(page, 1, 65535);
	m_port->setObjectName(QStringLiteral("connectionPort"));
	m_portStatus = new QLabel(page);
	m_portStatus->setObjectName(QStringLiteral("connectionPortStatus"));

	QHBoxLayout* portRow = new QHBoxLayout;
	m_portRow = portRow;
	portRow->setContentsMargins(0, 0, 0, 0);
	portRow->addWidget(m_port);
	portRow->addWidget(m_portStatus);
	portRow->addStretch(1);

	m_useUpnp = new QCheckBox(tr("Ask the router to forward the port (UPnP)"), page);
	m_useUpnp->setObjectName(QStringLiteral("connectionUpnp"));
	m_useUpnp->setToolTip(tr("Announces this machine to the local network to find the router"));

	QWidget* more = new QWidget(page);
	QLineEdit* bindTo = makeText(more, 63);
	bindTo->setObjectName(QStringLiteral("connectionBind"));
	bindTo->setPlaceholderText(QString::fromUtf8(S::Bind.fallback));
	QLineEdit* address = makeText(more, 63);
	address->setObjectName(QStringLiteral("connectionAddress"));
	address->setPlaceholderText(tr("Detected automatically"));
	m_forceActive = new QCheckBox(tr("Always tell hubs I can be connected to"), more);
	m_forceActive->setObjectName(QStringLiteral("connectionForceActive"));
	m_forceActive->setToolTip(tr("Whatever the check says. If it is wrong, peers fail to reach you."));

	QFormLayout* moreForm = makeForm(more);
	moreForm->addRow(tr("Bind to"), bindTo);
	moreForm->addRow(tr("External address"), address);
	moreForm->addRow(QString(), m_forceActive);
	m_advancedMore = advancedSection(more);

	QLineEdit* proxy = makeText(page, 1024);
	proxy->setObjectName(QStringLiteral("connectionWebProxy"));
	proxy->setPlaceholderText(tr("None, e.g. http://proxy.example:3128"));
	proxy->setMinimumWidth(320);
	proxy->setToolTip(tr("http://host:port or socks5://host:port, with user:password@ before the host if it needs one"));
	QLabel* proxyHint = makeHint(QString(), page);
	proxyHint->setObjectName(QStringLiteral("connectionWebProxyHint"));

	m_builtInTor = new QCheckBox(tr("Use QuickDC's own Tor"), page);
	m_builtInTor->setObjectName(QStringLiteral("connectionBuiltInTor"));
	m_builtInTor->setToolTip(tr("QuickDC starts Tor itself and stops it when it quits. Turn this off to use "
	                            "a Tor already running on this computer, such as the Tor service or Tor Browser."));

	m_torStatus = new QLabel(page);
	m_torStatus->setObjectName(QStringLiteral("connectionTorStatus"));
	m_torStatus->setWordWrap(true);
	m_torStatus->setMinimumWidth(460);
	m_torStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

	QLineEdit* tor = makeText(page, 255);
	tor->setObjectName(QStringLiteral("connectionTorProxy"));
	tor->setPlaceholderText(QString::fromUtf8(S::TorProxy.fallback));
	tor->setToolTip(tr("Where Tor's SOCKS port is: 127.0.0.1:9050 for the Tor service, 127.0.0.1:9150 for Tor Browser"));
	m_torProxy = tor;

	QLineEdit* control = makeText(page, 255);
	control->setObjectName(QStringLiteral("connectionTorControl"));
	control->setPlaceholderText(QString::fromUtf8(S::TorControl.fallback));
	control->setToolTip(tr("Where Tor's control port is, which makes the onion address: 127.0.0.1:9051 "
	                       "for the Tor service, 127.0.0.1:9151 for Tor Browser"));
	m_torControl = control;

	QLineEdit* controlPassword = makeText(page, 255);
	controlPassword->setObjectName(QStringLiteral("connectionTorControlPassword"));
	controlPassword->setEchoMode(QLineEdit::Password);
	controlPassword->setPlaceholderText(tr("None; Tor's cookie file is used"));
	m_torPassword = controlPassword;

	m_onionAddress = new QLabel(page);
	m_onionAddress->setObjectName(QStringLiteral("connectionOnionAddress"));
	m_onionAddress->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_onionAddress->setWordWrap(true);
	m_onionAddress->setMinimumWidth(460);

	m_reachability = new ReachabilityPanel(page);

	SettingsSection* how = new SettingsSection(tr("How you connect"), page);
	how->body()->addWidget(m_mode);
	how->body()->addWidget(m_modeHint);

	SettingsSection* reach = new SettingsSection(tr("Who can reach you"), page);
	m_connectionForm = new QFormLayout;
	m_connectionForm->setContentsMargins(0, 8, 0, 0);
	m_connectionForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
	m_connectionForm->setLabelAlignment(Qt::AlignLeft);
	m_connectionForm->addRow(tr("Port"), m_automaticPort);
	m_connectionForm->addRow(tr("Port"), portRow);
	m_connectionForm->addRow(QString(), m_useUpnp);
	m_connectionForm->addRow(QString(), m_builtInTor);
	m_connectionForm->addRow(tr("Tor"), m_torStatus);
	m_connectionForm->addRow(tr("Tor proxy"), tor);
	m_connectionForm->addRow(tr("Tor control"), control);
	m_connectionForm->addRow(tr("Control password"), controlPassword);
	m_connectionForm->addRow(tr("Onion address"), m_onionAddress);
	reach->body()->addWidget(m_diagram);
	QLabel* says = makeHint(m_diagram->summary(), page);
	says->setObjectName(QStringLiteral("connectionDiagramSays"));
	connect(m_diagram, &ConnectionDiagram::changed, says, [this, says] { says->setText(m_diagram->summary()); });
	reach->body()->addWidget(says);
	reach->body()->addLayout(m_connectionForm);
	reach->body()->addWidget(m_reachability);
	reach->body()->addWidget(m_advancedMore);

	SettingsSection* web = new SettingsSection(tr("Web proxy"), page,
		tr("Hub lists, updates and crash reports can go through a proxy; hubs and transfers always "
		   "connect directly. For an HTTP proxy write http://host:port, for a SOCKS5 proxy "
		   "socks5://host:port. The host can be a name or an IP address. If the proxy asks for a "
		   "login, put user:password@ before the host. Leave it empty to connect directly."));
	web->form()->addRow(tr("Proxy"), proxy);
	web->form()->addRow(proxyHint);
	m_webSection = web;

	QVBoxLayout* column = stack(page);
	column->addWidget(how);
	column->addWidget(reach);
	column->addWidget(web);
	column->addWidget(buildHubLists(page));

	bind(proxy, S::WebProxy);
	const auto describeProxy = [proxy, proxyHint] {
		proxyHint->setText(webProxyHint(proxy->text().trimmed()));
		proxyHint->setVisible(!proxyHint->text().isEmpty());
	};
	connect(proxy, &QLineEdit::textChanged, this, describeProxy);
	m_loaders.push_back(describeProxy);

	bind(m_builtInTor, S::BuiltInTor);
	connect(m_builtInTor, &QCheckBox::toggled, this, [this] { applyConnectionMode(); showPeerPort(); });
	bind(tor, S::TorProxy);
	bind(control, S::TorControl);
	bind(controlPassword, S::TorControlPassword);
	bind(m_port, S::Port);
	bind(bindTo, S::Bind);
	bind(address, S::Address);

	connect(m_mode, &ChoiceCards::activated, this, [this] {
		applyConnectionMode();
		submitConnectionMode();
		showPeerPort();
	});
	connect(m_useUpnp, &QCheckBox::toggled, this, &SettingsView::submitConnectionMode);
	connect(m_useUpnp, &QCheckBox::toggled, this, [this](bool upnp) {
		m_diagram->setMode(static_cast<NetworkMode>(m_mode->currentValue()), upnp);
	});
	connect(m_forceActive, &QCheckBox::toggled, this, &SettingsView::submitConnectionMode);

	m_loaders.push_back([this] {
		if (m_modeUnanswered > 0) return;

		const ConnectionMode connection = m_config->connectionMode();
		m_mode->setCurrentValue(static_cast<int>(connection.mode));
		m_useUpnp->setChecked(connection.useUpnp);
		m_forceActive->setChecked(connection.forceActive);
	});

	return page;
}

void Qdc::SettingsView::submitConnectionMode()
{
	if (m_loading || !m_config) return;

	/* Always sent: what the core last reported may not include a choice still on its way. */
	const NetworkMode mode = static_cast<NetworkMode>(m_mode->currentValue());
	if (m_config->setConnectionMode(mode, m_useUpnp->isChecked(), m_forceActive->isChecked()))
		++m_modeUnanswered;
}

void Qdc::SettingsView::applyConnectionMode()
{
	const NetworkMode mode = static_cast<NetworkMode>(m_mode->currentValue());
	const QString server = m_config ? m_config->connectionMode().reachabilityServer : QString();

	const bool advanced = mode == NetworkMode::Advanced;
	m_connectionForm->setRowVisible(m_automaticPort, mode == NetworkMode::Automatic);
	m_connectionForm->setRowVisible(m_portRow, advanced);
	m_connectionForm->setRowVisible(m_useUpnp, advanced);
	const bool tor = mode == NetworkMode::Tor;
	const bool ownTor = m_builtInTor->isChecked();
	m_connectionForm->setRowVisible(m_builtInTor, tor);
	m_connectionForm->setRowVisible(m_torStatus, tor && ownTor);
	m_connectionForm->setRowVisible(m_torProxy, tor && !ownTor);
	m_connectionForm->setRowVisible(m_torControl, tor && !ownTor);
	m_connectionForm->setRowVisible(m_torPassword, tor && !ownTor);
	m_connectionForm->setRowVisible(m_onionAddress, mode == NetworkMode::Tor);
	m_advancedMore->setVisible(advanced);
	m_reachability->setShowPorts(mode != NetworkMode::Passive && mode != NetworkMode::Tor);
	/* Nothing is checked in Tor mode, and the web proxy gives way to Tor. */
	m_reachability->setVisible(mode != NetworkMode::Tor);
	m_webSection->setVisible(mode != NetworkMode::Tor);
	m_diagram->setMode(mode, mode == NetworkMode::Automatic || m_useUpnp->isChecked());

	if (mode == NetworkMode::Automatic)
		m_modeHint->setText(server.isEmpty() ? tr("Picks a port and asks the router to forward it.")
		                                     : tr("Picks a port, asks the router to forward it, and checks it with %1.").arg(server));
	else if (mode == NetworkMode::Passive)
		m_modeHint->setText(tr("Peers cannot connect to you, so transfers with other passive users do not work."));
	else if (mode == NetworkMode::Tor)
		m_modeHint->setText(m_builtInTor->isChecked()
			? tr("Everything goes through Tor, which QuickDC runs itself; nothing connects until it has, and "
			     "a crash is reported at the next start. Your nickname and share still identify you.")
			: tr("Hubs, users, hub lists, updates and crash reports are all reached through Tor, "
			     "which has to be running. If Tor cannot be reached, nothing connects. "
			     "Your nickname and share still identify you to anyone who sees them."));
	if (m_config && m_config->connectionMode().forRun && m_config->connectionMode().mode == mode)
		m_modeHint->setText(m_modeHint->text() + QLatin1Char(' ')
			+ tr("QuickDC was started in this mode, and it lasts until you quit; choosing one here is kept."));
	m_modeHint->setVisible(mode != NetworkMode::Advanced);
}

void Qdc::SettingsView::showListing(const PeerPort& port)
{
	if (!m_listingStatus) return;

	const QString state = port.hubListing;
	const QString at = port.hubListingAddress;
	const QString said = port.hubListingMessage;
	QString text;

	if (state == QLatin1String("waiting"))
		text = tr("Not listed yet: %1.").arg(said);
	else if (state == QLatin1String("registering"))
		text = tr("Telling the hub list about %1...").arg(at);
	else if (state == QLatin1String("accepted"))
		text = tr("The hub list has %1, and shows the hub once it has checked that it is there.").arg(at);
	else if (state == QLatin1String("refused"))
		text = tr("The hub list would not take it: %1.").arg(said);
	else if (state == QLatin1String("failed"))
		text = tr("Not listed: %1. It is tried again within the hour.").arg(said);

	m_listingStatus->setText(text);
	m_listingStatus->setVisible(!text.isEmpty());
}

QWidget* Qdc::SettingsView::buildHubLists(QWidget* page)
{
	SettingsSection* lists = new SettingsSection(tr("Hub lists"), page,
		tr("Where the public hubs on Home come from. Every list is read and merged; where two describe "
		   "the same hub, the one higher up is believed. Changes take effect at once."));

	m_hubLists = new QListWidget(page);
	m_hubLists->setObjectName(QStringLiteral("hubListSources"));
	m_hubLists->setMinimumHeight(90);
	m_hubLists->setMaximumHeight(160);

	m_hubListUrl = makeText(page);
	m_hubListUrl->setObjectName(QStringLiteral("hubListUrl"));
	m_hubListUrl->setPlaceholderText(QStringLiteral("https://example.org/hublist.xml.bz2"));

	QPushButton* add = new QPushButton(tr("Add"), page);
	add->setObjectName(QStringLiteral("hubListAdd"));
	m_hubListRemove = new QPushButton(tr("Remove"), page);
	m_hubListRemove->setObjectName(QStringLiteral("hubListRemove"));
	QPushButton* reset = new QPushButton(tr("Use the default"), page);
	reset->setObjectName(QStringLiteral("hubListReset"));

	QHBoxLayout* adding = new QHBoxLayout;
	adding->setContentsMargins(0, 0, 0, 0);
	adding->addWidget(m_hubListUrl, 1);
	adding->addWidget(add);
	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->addWidget(m_hubListRemove);
	buttons->addStretch(1);
	buttons->addWidget(reset);

	lists->body()->addWidget(m_hubLists);
	lists->body()->addLayout(buttons);
	lists->body()->addLayout(adding);

	const auto adds = [this] {
		const QString url = m_hubListUrl->text().trimmed();
		if (url.isEmpty() || !m_directory) return;
		m_directory->addSource(url);
		m_hubListUrl->clear();
	};
	connect(add, &QPushButton::clicked, this, adds);
	connect(m_hubListUrl, &QLineEdit::returnPressed, this, adds);
	connect(m_hubListRemove, &QPushButton::clicked, this, [this] {
		QListWidgetItem* item = m_hubLists->currentItem();
		if (item && m_directory) m_directory->removeSource(item->data(Qt::UserRole).toString());
	});
	connect(reset, &QPushButton::clicked, this, [this] { if (m_directory) m_directory->resetSources(); });
	connect(m_hubLists, &QListWidget::currentRowChanged, this,
	        [this](int row) { m_hubListRemove->setEnabled(row >= 0); });

	showHubLists();
	return lists;
}

void Qdc::SettingsView::setSuppressedUsers(SuppressedUsers* suppressed)
{
	if (m_suppressed) disconnect(m_suppressed, nullptr, this, nullptr);
	m_suppressed = suppressed;
	if (m_suppressed) connect(m_suppressed, &SuppressedUsers::changed, this, &SettingsView::showSuppressed);
	showSuppressed();
}

void Qdc::SettingsView::showSuppressed()
{
	if (!m_suppressedList) return;

	m_suppressedList->clear();
	const QList<SuppressedUsers::Entry> entries = m_suppressed ? m_suppressed->entries() : QList<SuppressedUsers::Entry>();
	for (const SuppressedUsers::Entry& entry : entries)
	{
		QListWidgetItem* item = new QListWidgetItem(RichText::displayText(entry.nick), m_suppressedList);
		item->setData(Qt::UserRole, entry.key);
		item->setToolTip(entry.key);
	}

	m_suppressedList->setVisible(!entries.isEmpty());
	m_suppressedRemove->setVisible(!entries.isEmpty());
	m_suppressedRemove->setEnabled(m_suppressedList->currentRow() >= 0);
	m_suppressedNone->setVisible(entries.isEmpty());
}

void Qdc::SettingsView::setHubDirectory(HubDirectory* directory)
{
	if (m_directory) disconnect(m_directory, nullptr, this, nullptr);
	m_directory = directory;
	if (m_directory) connect(m_directory, &HubDirectory::sourcesChanged, this, &SettingsView::showHubLists);
	showHubLists();
}

void Qdc::SettingsView::showHubLists()
{
	if (!m_hubLists) return;

	const QString selected = m_hubLists->currentItem()
		? m_hubLists->currentItem()->data(Qt::UserRole).toString() : QString();
	m_hubLists->clear();

	const QList<HubListSource> sources = m_directory ? m_directory->sources() : QList<HubListSource>();
	for (const HubListSource& source : sources)
	{
		QListWidgetItem* item = new QListWidgetItem(source.url, m_hubLists);
		item->setData(Qt::UserRole, source.url);
		const QString how = !source.error.isEmpty() ? tr("Failed: %1").arg(source.error)
			: source.fetching ? tr("Being fetched")
			: !source.waiting.isEmpty() ? tr("Waiting: %1").arg(source.waiting)
			: source.fetched.isValid() ? tr("%n hub(s), fetched %1", nullptr, source.hubs)
			                               .arg(QLocale().toString(source.fetched, QLocale::ShortFormat))
			: tr("Not fetched yet");
		item->setToolTip(how);
		if (source.url == selected) m_hubLists->setCurrentItem(item);
	}

	m_hubListRemove->setEnabled(m_hubLists->currentRow() >= 0);
}

void Qdc::SettingsView::showPeerPort()
{
	if (!m_config) return;

	const PeerPort port = m_config->peerPort();
	m_diagram->setPort(port.bound);
	showListing(port);

	if (!port.bound)
	{
		m_portStatus->setText(tr("Not listening"));
		m_automaticPort->setText(tr("Not listening"));
	}
	else if (port.configured && port.bound != port.configured)
	{
		m_portStatus->setText(tr("%1 is in use, listening on %2").arg(port.configured).arg(port.bound));
		m_automaticPort->setText(tr("%1 (%2 is in use)").arg(port.bound).arg(port.configured));
	}
	else
	{
		m_portStatus->setText(tr("Listening"));
		m_automaticPort->setText(QString::number(port.bound));
	}

	if (port.bound && port.udp && port.udp != port.bound)
		m_automaticPort->setText(tr("%1, searches on UDP %2").arg(m_automaticPort->text()).arg(port.udp));

	if (port.tor == QLatin1String("ready"))
		m_torStatus->setText(tr("Connected"));
	else if (port.tor == QLatin1String("connecting"))
		m_torStatus->setText(tr("Connecting: %1% (%2)").arg(port.torProgress).arg(port.torSummary));
	else if (port.tor == QLatin1String("failed"))
		m_torStatus->setText(tr("Not running: %1. Trying again shortly.").arg(port.torProblem));
	else
		m_torStatus->setText(tr("Starting..."));

	/* Our own Tor not there yet is the reason for no address, rather than Tor taking its time. */
	const QString waiting = port.tor == QLatin1String("failed") ? tr("None: Tor is not running")
		: (port.tor == QLatin1String("starting") || port.tor == QLatin1String("connecting"))
		? tr("None yet: waiting for Tor to connect") : tr("Asking Tor for one...");

	if (!port.onion.isEmpty())
		m_onionAddress->setText(QStringLiteral("%1:%2").arg(port.onion).arg(port.onionPort));
	else if (!port.onionProblem.isEmpty())
		m_onionAddress->setText(tr("None yet: %1").arg(port.onionProblem));
	else
		m_onionAddress->setText(port.bound ? waiting : tr("None: nothing is listening"));

	if (m_hubPicture) m_hubPicture->setPort(port.bound);

	if (m_hubOnion)
	{
		const bool tor = static_cast<NetworkMode>(m_mode->currentValue()) == NetworkMode::Tor;
		m_hubOnion->setVisible(tor);
		m_hubOnionLabel->setVisible(tor);
		/* An address has nowhere to break, and wrapped would lose its port; a reason does. */
		m_hubOnion->setWordWrap(port.hubOnion.isEmpty());
		if (!port.hubOnion.isEmpty())
			m_hubOnion->setText(QStringLiteral("adc://%1:%2").arg(port.hubOnion).arg(port.hubOnionPort));
		else if (!port.hubOnionProblem.isEmpty())
			m_hubOnion->setText(tr("None yet: %1").arg(port.hubOnionProblem));
		else
			m_hubOnion->setText(m_localHub->isChecked() ? waiting : tr("None: the hub is off"));
	}

	if (m_localHubHint)
		m_localHubHint->setText(static_cast<NetworkMode>(m_mode->currentValue()) == NetworkMode::Tor
			? tr("In Tor mode, anyone given the onion address can join, and this computer can; there is no password.")
			: port.bound
			? tr("Anyone who can reach port %1 can join; there is no password.").arg(port.bound)
			: tr("Anyone who can reach the client's port can join; there is no password."));
}

QWidget* Qdc::SettingsView::buildLocalHub()
{
	QWidget* page = new QWidget(this);

	m_localHub = new QCheckBox(tr("Run a hub on this computer"), page);
	m_localHub->setObjectName(QStringLiteral("localHubEnabled"));

	m_localHubFields = new QWidget(page);

	QLineEdit* name = makeText(m_localHubFields, 63);
	name->setPlaceholderText(QString::fromUtf8(S::HubName.fallback));
	QLineEdit* description = makeText(m_localHubFields);
	description->setPlaceholderText(QString::fromUtf8(S::HubDescription.fallback));

	QWidget* limits = new QWidget(m_localHubFields);
	QSpinBox* users = makeNumber(limits, 1, 65536);
	users->setObjectName(QStringLiteral("localHubUsers"));
	QSpinBox* history = makeNumber(limits, 0, 65536, tr(" lines"));
	history->setSpecialValueText(tr("none"));
	QSpinBox* perAddress = makeNumber(limits, 1, 65536);
	QSpinBox* handshakes = makeNumber(limits, 1, 65536);
	QSpinBox* handshakeTimeout = makeNumber(limits, 0, 86400, tr(" s"));
	handshakeTimeout->setSpecialValueText(tr("no limit"));
	QSpinBox* idleTimeout = makeNumber(limits, 0, 86400, tr(" s"));
	idleTimeout->setSpecialValueText(tr("no limit"));
	QSpinBox* linger = makeNumber(limits, 0, 86400, tr(" s"));
	linger->setSpecialValueText(tr("no limit"));
	QSpinBox* sendQueue = makeNumber(limits, 4, 16 * KIB, tr(" KiB"));
	sendQueue->setSingleStep(4);
	sendQueue->setObjectName(QStringLiteral("localHubSendQueue"));
	sendQueue->setToolTip(tr("Beyond this, only the most important messages go to that person"));
	QCheckBox* checkClaims = new QCheckBox(tr("Check that clients can be connected to"), limits);

	QFormLayout* limitForm = makeForm(limits);
	limitForm->addRow(tr("Users at most"), users);
	limitForm->addRow(tr("Chat shown on arrival"), history);
	limitForm->addRow(tr("Connections per address"), perAddress);
	limitForm->addRow(tr("Logins at once"), handshakes);
	limitForm->addRow(tr("Login timeout"), handshakeTimeout);
	limitForm->addRow(tr("Idle timeout"), idleTimeout);
	limitForm->addRow(tr("Kick grace"), linger);
	limitForm->addRow(tr("Send queue per user"), sendQueue);
	limitForm->addRow(QString(), checkClaims);

	m_localHubHint = makeHint(QString(), m_localHubFields);

	m_hubOnion = new QLabel(m_localHubFields);
	m_hubOnion->setObjectName(QStringLiteral("localHubOnionAddress"));
	m_hubOnion->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_hubOnion->setWordWrap(true);
	m_hubOnion->setMinimumWidth(460);
	m_hubOnion->setToolTip(tr("Tor users join at this address. It is the hub's own, and does not lead to you."));
	m_hubOnionLabel = new QLabel(tr("Onion address"), m_localHubFields);

	QFormLayout* form = makeForm(m_localHubFields);
	form->addRow(tr("Name"), name);
	form->addRow(tr("Description"), description);
	form->addRow(m_hubOnionLabel, m_hubOnion);
	form->addRow(m_localHubHint);
	form->addRow(advancedSection(limits));

	connect(m_localHub, &QCheckBox::toggled, m_localHubFields, &QWidget::setEnabled);

	m_hubPicture = new HubPicture(page);
	const auto showHub = [this, name, users] {
		const QString called = name->text().trimmed();
		m_hubPicture->setName(called.isEmpty() ? name->placeholderText() : called);
		m_hubPicture->setCapacity(users->value());
		m_hubPicture->setRunning(m_localHub->isChecked());
	};
	connect(m_localHub, &QCheckBox::toggled, m_hubPicture, showHub);
	connect(name, &QLineEdit::textChanged, m_hubPicture, showHub);
	connect(users, &QSpinBox::valueChanged, m_hubPicture, showHub);

	SettingsSection* hub = new SettingsSection(tr("A hub of your own"), page,
		tr("Others on your network, or anyone who can reach you, can join it and chat and share."));
	hub->body()->addWidget(m_hubPicture);
	hub->body()->addWidget(m_localHub);
	hub->body()->addWidget(m_localHubFields);

	/*
	 * Listing it publicly. Off unless asked for, and said plainly why: a listing is
	 * a public statement of where the hub - and so this computer - can be found.
	 */
	m_listed = new QCheckBox(tr("List this hub on a public hub list"), page);
	m_listed->setObjectName(QStringLiteral("localHubListed"));
	m_listingFields = new QWidget(page);
	QLineEdit* publicAddress = makeText(m_listingFields);
	publicAddress->setObjectName(QStringLiteral("localHubPublicAddress"));
	publicAddress->setPlaceholderText(tr("Found by the reachability check"));
	publicAddress->setToolTip(tr("A host name or address, with :port if it is not the one the hub listens on. "
	                             "Leave it empty to use the address the reachability check finds open."));
	QLineEdit* listServer = makeText(m_listingFields);
	listServer->setObjectName(QStringLiteral("localHubListServer"));
	listServer->setPlaceholderText(QString::fromUtf8(S::HubListServer.fallback));
	m_listingStatus = makeHint(QString(), m_listingFields);
	m_listingStatus->setObjectName(QStringLiteral("localHubListingStatus"));
	m_listingStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

	QFormLayout* listingForm = makeForm(m_listingFields);
	listingForm->addRow(tr("Public address"), publicAddress);
	listingForm->addRow(tr("Hub list"), listServer);
	listingForm->addRow(m_listingStatus);

	SettingsSection* listing = new SettingsSection(tr("Found by anyone"), page,
		tr("A hub list shows the hub to everyone who browses it, with its name, description and address - "
		   "which is where this computer can be reached. The list checks that the hub is really there "
		   "before showing it. Not in Tor mode."));
	listing->body()->addWidget(m_listed);
	listing->body()->addWidget(m_listingFields);

	const auto enableListing = [this] {
		m_listed->setEnabled(m_localHub->isChecked());
		m_listingFields->setEnabled(m_localHub->isChecked() && m_listed->isChecked());
	};
	connect(m_localHub, &QCheckBox::toggled, this, enableListing);
	connect(m_listed, &QCheckBox::toggled, this, enableListing);

	m_hubBoards = new HubBoards(m_config, page);
	SettingsSection* boards = new SettingsSection(tr("Bulletin boards"), page,
		tr("Boards on the hub, where people post and reply in threads that stay. Everyone on the hub "
		   "sees a board as soon as it is added, and it goes from them when it is removed."));
	boards->body()->addWidget(m_hubBoards);
	connect(m_localHub, &QCheckBox::toggled, m_hubBoards, &QWidget::setEnabled);

	QVBoxLayout* column = stack(page);
	column->addWidget(hub);
	column->addWidget(boards);
	column->addWidget(listing);

	bind(m_listed, S::HubListed);
	bind(publicAddress, S::HubPublicAddress);
	bind(listServer, S::HubListServer);
	m_loaders.push_back(enableListing);

	bind(m_localHub, S::HubEnabled);
	bind(name, S::HubName);
	bind(description, S::HubDescription);
	bind(users, S::HubMaxUsers);
	bind(history, S::HubMaxHistory);
	bind(perAddress, S::HubMaxPerAddress);
	bind(handshakes, S::HubMaxHandshakes);
	bind(handshakeTimeout, S::HubHandshakeTimeout);
	bind(idleTimeout, S::HubIdleTimeout);
	bind(linger, S::HubLingerTimeout);
	bind(sendQueue, S::HubMaxSendQueue, KIB);
	bind(checkClaims, S::HubCheckClaims);
	m_loaders.push_back(showHub);

	return page;
}

QWidget* Qdc::SettingsView::buildTransfers()
{
	QWidget* page = new QWidget(this);

	SettingsSection* speed = new SettingsSection(tr("How fast"), page,
		tr("All uploads together, and all downloads together, are kept under a limit when one is set. "
		   "Chat and searches are never slowed."));
	QHBoxLayout* dials = new QHBoxLayout;
	dials->setContentsMargins(0, 0, 0, 0);
	dials->setSpacing(24);
	dials->addLayout(speedLimit(page, true), 1);
	dials->addLayout(speedLimit(page, false), 1);
	speed->body()->addLayout(dials);

	QSpinBox* uploadSlots = makeNumber(page, 0, 999);
	uploadSlots->setObjectName(QStringLiteral("transfersSlots"));
	uploadSlots->setToolTip(tr("How many people may download from you at once"));
	uploadSlots->setSpecialValueText(tr("no limit"));
	QSpinBox* downloads = makeNumber(page, 1, 999);
	downloads->setObjectName(QStringLiteral("transfersDownloads"));
	downloads->setToolTip(tr("How many peers to download from at once"));

	SeatsPicture* uploadSeats = new SeatsPicture(SeatsPicture::Kind::Uploads, page);
	SeatsPicture* downloadSeats = new SeatsPicture(SeatsPicture::Kind::Downloads, page);
	connect(uploadSlots, &QSpinBox::valueChanged, uploadSeats, &SeatsPicture::setCount);
	connect(downloads, &QSpinBox::valueChanged, downloadSeats, &SeatsPicture::setCount);

	const auto beside = [](QSpinBox* number, QWidget* picture) {
		QHBoxLayout* row = new QHBoxLayout;
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(14);
		row->addWidget(number);
		row->addWidget(picture, 1);
		return row;
	};

	QWidget* more = new QWidget(page);
	QSpinBox* chunk = makeNumber(more, 64, 65536, tr(" KiB"));
	chunk->setObjectName(QStringLiteral("transfersChunk"));
	chunk->setSingleStep(64);
	chunk->setToolTip(tr("The least asked of a peer at a time; fast peers are asked for more"));
	makeForm(more)->addRow(tr("Smallest chunk"), chunk);

	SettingsSection* pace = new SettingsSection(tr("At the same time"), page);
	pace->form()->addRow(tr("Upload slots"), beside(uploadSlots, uploadSeats));
	pace->form()->addRow(tr("Downloads at once"), beside(downloads, downloadSeats));
	pace->form()->addRow(advancedSection(more));

	m_downloadDir = makeText(page, 4096);
	m_downloadDir->setObjectName(QStringLiteral("transfersDirectory"));
	m_downloadDir->setPlaceholderText(Home::downloads());
	QPushButton* browse = new QPushButton(tr("Browse…"), page);
	connect(browse, &QPushButton::clicked, this, &SettingsView::chooseDownloadDirectory);

	QHBoxLayout* directoryRow = new QHBoxLayout;
	directoryRow->setContentsMargins(0, 0, 0, 0);
	directoryRow->addWidget(m_downloadDir);
	directoryRow->addWidget(browse);

	SettingsSection* where = new SettingsSection(tr("Where downloads go"), page);
	where->setPicture(sectionPicture(SectionArt::Downloads));
	where->form()->addRow(tr("Save downloads to"), directoryRow);

	QVBoxLayout* column = stack(page);
	column->addWidget(speed);
	column->addWidget(pace);
	column->addWidget(where);
	column->addWidget(buildSharedFolders(page));

	bind(uploadSlots, S::Slots);
	bind(downloads, S::MaxDownloads);
	bind(chunk, S::ChunkSize, KIB);
	bind(m_downloadDir, S::DownloadDirectory);
	m_loaders.push_back([uploadSlots, uploadSeats, downloads, downloadSeats] {
		uploadSeats->setCount(uploadSlots->value());
		downloadSeats->setCount(downloads->value());
	});

	return page;
}

QLayout* Qdc::SettingsView::speedLimit(QWidget* page, bool upload)
{
	const Settings::Number& setting = upload ? S::UploadLimit : S::DownloadLimit;

	SpeedDial* dial = new SpeedDial(upload, page);
	m_dials[upload ? 0 : 1] = dial;
	QCheckBox* limited = new QCheckBox(upload ? tr("Limit uploads to") : tr("Limit downloads to"), page);
	limited->setObjectName(upload ? QStringLiteral("transfersLimitUploads") : QStringLiteral("transfersLimitDownloads"));
	QSpinBox* rate = makeNumber(page, 1, 2000000, tr(" KiB/s"));
	rate->setObjectName(upload ? QStringLiteral("transfersUploadLimit") : QStringLiteral("transfersDownloadLimit"));
	rate->setMinimumWidth(110);
	rate->setValue(1024);
	rate->setEnabled(false);

	QHBoxLayout* controls = new QHBoxLayout;
	controls->setContentsMargins(0, 0, 0, 0);
	controls->addStretch(1);
	controls->addWidget(limited);
	controls->addWidget(rate);
	controls->addStretch(1);

	QVBoxLayout* column = new QVBoxLayout;
	column->setContentsMargins(0, 0, 0, 0);
	column->addWidget(dial);
	column->addLayout(controls);

	const auto shown = [limited, rate] { return limited->isChecked() ? quint64(rate->value()) * KIB : 0; };
	const auto submit = [this, setting, shown, dial] {
		dial->setLimit(shown());
		const int value = int(qMin<quint64>(shown(), std::numeric_limits<int>::max()));
		if (!m_loading && value != m_config->read(setting)) m_config->write(setting, value);
	};

	connect(limited, &QCheckBox::toggled, rate, &QWidget::setEnabled);
	connect(limited, &QCheckBox::toggled, this, submit);
	connect(rate, &QSpinBox::valueChanged, this, submit);

	m_loaders.push_back([this, setting, limited, rate, dial] {
		const int stored = qMax(0, m_config->read(setting));
		limited->setChecked(stored > 0);
		rate->setEnabled(stored > 0);
		if (stored > 0 && !rate->hasFocus()) rate->setValue(qMax(1, stored / KIB));
		dial->setLimit(quint64(stored));
	});

	return column;
}

Qdc::SettingsSection* Qdc::SettingsView::buildSharedFolders(QWidget* page)
{
	m_shareList = new QListWidget(page);
	m_shareList->setObjectName(QStringLiteral("sharingFolders"));
	m_shareList->setSelectionMode(QAbstractItemView::SingleSelection);
	m_shareList->setMinimumHeight(240);

	QPushButton* add = new QPushButton(tr("Add folder…"), page);
	m_renameShare = new QPushButton(tr("Rename…"), page);
	m_removeShare = new QPushButton(tr("Remove"), page);
	connect(add, &QPushButton::clicked, this, &SettingsView::addShare);
	connect(m_renameShare, &QPushButton::clicked, this, &SettingsView::renameSelectedShare);
	connect(m_removeShare, &QPushButton::clicked, this, &SettingsView::removeSelectedShare);

	const auto followSelection = [this] {
		const bool chosen = m_shareList->currentRow() >= 0;
		m_removeShare->setEnabled(chosen);
		m_renameShare->setEnabled(chosen);
	};
	connect(m_shareList, &QListWidget::currentRowChanged, this, followSelection);
	followSelection();

	QVBoxLayout* buttons = new QVBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->addWidget(add);
	buttons->addWidget(m_renameShare);
	buttons->addWidget(m_removeShare);
	buttons->addStretch(1);

	SettingsSection* folders = new SettingsSection(tr("Shared folders"), page,
		tr("Everyone on the hubs you join can browse and download what is in these folders."));
	folders->setPicture(sectionPicture(SectionArt::Folder));
	QHBoxLayout* row = new QHBoxLayout;
	row->setContentsMargins(0, 0, 0, 0);
	row->addWidget(m_shareList, 1);
	row->addLayout(buttons);
	folders->body()->addLayout(row);

	if (m_shares)
	{
		connect(m_shares, &Shares::changed, this, &SettingsView::refreshShareList);
		connect(m_shares, &Shares::refused, this, [this](const QString& path, ShareRefusal why) {
			if (why == ShareRefusal::Other) return;

			QMessageBox::information(this, tr("Share a folder"), why == ShareRefusal::NotAFolder
				? tr("'%1' is not a folder that can be shared.").arg(path)
				: tr("'%1' is already shared, or is inside a folder that is.").arg(path));
		});
	}

	m_loaders.push_back([this] { refreshShareList(); });
	return folders;
}

QWidget* Qdc::SettingsView::buildChat()
{
	QWidget* page = new QWidget(this);

	ChatPicturePreview* preview = new ChatPicturePreview(page);

	QWidget* fields = new QWidget(page);
	QCheckBox* fetch = new QCheckBox(tr("Fetch pictures sent in chat"), fields);
	fetch->setObjectName(QStringLiteral("chatFetch"));
	QSpinBox* limit = makeNumber(fields, 0, 1024, tr(" MiB"));
	limit->setSpecialValueText(tr("no limit"));
	limit->setToolTip(tr("Larger pictures are left for you to fetch by hand"));
	QSpinBox* keep = makeNumber(fields, 0, 3650, tr(" days"));
	keep->setSpecialValueText(tr("for ever"));

	QFormLayout* form = makeForm(fields);
	form->addRow(fetch);
	form->addRow(tr("Fetch pictures up to"), limit);
	form->addRow(tr("Keep pictures I send"), keep);
	form->addRow(makeHint(tr("Fetching a picture tells its sender you are online. Each hub can override this."), fields));

	connect(fetch, &QCheckBox::toggled, preview, &ChatPicturePreview::setFetching);
	connect(fetch, &QCheckBox::toggled, limit, &QWidget::setEnabled);

	SettingsSection* pictures = new SettingsSection(tr("Pictures in chat"), page);
	pictures->body()->addWidget(preview);
	pictures->body()->addWidget(fields);

	QCheckBox* typing = new QCheckBox(tr("Tell others when I am typing"), page);
	typing->setObjectName(QStringLiteral("chatTyping"));

	SettingsSection* writing = new SettingsSection(tr("Typing"), page,
		tr("In a hub's chat, everyone there can see it. In a private conversation, only who it is with."));
	writing->body()->addWidget(typing);

	QCheckBox* prefetch = new QCheckBox(tr("Fetch the rest of a thread when I open a post"), page);
	QCheckBox* serve = new QCheckBox(tr("Offer posts I have read to others"), page);
	QSpinBox* keepPosts = makeNumber(page, 0, 3650, tr(" days"));
	keepPosts->setSpecialValueText(tr("for ever"));
	QSpinBox* cache = makeNumber(page, 0, 2047, tr(" MiB"));
	cache->setObjectName(QStringLiteral("boardsCache"));
	cache->setSpecialValueText(tr("no limit"));

	SettingsSection* reading = new SettingsSection(tr("Boards"), page,
		tr("Opening or offering a post can tell others you have read it. Each hub can override this."));
	reading->setPicture(sectionPicture(SectionArt::Board));
	reading->form()->addRow(prefetch);
	reading->form()->addRow(serve);
	reading->form()->addRow(tr("Keep posts for"), keepPosts);
	reading->form()->addRow(tr("Keep at most"), cache);

	QVBoxLayout* column = stack(page);
	column->addWidget(pictures);
	column->addWidget(writing);
	column->addWidget(reading);

	bind(typing, S::ShareTyping);
	bind(fetch, S::ChatMediaFetch);
	bind(limit, S::ChatMediaLimit, MIB);
	bind(keep, S::ChatMediaKeepDays);
	bind(prefetch, S::BoardPrefetch);
	bind(serve, S::BoardServe);
	bind(keepPosts, S::BoardKeepDays);
	bind(cache, S::BoardCache, MIB);
	m_loaders.push_back([fetch, preview, limit] {
		preview->setFetching(fetch->isChecked());
		limit->setEnabled(fetch->isChecked());
	});

	return page;
}

QWidget* Qdc::SettingsView::buildNotifications()
{
	QWidget* page = new QWidget(this);

	SettingsSection* when = new SettingsSection(tr("Tell me when"), page,
		tr("Never for the conversation or board you are looking at."));
	when->setPicture(sectionPicture(SectionArt::Bell));
	const struct { const Settings::Flag& setting; QString name; QString what; const char* object; Glyph glyph; } events[] = {
		{S::NotifyPrivate, tr("Someone sends me a private message"),
		 tr("On any hub you are in."), "notifyPrivate", Glyph::Person},
		{S::NotifyMention, tr("Someone mentions my nickname"),
		 tr("Your nickname said in a hub's chat, by anyone but you."), "notifyMention", Glyph::People},
		{S::NotifyBoardPost, tr("Someone posts on a board"),
		 tr("A new post on any board you have open."), "notifyBoardPost", Glyph::Board},
	};
	for (const auto& event : events)
	{
		QCheckBox* box = new QCheckBox(event.name, page);
		box->setObjectName(QLatin1String(event.object));
		box->setIcon(glyph_icon(event.glyph, theme().accent, devicePixelRatioF()));
		QLabel* what = makeHint(event.what, page);
		what->setContentsMargins(24, 0, 0, 4);
		when->body()->addWidget(box);
		when->body()->addWidget(what);
		bind(box, event.setting);
	}

	SettingsSection* how = new SettingsSection(tr("How"), page);
	QCheckBox* desktop = new QCheckBox(tr("Show a notification on the desktop"), page);
	desktop->setObjectName(QStringLiteral("notifyDesktop"));
	QCheckBox* sound = new QCheckBox(tr("Play the system's alert sound"), page);
	QCheckBox* attention = new QCheckBox(
#ifdef Q_OS_MACOS
		tr("Bounce the icon in the Dock"),
#else
		tr("Flash QuickDC in the taskbar"),
#endif
		page);
	QCheckBox* text = new QCheckBox(tr("Show what was said in the notification"), page);
	text->setToolTip(tr("Off, a notification only says who, and where: anybody looking at the screen sees it"));
	QCheckBox* front = new QCheckBox(tr("Also while QuickDC is in front"), page);
	QPushButton* test = new QPushButton(tr("Send a test notification"), page);
	test->setObjectName(QStringLiteral("notifyTest"));
	connect(test, &QPushButton::clicked, this, &SettingsView::testNotificationRequested);

	NotificationPreview* preview = new NotificationPreview(page);
	how->body()->addWidget(preview);
	for (QCheckBox* box : {desktop, sound, attention, text, front}) how->body()->addWidget(box);
	how->body()->addWidget(test, 0, Qt::AlignLeft);

	connect(desktop, &QCheckBox::toggled, text, &QWidget::setEnabled);
	connect(desktop, &QCheckBox::toggled, preview, &NotificationPreview::setDesktop);
	connect(text, &QCheckBox::toggled, preview, &NotificationPreview::setShowText);
	connect(sound, &QCheckBox::toggled, preview, &NotificationPreview::setSound);
	connect(attention, &QCheckBox::toggled, preview, &NotificationPreview::setAttention);

	bind(desktop, S::NotifyDesktop);
	bind(sound, S::NotifySound);
	bind(attention, S::NotifyAttention);
	bind(text, S::NotifyShowText);
	bind(front, S::NotifyInFront);
	m_loaders.push_back([preview, desktop, text, sound, attention] {
		preview->setDesktop(desktop->isChecked());
		preview->setShowText(text->isChecked());
		preview->setSound(sound->isChecked());
		preview->setAttention(attention->isChecked());
	});

	QVBoxLayout* column = stack(page);
	column->addWidget(when);
	column->addWidget(how);

	SettingsSection* quiet = new SettingsSection(tr("Not about these people"), page,
		tr("What they say is still shown, but never notifies you or counts as unread, and a long "
		   "message or a run of them is folded to one line to open. Add someone from the menu on "
		   "their name."));
	m_suppressedList = new QListWidget(page);
	m_suppressedList->setObjectName(QStringLiteral("suppressedUsers"));
	m_suppressedList->setMinimumHeight(70);
	m_suppressedList->setMaximumHeight(160);
	m_suppressedRemove = new QPushButton(tr("Remove"), page);
	m_suppressedRemove->setObjectName(QStringLiteral("suppressedRemove"));
	m_suppressedNone = makeHint(tr("Nobody."), page);
	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->addWidget(m_suppressedRemove);
	buttons->addStretch(1);
	quiet->body()->addWidget(m_suppressedNone);
	quiet->body()->addWidget(m_suppressedList);
	quiet->body()->addLayout(buttons);
	column->addWidget(quiet);

	connect(m_suppressedRemove, &QPushButton::clicked, this, [this] {
		QListWidgetItem* item = m_suppressedList->currentItem();
		if (item && m_suppressed) m_suppressed->remove(item->data(Qt::UserRole).toString());
	});
	connect(m_suppressedList, &QListWidget::currentRowChanged, this,
	        [this](int row) { m_suppressedRemove->setEnabled(row >= 0); });
	showSuppressed();

	return page;
}

QWidget* Qdc::SettingsView::buildAppearance()
{
	QWidget* page = new QWidget(this);

	m_theme = new ThemePicker(page);

	SettingsSection* themes = new SettingsSection(tr("Theme"), page);
	themes->body()->addWidget(m_theme);
	themes->body()->addWidget(makeHint(tr("Themes dropped in %1 are offered too.").arg(themeDirectory()), page));

	QVBoxLayout* column = stack(page);
	column->addWidget(themes);

	/* Offered only once there is something besides English to choose. */
	const QStringList languages = Translations::available();
	if (!languages.isEmpty())
	{
		QComboBox* language = new QComboBox(page);
		language->setObjectName(QStringLiteral("language"));
		language->addItem(tr("As the system's"), QString());
		language->addItem(QStringLiteral("English"), QStringLiteral("en"));
		const auto base = [](const QString& name) { return name.section(QLatin1Char('_'), 0, 0); };
		for (const QString& name : languages)
		{
			const QLocale locale(name);
			QString native = locale.nativeLanguageName();
			if (!native.isEmpty()) native[0] = native[0].toUpper();

			/* Portuguese twice is told apart by where each is spoken. */
			const bool shared = std::count_if(languages.cbegin(), languages.cend(),
				[&](const QString& other) { return base(other) == base(name); }) > 1;
			if (shared && !native.isEmpty())
				native = QStringLiteral("%1 (%2)").arg(native, locale.nativeTerritoryName());

			language->addItem(native.isEmpty() ? name : native, name);
		}

		SettingsSection* speech = new SettingsSection(tr("Language"), page);
		speech->body()->addWidget(language, 0, Qt::AlignLeft);
		speech->body()->addWidget(makeHint(tr("Takes effect when QuickDC next starts."), page));
		column->addWidget(speech);

		m_loaders.push_back([this, language] {
			const QSignalBlocker quiet(language);
			language->setCurrentIndex(qMax(0, language->findData(m_config->read(S::Language))));
		});
		connect(language, &QComboBox::currentIndexChanged, this, [this, language] {
			m_config->write(S::Language, language->currentData().toString());
		});
	}

	connect(m_theme, &ThemePicker::chosen, this, [this](const QString& scheme) {
		m_config->write(S::ThemeName, scheme);
		applyThemeChoice(scheme);
	});

	m_loaders.push_back([this] {
		m_theme->setThemes(availableThemes());
		const QString stored = m_config->read(S::ThemeName);
		m_theme->setCurrent(followsDesktop(stored) ? AUTOMATIC_THEME : stored);
	});

	return page;
}

QWidget* Qdc::SettingsView::buildStartup()
{
	QWidget* page = new QWidget(this);

#ifdef Q_OS_MACOS
	const bool somewhere = true;
	const QString whereHint = tr("Its icon stays in the Dock; click it to bring the window back.");
#else
	const bool somewhere = QSystemTrayIcon::isSystemTrayAvailable();
	const QString whereHint = somewhere
		? tr("Its icon stays in the tray; click it to bring the window back, or quit from its menu.")
		: tr("This desktop has no tray to keep it in, so closing the window quits.");
#endif

	SettingsSection* closing = new SettingsSection(tr("When the window is closed"), page);
	QCheckBox* background = new QCheckBox(tr("Keep QuickDC running, sharing and downloading"), page);
	background->setObjectName(QStringLiteral("runInBackground"));
	background->setEnabled(somewhere);
	closing->body()->addWidget(background);
	closing->body()->addWidget(makeHint(whereHint, page));

	SettingsSection* login = new SettingsSection(tr("When you log in"), page);
	QCheckBox* start = new QCheckBox(tr("Start QuickDC"), page);
	start->setObjectName(QStringLiteral("startAtLogin"));
	login->body()->addWidget(start);
	login->body()->addWidget(makeHint(
		tr("It starts in the background if it is kept running when closed, and minimised if not."), page));

	bind(background, S::RunInBackground);

	/* The system's own record, read each time: somebody may have removed the entry by hand. */
	m_loaders.push_back([start] {
		const QSignalBlocker quiet(start);
		start->setChecked(Autostart::enabled());
	});
	connect(start, &QCheckBox::toggled, this, [this, start](bool on) {
		QString why;
		if (Autostart::setEnabled(on, &why)) return;

		const QSignalBlocker quiet(start);
		start->setChecked(!on);
		m_status->setText(tr("QuickDC could not be set to start at login: %1").arg(why));
		m_status->show();
	});

	SettingsSection* moving = new SettingsSection(tr("While files are moving"), page);
	QCheckBox* awake = new QCheckBox(tr("Keep the computer from going to sleep"), page);
	awake->setObjectName(QStringLiteral("keepAwake"));
	moving->body()->addWidget(awake);
	moving->body()->addWidget(makeHint(
		tr("Only from sleeping by itself: the screen still locks, and you can still put it to sleep."), page));
	bind(awake, S::KeepAwake);

	QVBoxLayout* column = stack(page);
	column->addWidget(closing);
	column->addWidget(login);
	column->addWidget(moving);
	return page;
}

QWidget* Qdc::SettingsView::buildUpdates()
{
	QWidget* page = new QWidget(this);

	QCheckBox* enabled = new QCheckBox(tr("Keep QuickDC up to date"), page);
	enabled->setObjectName(QStringLiteral("updatesEnabled"));

	SettingsSection* updates = new SettingsSection(tr("Updates"), page,
		tr("QuickDC looks for a new version a few minutes after it starts and once a day "
		   "after that, and fetches it quietly. It is put in place when you quit, or at "
		   "once with the Restart button that appears on the left."));

	m_updatePicture = new UpdatePicture(page);

	QLabel* version = new QLabel(tr("QuickDC %1").arg(QApplication::applicationVersion()), page);
	version->setObjectName(QStringLiteral("updateVersion"));
	version->setTextInteractionFlags(Qt::TextSelectableByMouse);
	QFont big = version->font();
	big.setPointSize(big.pointSize() + 2);
	big.setBold(true);
	version->setFont(big);

	m_updateState = makeHint(QString(), page);
	m_updateState->setObjectName(QStringLiteral("updateState"));
	m_checkUpdates = new QPushButton(tr("Check now"), page);
	m_checkUpdates->setObjectName(QStringLiteral("checkForUpdates"));
	connect(m_checkUpdates, &QPushButton::clicked, this, [this] {
		if (m_updates) m_updates->checkNow();
	});

	QVBoxLayout* words = new QVBoxLayout;
	words->setContentsMargins(0, 0, 0, 0);
	words->setSpacing(4);
	words->addWidget(version);
	words->addWidget(m_updateState);

	QHBoxLayout* status = new QHBoxLayout;
	status->setContentsMargins(0, 6, 0, 6);
	status->setSpacing(14);
	status->addWidget(m_updatePicture);
	status->addLayout(words, 1);
	status->addWidget(m_checkUpdates, 0, Qt::AlignVCenter);

	updates->body()->addLayout(status);
	updates->body()->addWidget(enabled);

	QPushButton* about = new QPushButton(tr("About QuickDC"), page);
	about->setObjectName(QStringLiteral("showAbout"));
	connect(about, &QPushButton::clicked, this, &SettingsView::aboutRequested);
	QPushButton* keys = new QPushButton(tr("Keyboard shortcuts"), page);
	keys->setObjectName(QStringLiteral("showShortcuts"));
	connect(keys, &QPushButton::clicked, this, &SettingsView::shortcutsRequested);

	QHBoxLayout* more = new QHBoxLayout;
	more->setContentsMargins(0, 6, 0, 0);
	more->addWidget(about);
	more->addWidget(keys);
	more->addStretch(1);
	updates->body()->addLayout(more);

	QVBoxLayout* column = stack(page);
	column->addWidget(updates);
	/* Only where the program was built able to report: see src/app/diagnostics.h. */
	if (QApplication::instance() && QApplication::instance()->property("quickdcCrashReports").toBool())
		column->addWidget(buildDiagnostics(page));

	bind(enabled, S::UpdatesEnabled);
	showUpdateState();
	return page;
}

void Qdc::SettingsView::setTransfers(TransferBridge* transfers)
{
	if (m_transfers) disconnect(m_transfers, nullptr, this, nullptr);
	m_transfers = transfers;
	if (!m_transfers) return;

	connect(m_transfers, &TransferBridge::snapshotChanged, this, [this] {
		quint64 rates[2] = {0, 0};
		for (const TransferInfo& transfer : m_transfers->activeTransfers())
			rates[transfer.upload ? 0 : 1] += transfer.bytesPerSecond;
		for (int n = 0; n < 2; ++n) m_dials[n]->setCurrent(rates[n]);
	});

	if (!m_ratePoll)
	{
		/* Asked only while the dials can be seen; the answer comes back on snapshotChanged. */
		m_ratePoll = new QTimer(this);
		m_ratePoll->setInterval(1000);
		connect(m_ratePoll, &QTimer::timeout, this, [this] {
			if (m_transfers && m_dials[0]->isVisible()) m_transfers->refresh();
		});
		m_ratePoll->start();
	}
	m_transfers->refresh();
}

void Qdc::SettingsView::setUpdates(UpdateBridge* updates)
{
	if (m_updates) disconnect(m_updates, nullptr, this, nullptr);
	m_updates = updates;
	if (m_updates) connect(m_updates, &UpdateBridge::stateChanged, this, &SettingsView::showUpdateState);
	showUpdateState();
}

void Qdc::SettingsView::showUpdateState()
{
	if (!m_updateState) return;

	using State = UpdateBridge::State;
	const State state = m_updates ? m_updates->state() : State::Idle;
	const QString detail = m_updates ? m_updates->detail() : QString();

	m_checkUpdates->setEnabled(m_updates && state != State::Checking && state != State::Fetching);
	m_updatePicture->setState(state);

	switch (state)
	{
		case State::Idle:     m_updateState->setText(tr("Not checked yet since QuickDC started.")); break;
		case State::Checking: m_updateState->setText(tr("Checking…")); break;
		case State::Current:  m_updateState->setText(tr("Up to date.")); break;
		case State::Fetching: m_updateState->setText(tr("Downloading %1…").arg(detail)); break;
		case State::Ready:
			m_updateState->setText(tr("%1 is ready. Restart to start using it.").arg(detail));
			break;
		case State::Failed:   m_updateState->setText(tr("Could not check: %1").arg(detail)); break;
	}
}

Qdc::SettingsSection* Qdc::SettingsView::buildDiagnostics(QWidget* page)
{
	QCheckBox* enabled = new QCheckBox(tr("Send crash reports and a daily count of use"), page);
	enabled->setObjectName(QStringLiteral("diagnosticsEnabled"));

	SettingsSection* reports = new SettingsSection(tr("Crash reports"), page,
		tr("Nothing you share, say or search for is sent on purpose. Turning this off "
		   "deletes the reports not yet sent."));
	reports->setPicture(sectionPicture(SectionArt::Shield));
	reports->form()->addRow(enabled);

	bind(enabled, S::DiagnosticsEnabled);
	return reports;
}

void Qdc::SettingsView::load()
{
	if (!m_config) return;

	m_loading = true;
	for (const auto& loader : m_loaders) loader();
	m_loading = false;

	applyConnectionMode();
	showPeerPort();
	m_localHubFields->setEnabled(m_localHub->isChecked());
	m_hubBoards->setEnabled(m_localHub->isChecked());
	m_hubBoards->load();
}

void Qdc::SettingsView::refreshShareList()
{
	m_shareList->clear();
	if (!m_shares) return;

	for (const SharedFolder& folder : m_shares->folders())
	{
		QListWidgetItem* item = new QListWidgetItem(
			QStringLiteral("%1  —  %2").arg(folder.name, folder.path), m_shareList);
		item->setIcon(style()->standardIcon(QStyle::SP_DirIcon));

		/* A tooltip is drawn as markup, and a folder name with an angle bracket should read as typed. */
		item->setToolTip(RichText::literalHtml(tr("Shown to others as '%1'\n%2")
			.arg(folder.name, folder.path)));
	}
}

void Qdc::SettingsView::addShare()
{
	if (!m_shares) return;

	chooseDirectory(tr("Share a folder"), QDir::homePath(),
	                [this](const QString& chosen) { m_shares->add(chosen); });
}

void Qdc::SettingsView::removeSelectedShare()
{
	if (!m_shares) return;

	const int row = m_shareList->currentRow();
	if (row >= 0) m_shares->removeAt(row);
}

void Qdc::SettingsView::renameSelectedShare()
{
	if (!m_shares) return;

	const int row = m_shareList->currentRow();
	if (row < 0 || row >= m_shares->count()) return;

	const SharedFolder folder = m_shares->folders().at(row);

	bool accepted = false;
	const QString name = QInputDialog::getText(this, tr("Rename a shared folder"),
		tr("What other users see this folder as:"), QLineEdit::Normal, folder.name, &accepted);

	if (accepted) m_shares->renameAt(row, name);
}

void Qdc::SettingsView::chooseDirectory(const QString& title, const QString& start,
                                        std::function<void(const QString&)> chosen)
{
	/*
	 * On the next turn and drawn by Qt, as the composer's chooser is (see HubsView): opened
	 * inside the press it is dismissed by that press, and the platform's modal panel
	 * returns at once with nothing chosen.
	 */
	QTimer::singleShot(0, this, [this, title, start, chosen] {
		const QString directory = QFileDialog::getExistingDirectory(this, title, start,
			QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);

		if (!directory.isEmpty()) chosen(directory);
	});
}

void Qdc::SettingsView::chooseDownloadDirectory()
{
	const QString current = m_downloadDir->text().trimmed();

	chooseDirectory(tr("Save downloads to"), current.isEmpty() ? QDir::homePath() : current,
		[this](const QString& chosen) {
			m_downloadDir->setText(chosen);
			m_config->write(S::DownloadDirectory, chosen);
		});
}
