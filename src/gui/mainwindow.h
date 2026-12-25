/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_MAINWINDOW_H
#define HAVE_QUICKDC_QUI_MAINWINDOW_H

#include <QList>
#include <QMainWindow>
#include <QPointer>

#include <functional>
#include <memory>

class QAction;
class QLabel;
class QStackedWidget;
class QSystemTrayIcon;

namespace Qdc {

class Completed;
class ConfigBridge;
class Notifier;
class DropBridge;
class CornerMask;
class CoreThread;
class Favourites;
class FilelistBridge;
class HomeView;
class HubDirectory;
class HubsView;
class NetworkWatch;
class RecentHubs;
class SearchBridge;
class SearchView;
class SetupView;
class Shares;
class NavigationRail;
class TransferBridge;
class RailButton;
class SleepInhibitor;
class TorGate;
class TransferActivity;
class UpdateBridge;
class View;

/**
 * The application window: a navigation rail, and one view at a time beside it.
 *
 * The window owns the bridges and hands each view the ones it needs, so a view
 * never reaches for the core itself and the lifetimes stay in one place. That
 * ordering matters on the way out as well - see the destructor.
 *
 * Secondary navigation and the context sidebar from the layout are deliberately
 * not here. Only the hub view has any use for either, and a window that laid
 * them out would have to keep asking every view whether it wanted them.
 */
class MainWindow final : public QMainWindow {
	Q_OBJECT

public:
	/**
	 * @param thread a started core thread. A stopped one is accepted - the
	 *        bridges report their own failures - but nothing will work.
	 * @param updates what the updater has ready; outlives the window. None
	 *        offers no restart and no check.
	 */
	explicit MainWindow(CoreThread* thread, UpdateBridge* updates = nullptr, QWidget* parent = nullptr);
	~MainWindow() override;

	/** For tests; the router is otherwise driven by the rail. */
	int currentIndex() const;
	void setCurrentIndex(int index);

	NavigationRail* rail() const;

	/**
	 * Open hub addresses and files' magnets from outside: the command line, another
	 * start of this program or the desktop. Kept until the setup is finished, Tor
	 * has connected in Tor mode and the last session is back, so they open after it
	 * and not in its place.
	 *
	 * @param byHand they were dropped on the window; see HubsView::openExternalLink().
	 */
	void openLinks(const QStringList& links, bool byHand = false);

	/**
	 * Bring the window to the front, as a second start asks for.
	 *
	 * @param activation the token the desktop handed that start, which is what
	 *        lets a Wayland compositor put this window forward; may be empty.
	 */
	void present(const QString& activation = QString());

	/**
	 * What the window can be told to do from the keyboard, in the order the
	 * shortcut list shows them. On macOS the menu bar holds the same actions.
	 */
	QList<QAction*> commands() const;

	/**
	 * Whether closing the window leaves QuickDC running: asked for, and somewhere
	 * to come back from - a tray, or the Dock.
	 */
	bool livesInBackground() const;

	TransferActivity* activity() const { return m_activity; }

	/** Whether the computer is being kept awake. */
	bool keepingAwake() const;

	/** Whether this desktop has anywhere for a window closed to the background to come back from. */
	static bool canLiveInBackground();

	/**
	 * Quit, as somebody choosing to does: asked about first if files are moving.
	 *
	 * @return false if they chose to stay.
	 */
	bool requestQuit();

	/**
	 * What asks whether to quit with files moving, in place of the dialog: for
	 * tests, which have nobody to answer one. Process-wide; empty puts it back.
	 */
	static void setQuitQuestion(std::function<bool(int downloads, int uploads)> question);

	/** What asks whether to share folders dropped on the window, in place of the dialog: for tests. */
	static void setShareQuestion(std::function<bool(const QStringList& folders)> question);

	/** The icon in the tray, while running in the background is asked for; null otherwise. */
	QSystemTrayIcon* trayIcon() const { return m_tray; }

public slots:
	void showAbout();
	void showShortcuts();

protected:
	/** Keeps the corner mask over the content stack as the window is resized. */
	bool eventFilter(QObject* watched, QEvent* event) override;

	/**
	 * Keeps the native title bar coloured. Qt undoes it whenever it rewrites the
	 * window's style mask, so it is reapplied after anything that might have.
	 */
	bool event(QEvent* event) override;

	/**
	 * Something dragged over the window from outside: hub addresses and magnets are
	 * opened, folders shared once somebody agrees, and files offered in the
	 * conversation showing. A drop on a message box is the box's own.
	 */
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dropEvent(QDropEvent* event) override;

	/** Hides rather than closes when living in the background; quits otherwise. */
	void closeEvent(QCloseEvent* event) override;

private:
	/**
	 * Add a view as a rail destination, wiring its badge to the rail and taking
	 * ownership of it.
	 */
	void addView(View* view);

