/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "mainwindow.h"

#include "about.h"
#include "activity.h"
#include "sleepinhibitor.h"
#include "taskbar.h"

#include "notifier.h"

#include "cornermask.h"
#include "glyphs.h"
#include "homeview.h"
#include "hubsview.h"
#include "nativewindow.h"
#include "navigationrail.h"
#include "railbutton.h"
#include "richtext.h"
#include "searchview.h"
#include "settingsview.h"
#include "setupview.h"
#include "theme.h"
#include "torgate.h"
#include "transfersview.h"

#include <core/completed.h>
#include <core/configbridge.h>
#include <core/dropbridge.h>
#include <core/networkwatch.h>
#include <core/corethread.h>
#include <core/favourites.h>
#include <core/filelistbridge.h>
#include <core/hubdirectory.h>
#include <core/recenthubs.h>
#include <core/searchbridge.h>
#include <core/shares.h>
#include <core/transferbridge.h>
#include <core/updatebridge.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QPushButton>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QRegularExpression>
#include <QDir>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QMenuBar>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QShowEvent>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <utility>

namespace {

/**
 * How far the content is held off the right-hand and bottom edges of the window.
 *
 * The frame closes on all four sides: the top bar does it above and the rail to the
 * left, and these two are the others. Matched to the large corner radius, so the gap
 * and the curve are the same size.
 *
 * The bottom used to be a status bar, which said "Ready." and nothing else for the
 * life of the window. A plain gap says the same amount and takes less room.
 */
constexpr int CONTENT_INSET = 8;

}

Qdc::MainWindow::MainWindow(CoreThread* thread, UpdateBridge* updates, QWidget* parent)
	: QMainWindow(parent)
	, m_thread(thread)
	, m_config(new ConfigBridge(thread, this))
	, m_transfers(new TransferBridge(thread, this))
	, m_filelists(new FilelistBridge(thread, this))
	, m_searches(new SearchBridge(thread, this))
	, m_favourites(new Favourites(thread, this))
	, m_completed(new Completed(thread, this))
	, m_shares(new Shares(thread, this))
	, m_recent(new RecentHubs(thread, this))
	, m_drop(new DropBridge(thread, this))
	, m_watch(new NetworkWatch(this))
	, m_directory(new HubDirectory(thread, this))
	, m_hubs(new HubsView(thread, m_favourites, m_filelists, m_transfers, m_config,
	                      m_completed))
	, m_home(new HomeView(m_config, m_favourites, m_recent, m_directory,
	                      m_completed, m_transfers))
	, m_search(new SearchView(m_searches, m_transfers, m_filelists, m_config))
	, m_rail(new NavigationRail)
	, m_stack(new QStackedWidget)
{
	m_stack->setObjectName(QStringLiteral("contentStack"));
	m_stack->setAutoFillBackground(true);

	/*
	 * The frame: the window's own surface, which the top bar and the rail share and
	 * the content is inset into. No divider between rail and content - the colour
	 * change is the division, and a line through it would only break the corner.
	 */
	QWidget* central = new QWidget(this);
	central->setObjectName(QStringLiteral("appFrame"));
	central->setAutoFillBackground(true);

	QHBoxLayout* body = new QHBoxLayout;

	/*
	 * A band of frame colour above the content where the title bar is not ours to
	 * paint - the same width as the gap already left to the right and below, so
	 * the panel sits in a frame rather than starting against a window manager's
	 * decoration with nothing in between. It is also what the rounded top corners
	 * are rounded against.
	 *
	 * None on macOS, where the title bar is that band: it is painted in the frame
	 * colour and carries the window's title, so a second one below it would be the
	 * strip this was taken away to be rid of.
	 */
	const int above = titleBarIsOurs() ? 0 : CONTENT_INSET;

	body->setContentsMargins(0, above, CONTENT_INSET, CONTENT_INSET);
	body->setSpacing(0);
	body->addWidget(m_rail);
	body->addWidget(m_stack, 1);

	QVBoxLayout* layout = new QVBoxLayout(central);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addLayout(body, 1);

	/*
	 * Built after the stack and as a sibling of it, which is what puts its corners
	 * over the top. It follows the stack around by watching it for resizes rather
	 * than by being laid out, since a layout would give it space of its own.
	 */
	m_mask = new CornerMask(central);
	m_stack->installEventFilter(this);

	setCentralWidget(central);

	/*
	 * Home cannot open a hub itself - they live in another view - so the window
	 * routes the request and follows it, which is what someone pressing Connect on
	 * a favourite expects to happen.
	 */
	connect(m_home, &HomeView::hubRequested, this, [this](const QString& url) {
		if (m_hubs->openHub(url) && m_hubs->isOpen(url)) showView(m_views.indexOf(m_hubs));
	});

	/*
	 * A search goes out to every hub at once, but a reply arrives on the hub it came
	 * in on - so the view that shows them cannot collect them itself. This is the
	 * only place that can see both, which is why the routing is one line here.
	 */
	connect(m_hubs, &HubsView::searchResultsReceived,
	        m_search, &SearchView::addHits);

	addView(m_home);
	addView(m_hubs);
	addView(m_search);
	TransfersView* transfers = new TransfersView(m_transfers, m_completed);
	transfers->setConfig(m_config);
	addView(transfers);

	/* Settings sits apart from the destinations, at the foot of the rail. */
	m_rail->addTrailingSpace();

	m_restart = new RailButton(Glyph::Update, tr("Restart"));
	m_restart->setObjectName(QStringLiteral("restartToUpdate"));
	m_restart->setProminent(true);
	m_restart->hide();
	m_rail->addAction(m_restart);

	SettingsView* settings = new SettingsView(m_config, m_shares, m_drop);
	settings->setHubDirectory(m_directory);
	settings->setSuppressedUsers(m_hubs->suppressedUsers());
	settings->setUpdates(updates);
	settings->setTransfers(m_transfers);
	addView(settings);
	m_home->setReachability(m_drop);
	connect(m_config, &ConfigBridge::connectionModeChanged, m_home, &HomeView::refresh);
	connect(m_home, &HomeView::settingsRequested, this, [this, settings] {
		showView(m_views.indexOf(settings));
	});

	if (updates)
	{
		const auto offer = [this, updates] {
			const QString version = updates->readyVersion();
			m_restart->setVisible(!version.isEmpty());
			m_restart->setToolTip(tr("QuickDC %1 is ready. Restart to start using it.").arg(version));
			m_restart->setAccessibleName(tr("Restart to update to %1").arg(version));
		};
		connect(updates, &UpdateBridge::ready, this, offer);
		offer();

		connect(m_restart, &QAbstractButton::clicked, this, [this, updates] {
			if (!confirmQuit()) return;
			updates->setRelaunch(true);
			m_quitting = true;
			QApplication::quit();
		});
	}

	/* Clicking one brings its conversation or board to the front, and the window with it. */
	m_notifier = new Notifier(m_config, this, this);
	connect(m_hubs, &HubsView::noteworthy, this,
	        [this](Notifier::Kind kind, const QString& title, const QString& body, QWidget* pane) {
		const QPointer<QWidget> where(pane);
		m_notifier->notify(kind, title, body, [this, where] {
			showNormal();
			raise();
			activateWindow();
			showView(m_views.indexOf(m_hubs));
			if (where) m_hubs->reveal(where);
		});
	});
	connect(settings, &SettingsView::testNotificationRequested, m_notifier, &Notifier::sendTest);
	connect(settings, &SettingsView::aboutRequested, this, &MainWindow::showAbout);
	connect(settings, &SettingsView::shortcutsRequested, this, &MainWindow::showShortcuts);

	buildCommands(settings);

	qApp->installEventFilter(this);
	setAcceptDrops(true);

	m_activity = new TransferActivity(m_transfers, this);
	m_awake = std::make_unique<SleepInhibitor>();
	connect(m_activity, &TransferActivity::movingChanged, this, &MainWindow::syncAwake);
	connect(m_activity, &TransferActivity::movingChanged, this, &MainWindow::showProgressOutside);
	connect(m_activity, &TransferActivity::updated, this, &MainWindow::showProgressOutside);

	syncTray();
	connect(m_config, &ConfigBridge::changed, this, [this](ConfigStore store, const QString& group, const QString&) {
		if (store != ConfigStore::Application || group != Settings::groupOf(Settings::RunInBackground)) return;
		syncTray();
		syncAwake();
	});

#ifdef Q_OS_MACOS
	/* A click on the Dock icon arrives as this, active already or not; it is how a closed window comes back. */
	connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
		if (state == Qt::ApplicationActive && !isVisible() && !m_setup) present();
	});