	/** Follow the current view: rail selection, stack, window title. */
	void showView(int index);

	/** The hubs that were open last time, opened again and shown. */
	void restoreSession();

	/** In place of every view until the first start's setup is finished; none after. */
	void showSetup();

	/**
	 * Tor's progress over everything while Tor mode waits for it, and gone when it
	 * has connected or is not waited for any more. Again if Tor goes: what was
	 * connected went with it.
	 */
	void syncTorGate();

	/** The window's commands, their keys, and on macOS the menu bar that carries them. */
	void buildCommands(View* settings);

	QAction* command(const QString& text, const QList<QKeySequence>& keys, bool navigates);

	/** Whether to go with files moving; true at once when nothing is, or asking is switched off. */
	bool confirmQuit();

	/** The downloads' count and progress on the taskbar, dock or launcher; see taskbar.h. */
	void showProgressOutside();

	/** Held while files are moving, if that is asked for; see SleepInhibitor. */
	void syncAwake();

	/** The tray icon shown or taken down to match the setting. */
	void syncTray();

	CoreThread* m_thread;

	/**
	 * The bridges, and the favourites store built on one of them. Owned here so
	 * that every view shares them, and destroyed in a fixed order - see the
	 * destructor.
	 */
	ConfigBridge* m_config;
	TransferBridge* m_transfers;
	FilelistBridge* m_filelists;
	SearchBridge* m_searches;
	Favourites* m_favourites;
	Completed* m_completed;
	Shares* m_shares;
	RecentHubs* m_recent;

	/**
	 * Whether anything outside can reach this client, and what says to ask again.
	 *
	 * The bridge is one per window rather than one per view: a measurement is a
	 * property of this client's own port and not of anything being shown, and two
	 * of them would ask a service twice for the same answer. The watcher is beside
	 * it because it has to live where there is a Qt event loop - the core thread
	 * runs a reactor and never calls exec(), so a watcher made there would sit
	 * silent for ever.
	 *
	 * The watcher asks the bridge for a fresh measurement whenever the network
	 * changed, because a verdict then describes a network that has gone: the address
	 * a server saw and the path back to this port are both properties of it. The
	 * watcher has already waited for the transitions to stop and for the machine to
	 * be online again, so that is the first moment an answer is obtainable.
	 *
	 * On the way out the watcher goes before the bridge, being what asks: a
	 * measurement asked for while the bridge is going would be posted at a bridge
	 * that has detached its relay.
	 */
	DropBridge* m_drop;
	NetworkWatch* m_watch;

	/**
	 * The public hub lists.
	 *
	 * Owned here rather than by the view that shows them, because it fetches over
	 * the core thread and so has to be destroyed while the core is still up - which
	 * is what the order in the destructor arranges.
	 */
	HubDirectory* m_directory;

	/** Kept for openHub(), which the Home view will want. */
	HubsView* m_hubs;

	Notifier* m_notifier = nullptr;

	/** Shown once an update is ready: quits, installs it and starts it. */
	RailButton* m_restart = nullptr;

	/** Kept so that it can be destroyed before the stores it was handed. */
	HomeView* m_home;

	SetupView* m_setup = nullptr;

	/** Null when there is nothing to wait for. */
	TorGate* m_gate = nullptr;
	/** What had the keyboard when the gate came down over it. */
	QPointer<QWidget> m_focusUnderGate;

	QList<QAction*> m_commands;
	QAction* m_quit = nullptr;

	/** Whether files are moving, kept fresh with nothing on screen to ask. */
	TransferActivity* m_activity = nullptr;
	std::unique_ptr<SleepInhibitor> m_awake;

	/**
	 * The application is on its way out, so a close is to be let through: Qt closes
	 * every window before it quits, and cancels the quit if one stays open - as a
	 * window kept running in the background would. Set by requestQuit(), and by a
	 * quit from anywhere else (a signal, the session ending, the Dock's menu).
	 */
	bool m_quitting = false;
	QSystemTrayIcon* m_tray = nullptr;

	/** The commands that go somewhere, which the setup holds back as it does the rail. */
	QList<QAction*> m_navigation;

	/** Links asked for before the session was back; see openLinks(). */
	QStringList m_pendingLinks;
	QStringList m_pendingDropped;
	bool m_sessionRestored = false;

	/** Kept so that hub replies can be routed to it; see the constructor. */
	SearchView* m_search;

	NavigationRail* m_rail;
	QStackedWidget* m_stack;
	QList<View*> m_views;

	/** Rounds the corners of the content, from above. Never laid out. */
	CornerMask* m_mask = nullptr;

};

}

#endif // HAVE_QUICKDC_QUI_MAINWINDOW_H