#endif

	connect(m_watch, &NetworkWatch::changed, m_drop, &DropBridge::noteNetworkChange);

	connect(m_rail, &NavigationRail::currentIndexChanged,
	        this, &MainWindow::showView);

	showView(m_rail->currentIndex());

	/* Qt moves a window whose screen has gone onto one that is still there. */
	const QByteArray geometry = QByteArray::fromBase64(m_config->read(Settings::WindowGeometry).toLatin1());
	if (geometry.isEmpty() || !restoreGeometry(geometry)) resize(1100, 720);

	/*
	 * Last, and queued rather than called: opening a hub connects to it, and the
	 * window should be on screen before that starts rather than after however
	 * long the first connection takes.
	 */
	if (!m_config->read(Settings::SetupDone)) showSetup();
	else QTimer::singleShot(0, m_hubs, [this] { restoreSession(); });

	connect(m_config, &ConfigBridge::connectionModeChanged, this, &MainWindow::syncTorGate);
	connect(m_config, &ConfigBridge::peerPortChanged, this, &MainWindow::syncTorGate);
	connect(m_config, &ConfigBridge::changed, this, [this](ConfigStore store, const QString& group, const QString&) {
		if (store == ConfigStore::Application && group == Settings::groupOf(Settings::BuiltInTor)) syncTorGate();
	});
	syncTorGate();
}

void Qdc::MainWindow::restoreSession()
{
	/*
	 * And onto the hubs, the way pressing Connect on a favourite goes there:
	 * somebody who left a conversation on screen expects to find it there
	 * rather than behind the home page.
	 */
	if (m_hubs->restoreSession()) showView(m_views.indexOf(m_hubs));

	m_sessionRestored = true;
	openLinks(std::exchange(m_pendingLinks, {}));
	openLinks(std::exchange(m_pendingDropped, {}), true);
}

void Qdc::MainWindow::openLinks(const QStringList& links, bool byHand)
{
	if (!m_sessionRestored || m_gate)
	{
		(byHand ? m_pendingDropped : m_pendingLinks) += links;
		return;
	}

	QStringList refused;

	for (const QString& link : links)
	{
		const QUrl url(link.trimmed(), QUrl::StrictMode);

		if (!m_hubs->openExternalLink(url, byHand))
			refused.append(link);
		else if (RichText::isHubUrl(url) && m_hubs->isOpen(url.toString()))
			showView(m_views.indexOf(m_hubs));
	}

	if (!refused.isEmpty())
	{
		QMessageBox::warning(this, tr("Open"),
			tr("QuickDC opens hub addresses and the magnets of files, and not this:\n\n%1")
				.arg(RichText::displayText(refused.join(QLatin1Char('\n')))));
	}
}

QAction* Qdc::MainWindow::command(const QString& text, const QList<QKeySequence>& keys, bool navigates)
{
	/* Each key once: the platform's standard one and ours are often the same. */
	QList<QKeySequence> unique;
	for (const QKeySequence& key : keys)
		if (!key.isEmpty() && !unique.contains(key)) unique.append(key);

	QAction* action = new QAction(text, this);
	action->setShortcuts(unique);
	action->setShortcutContext(Qt::WindowShortcut);

	/* On the window as well as in any menu, so the keys work where there is no menu bar. */
	addAction(action);
	m_commands.append(action);
	if (navigates) m_navigation.append(action);
	return action;
}

void Qdc::MainWindow::buildCommands(View* settings)
{
	QList<QAction*> destinations;
	for (int index = 0; index < m_views.size() && index < 9; ++index)
	{
		QAction* go = command(tr("Go to %1").arg(m_views.at(index)->title()),
			{QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + index))}, true);
		connect(go, &QAction::triggered, this, [this, index] { showView(index); });
		destinations.append(go);
	}

	QAction* join = command(tr("Connect to a hub…"), {QKeySequence(QKeySequence::New)}, true);
	connect(join, &QAction::triggered, this, [this] {
		showView(m_views.indexOf(m_hubs));
		m_hubs->promptForHub();
	});

	QAction* find = command(tr("Search for files"), {QKeySequence(QKeySequence::Find)}, true);
	connect(find, &QAction::triggered, this, [this] {
		showView(m_views.indexOf(m_search));
		m_search->focusQuery();
	});

	QAction* close = command(tr("Close the conversation or search"), {QKeySequence(Qt::CTRL | Qt::Key_W), QKeySequence(QKeySequence::Close)}, true);
	connect(close, &QAction::triggered, this, [this] {
		if (View* view = m_views.value(m_stack->currentIndex())) view->closeCurrent();
	});

	QAction* next = command(tr("Next conversation or search"),
		{QKeySequence(QKeySequence::NextChild), QKeySequence(Qt::CTRL | Qt::Key_PageDown)}, true);
	connect(next, &QAction::triggered, this, [this] {
		if (View* view = m_views.value(m_stack->currentIndex())) view->showAdjacent(1);
	});

	QAction* previous = command(tr("Previous conversation or search"),
		{QKeySequence(QKeySequence::PreviousChild), QKeySequence(Qt::CTRL | Qt::Key_PageUp)}, true);
	connect(previous, &QAction::triggered, this, [this] {
		if (View* view = m_views.value(m_stack->currentIndex())) view->showAdjacent(-1);
	});

	QAction* preferences = command(tr("Settings…"),
		{QKeySequence(QKeySequence::Preferences), QKeySequence(Qt::CTRL | Qt::Key_Comma)}, true);
	preferences->setMenuRole(QAction::PreferencesRole);
	connect(preferences, &QAction::triggered, this, [this, settings] { showView(m_views.indexOf(settings)); });

	QAction* shortcuts = command(tr("Keyboard shortcuts"), {QKeySequence(QKeySequence::HelpContents)}, false);
	connect(shortcuts, &QAction::triggered, this, &MainWindow::showShortcuts);

	QAction* about = command(tr("About QuickDC"), {}, false);
	about->setMenuRole(QAction::AboutRole);
	connect(about, &QAction::triggered, this, &MainWindow::showAbout);

	QAction* quit = command(tr("Quit QuickDC"),
		{QKeySequence(QKeySequence::Quit), QKeySequence(Qt::CTRL | Qt::Key_Q)}, false);
	quit->setMenuRole(QAction::QuitRole);
	connect(quit, &QAction::triggered, this, &MainWindow::requestQuit, Qt::QueuedConnection);
	m_quit = quit;

#ifdef Q_OS_MACOS
	/*
	 * The menu bar is where a Mac looks for all of this, and where About, Settings
	 * and Quit are moved into the application menu by their roles. Elsewhere the
	 * window has none: the rail is its navigation, and the keys work without one.
	 */
	QMenu* file = menuBar()->addMenu(tr("File"));
	file->addAction(join);
	file->addAction(close);
	file->addAction(preferences);
	file->addAction(quit);

	QMenu* view = menuBar()->addMenu(tr("View"));
	view->addActions(destinations);
	view->addSeparator();
	view->addAction(find);
	view->addAction(next);
	view->addAction(previous);

	QMenu* windows = menuBar()->addMenu(tr("Window"));
	QAction* minimise = command(tr("Minimise"), {QKeySequence(Qt::CTRL | Qt::Key_M)}, false);
	connect(minimise, &QAction::triggered, this, &QWidget::showMinimized);
	QAction* zoom = command(tr("Zoom"), {}, false);
	connect(zoom, &QAction::triggered, this, [this] { isMaximized() ? showNormal() : showMaximized(); });
	QAction* full = command(tr("Enter Full Screen"), {QKeySequence(QKeySequence::FullScreen)}, false);
	connect(full, &QAction::triggered, this, [this] { isFullScreen() ? showNormal() : showFullScreen(); });
	windows->addAction(minimise);
	windows->addAction(zoom);
	windows->addAction(full);

	QMenu* help = menuBar()->addMenu(tr("Help"));
	help->addAction(shortcuts);
	help->addAction(about);
#else
	Q_UNUSED(destinations);
#endif
}

bool Qdc::MainWindow::canLiveInBackground()
{
#ifdef Q_OS_MACOS
	return true;
#else
	return QSystemTrayIcon::isSystemTrayAvailable();
#endif
}

bool Qdc::MainWindow::livesInBackground() const
{
	return m_config->read(Settings::RunInBackground) && canLiveInBackground();
}

void Qdc::MainWindow::showProgressOutside()
{
	int downloads = 0;
	quint64 done = 0;
	quint64 total = 0;

	if (m_activity->moving())
	{
		for (const TransferInfo& transfer : m_transfers->activeTransfers())
		{
			if (transfer.upload || transfer.finished) continue;
			++downloads;
			done += transfer.transferred;
			total += transfer.length;
		}
	}

	showTaskbarProgress(this, downloads, total ? double(done) / double(total) : -1.0);
}

void Qdc::MainWindow::syncAwake()
{
	if (m_activity->moving() && m_config->read(Settings::KeepAwake))
		m_awake->hold(tr("QuickDC is sharing and downloading files"));
	else
		m_awake->release();
}

bool Qdc::MainWindow::keepingAwake() const
{
	return m_awake && m_awake->held();
}

void Qdc::MainWindow::syncTray()
{
	const bool wanted = m_config->read(Settings::RunInBackground) && QSystemTrayIcon::isSystemTrayAvailable();

	if (!wanted)
	{
		if (m_notifier) m_notifier->setTray(nullptr);
		delete m_tray;
		m_tray = nullptr;
		return;
	}

	if (m_tray) return;

	QIcon icon = QApplication::windowIcon();
	if (icon.isNull()) icon = glyph_icon(Glyph::Hubs, theme().accent, devicePixelRatioF(), 32);

	m_tray = new QSystemTrayIcon(icon, this);
	m_tray->setObjectName(QStringLiteral("trayIcon"));
	m_tray->setToolTip(QApplication::applicationName());

	QMenu* menu = new QMenu(this);
	QAction* show = menu->addAction(tr("Show QuickDC"));
	connect(show, &QAction::triggered, this, [this] { present(); });
	menu->addSeparator();
	if (m_quit) menu->addAction(m_quit);
	m_tray->setContextMenu(menu);

	/* A click shows the window or puts it away; the menu is on the other button. */
	connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
		if (reason != QSystemTrayIcon::Trigger && reason != QSystemTrayIcon::DoubleClick) return;
		if (isVisible() && !isMinimized() && isActiveWindow()) hide();
		else present();
	});

	m_tray->show();
	if (m_notifier) m_notifier->setTray(m_tray);
}

namespace {

std::function<bool(int, int)>& quitQuestion()
{
	static std::function<bool(int, int)> question;
	return question;
}

}

void Qdc::MainWindow::setQuitQuestion(std::function<bool(int downloads, int uploads)> question)
{
	quitQuestion() = std::move(question);
}

bool Qdc::MainWindow::confirmQuit()
{
	if (!m_transfers || !m_config->read(Settings::AskBeforeQuitting)) return true;

	int downloads = 0;
	int uploads = 0;
	for (const TransferInfo& transfer : m_transfers->activeTransfers())
		if (!transfer.finished) ++(transfer.upload ? uploads : downloads);
	if (downloads == 0 && uploads == 0) return true;

	if (quitQuestion()) return quitQuestion()(downloads, uploads);

	const QString moving = downloads && uploads
		? tr("%n download(s) under way, and %1.", "%1 is how many uploads", downloads)
			.arg(tr("%n upload(s)", nullptr, uploads))
		: downloads ? tr("%n download(s) under way.", nullptr, downloads)
		: tr("%n people downloading files from you.", nullptr, uploads);

	QMessageBox box(QMessageBox::Question, tr("Quit QuickDC?"), moving, QMessageBox::NoButton, this);
	box.setInformativeText(tr("Downloads carry on from where they stopped when QuickDC next starts."));
	QPushButton* go = box.addButton(tr("Quit"), QMessageBox::DestructiveRole);
	box.addButton(QMessageBox::Cancel);
	box.setDefaultButton(QMessageBox::Cancel);
	QCheckBox* again = new QCheckBox(tr("Do not ask again"), &box);
	box.setCheckBox(again);

	if (!isVisible()) present();
	box.exec();

	if (box.clickedButton() != go) return false;
	if (again->isChecked()) m_config->write(Settings::AskBeforeQuitting, false);
	return true;
}

bool Qdc::MainWindow::requestQuit()
{
	if (!confirmQuit()) return false;

	m_quitting = true;
	QApplication::quit();
	return true;
}

namespace {

std::function<bool(const QStringList&)>& shareQuestion()
{
	static std::function<bool(const QStringList&)> question;
	return question;
}

/** What a drop holds that this window takes: links to open, folders, and files. */
struct Dropped {
	QStringList links;
	QStringList folders;
	QStringList files;

	explicit Dropped(const QMimeData* data)
	{
		for (const QUrl& url : data->urls())
		{
			if (!url.isLocalFile())
			{
				if (Qdc::RichText::isHubUrl(url) || Qdc::RichText::readMagnet(url).isValid()) links.append(url.toString());
				continue;
			}

			const QFileInfo info(url.toLocalFile());
			if (info.isDir()) folders.append(info.absoluteFilePath());
			else if (info.isFile()) files.append(info.absoluteFilePath());
		}

		/* An address dragged as words, out of a page or a document. */
		if (data->urls().isEmpty() && data->hasText())
		{
			for (const QString& word : data->text().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
			{
				const QUrl url(word, QUrl::StrictMode);
				if (Qdc::RichText::isHubUrl(url) || Qdc::RichText::readMagnet(url).isValid()) links.append(word);
			}
		}
	}

	bool empty() const { return links.isEmpty() && folders.isEmpty() && files.isEmpty(); }
};

}

void Qdc::MainWindow::setShareQuestion(std::function<bool(const QStringList& folders)> question)
{
	shareQuestion() = std::move(question);
}

void Qdc::MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
	if (!m_setup && !m_gate && !Dropped(event->mimeData()).empty()) event->acceptProposedAction();
}

void Qdc::MainWindow::dragMoveEvent(QDragMoveEvent* event)
{
	event->acceptProposedAction();
}

void Qdc::MainWindow::dropEvent(QDropEvent* event)
{
	const Dropped dropped(event->mimeData());
	if (m_setup || m_gate || dropped.empty()) return;
	event->acceptProposedAction();

	openLinks(dropped.links, true);

	if (!dropped.folders.isEmpty() && m_shares)
	{
		QStringList shown;
		for (const QString& folder : dropped.folders) shown.append(QDir::toNativeSeparators(folder));

		const bool agreed = shareQuestion() ? shareQuestion()(dropped.folders)
			: QMessageBox::question(this, tr("Share"),
				tr("Share what is in these folders with everyone on your hubs?\n\n%1").arg(shown.join(QLatin1Char('\n'))))
				== QMessageBox::Yes;

		if (agreed)
			for (const QString& folder : dropped.folders) m_shares->add(folder);
	}

	if (!dropped.files.isEmpty() && !(m_stack->currentWidget() == m_hubs && m_hubs->dropFiles(dropped.files)))
	{
		QMessageBox::information(this, tr("Send files"),
			tr("Drop files on a conversation to send them there, or a folder anywhere to share it."));
	}
}

void Qdc::MainWindow::closeEvent(QCloseEvent* event)
{
	if (m_quitting)
	{
		QMainWindow::closeEvent(event);
		return;
	}

	if (!livesInBackground())
	{
		if (!requestQuit()) event->ignore();
		return;
	}

	event->ignore();
	hide();

	if (m_config->read(Settings::BackgroundExplained)) return;
	m_config->write(Settings::BackgroundExplained, true);

#ifdef Q_OS_MACOS
	const QString where = tr("Click its icon in the Dock to bring it back.");
#else
	const QString where = tr("Click its icon in the tray to bring it back, or quit from there.");
#endif
	if (m_tray)
		m_tray->showMessage(tr("QuickDC is still running"),
			tr("It goes on sharing and downloading. %1").arg(where), QSystemTrayIcon::Information);
}

QList<QAction*> Qdc::MainWindow::commands() const
{
	return m_commands;
}

void Qdc::MainWindow::showAbout()
{
	AboutDialog dialog(this);
	connect(&dialog, &AboutDialog::shortcutsRequested, this, &MainWindow::showShortcuts);
	dialog.exec();
}

void Qdc::MainWindow::showShortcuts()
{
	ShortcutsDialog dialog(m_commands, this);
	dialog.exec();
}

void Qdc::MainWindow::present(const QString& activation)
{
	/* Read by Qt's Wayland plugin when the window next asks to be activated. */
	if (!activation.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", activation.toUtf8());

	if (isMinimized()) showNormal();
	else show();

	raise();
	activateWindow();
}

/*
 * Nothing else is offered meanwhile: the core connects to nothing until the setup
 * says it may, and a view that could only say so would be one more thing to read.
 */
void Qdc::MainWindow::showSetup()
{
	m_setup = new SetupView(m_config);
	m_stack->addWidget(m_setup);
	m_stack->setCurrentWidget(m_setup);
	m_rail->setEnabled(false);
	for (QAction* action : std::as_const(m_navigation)) action->setEnabled(false);
	setWindowTitle(tr("Welcome to QuickDC"));

	connect(m_setup, &SetupView::finished, this, [this] {
		m_stack->removeWidget(m_setup);
		m_setup->deleteLater();
		m_setup = nullptr;
		m_rail->setEnabled(true);
		for (QAction* action : std::as_const(m_navigation)) action->setEnabled(true);
		m_home->refresh();
		showView(m_views.indexOf(m_home));
		restoreSession();
		syncTorGate();
	});
}

void Qdc::MainWindow::syncTorGate()
{
	const bool wanted = !m_setup && TorGate::wanted(m_config);
	if (wanted == (m_gate != nullptr)) return;

	if (wanted)
	{
		m_focusUnderGate = focusWidget();
		m_gate = new TorGate(m_config, centralWidget());
	}
	else
	{
		m_gate->hide();
		m_gate->deleteLater();
		m_gate = nullptr;
	}

	/* Disabled as well as covered: the keyboard goes under a cover. */
	m_rail->setEnabled(!wanted);
	m_stack->setEnabled(!wanted);
	for (QAction* action : std::as_const(m_navigation)) action->setEnabled(!wanted);

	if (wanted)
	{
		m_gate->open();
		return;
	}

	if (m_focusUnderGate) m_focusUnderGate->setFocus();
	if (!m_sessionRestored) return;
	openLinks(std::exchange(m_pendingLinks, {}));
	openLinks(std::exchange(m_pendingDropped, {}), true);
}

Qdc::MainWindow::~MainWindow()
{
	/*
	 * The bridges have to be gone before the core thread stops, because each one
	 * unregisters something from the core as it goes, and the job that does it has
	 * to be able to run - CoreThread::shutdown() drains what is already queued, so
	 * a bridge destroyed after the thread has stopped never unregisters at all.
	 * They are children of this window, so ~QObject would destroy them
	 * anyway - but only after this body has run, and a subclass member destroyed
	 * before then could take a view with it that is still connected to one.
	 * Doing it here fixes the order rather than relying on it.
	 *
	 * The thread itself is not ours; whoever built it shuts it down.
	 */
	/*
	 * The hub view before the bridges: it owns hub bridges of its own and panes
	 * connected to them, and its destructor unwinds that in the right order.
	 */
	/*
	 * What is open, before any of it is closed. It is written as conversations
	 * come and go as well, so this is only the tidy exit - but a hub closed by
	 * the teardown below would otherwise be recorded as having been closed by
	 * somebody, and would not come back.
	 */
	if (m_hubs) m_hubs->saveSession();

	/* Here rather than on close, which a quit from the keyboard or a signal never passes. */
	m_config->write(Settings::WindowGeometry, QString::fromLatin1(saveGeometry().toBase64()));

	delete m_hubs;
	m_hubs = nullptr;

	/*
	 * And Home before the stores it was handed, for the same reason: it would
	 * otherwise be destroyed with the rest of the widgets, which happens after this
	 * body has run and so after everything below has gone.
	 */
	delete m_home;
	m_home = nullptr;

	/* Holds the search, transfer, filelist and config bridges; all are below. */
	delete m_search;
	m_search = nullptr;

	delete m_searches;
	m_searches = nullptr;

	delete m_directory;
	m_directory = nullptr;

	delete m_filelists;
	m_filelists = nullptr;

	/* Watches the transfer bridge, so goes first; and with it whatever kept the computer awake. */
	showTaskbarProgress(this, 0, 0);
	delete m_activity;
	m_activity = nullptr;
	m_awake.reset();

	delete m_transfers;
	m_transfers = nullptr;

	/* Every store writes through the config bridge, so they go before it. */
	delete m_shares;
	m_shares = nullptr;

	delete m_recent;
	m_recent = nullptr;

	delete m_completed;
	m_completed = nullptr;

	delete m_favourites;
	m_favourites = nullptr;

	delete m_watch;
	m_watch = nullptr;

	delete m_drop;
	m_drop = nullptr;

	delete m_config;
	m_config = nullptr;
}

bool Qdc::MainWindow::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == qApp && event->type() == QEvent::Quit) m_quitting = true;

	if (watched == m_stack && m_mask
		&& (event->type() == QEvent::Resize || event->type() == QEvent::Move))
	{
		m_mask->cover(m_stack->geometry());
		if (m_gate) m_gate->raise();
	}

	return QMainWindow::eventFilter(watched, event);
}

bool Qdc::MainWindow::event(QEvent* event)
{
	const bool handled = QMainWindow::event(event);

	switch (event->type())
	{
		/*
		 * Not only on the way up. Qt rewrites the window's style mask whenever the
		 * size constraints change - switching view is enough to do it - and undoes
		 * the title bar's colour on the way past, so it is put back after anything
		 * that might have disturbed it. styleTitleBar() returns straight away when
		 * there is nothing to do, which is almost always.
		 */
		case QEvent::Show:
		case QEvent::Resize:
		case QEvent::LayoutRequest:
		case QEvent::WindowStateChange:
		case QEvent::WindowActivate:

		/*
		 * And on a change of theme, which arrives as this. The title bar is painted
		 * from the frame colour by platform code that no stylesheet reaches, so it is
		 * the one surface that would otherwise keep the colours of the theme before.
		 */
		case QEvent::ApplicationPaletteChange:
			styleTitleBar(this);
			break;

		default:
			break;
	}

	return handled;
}

void Qdc::MainWindow::addView(View* view)
{
	const int index = m_rail->addDestination(view->glyph(), view->title());

	m_stack->addWidget(view);
	m_views.append(view);

	connect(view, &View::badgeCountChanged, this, [this, index](int count) {
		m_rail->setBadgeCount(index, count);
	});

	/* Whatever the view already counted while it was being built. */
	m_rail->setBadgeCount(index, view->badgeCount());
}

void Qdc::MainWindow::showView(int index)
{
	if (index < 0 || index >= m_views.size() || m_setup) return;

	m_rail->setCurrentIndex(index);
	m_stack->setCurrentIndex(index);

	const QString title = m_views.at(index)->title();

	/*
	 * The title bar is where this is read now. It says the same thing the strip
	 * across the top used to, in the row the window already spends on a frame -
	 * which is a row of screen back on a display with far more width than height.
	 */
	setWindowTitle(tr("%1 — QuickDC").arg(title));
}

int Qdc::MainWindow::currentIndex() const
{
	return m_stack->currentIndex();
}

void Qdc::MainWindow::setCurrentIndex(int index)
{
	showView(index);
}

Qdc::NavigationRail* Qdc::MainWindow::rail() const
{
	return m_rail;
}
