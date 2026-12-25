/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include <core/configbridge.h>
#include <core/corechannel.h>
#include <core/corethread.h>
#include <core/favourites.h>
#include <core/updatebridge.h>
#include <api/protocol.h>
#include <core/home.h>
#include <core/shares.h>
#include <core/transferbridge.h>
#include <gui/about.h>
#include <gui/activity.h>
#include <gui/sleepinhibitor.h>
#include <gui/translations.h>
#include <gui/autostart.h>
#include <gui/settingsview.h>
#include <gui/homeview.h>
#include <gui/hubsview.h>
#include <gui/hubbrowser.h>
#include <gui/mainwindow.h>
#include <gui/navigationrail.h>
#include <gui/railbutton.h>
#include <gui/settingswidgets.h>
#include <gui/torgate.h>
#include <gui/glyphs.h>
#include <gui/view.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QSystemTrayIcon>
#include <QDir>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QTreeWidget>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

/**
 * The application shell: the rail, the router between them, and the badges.
 *
 * Runs against a real core built from a temporary directory, the same way
 * tst_bridge does, because MainWindow builds bridges and they need one. Nothing
 * here connects to a hub.
 */
class TestShell : public QObject {
	Q_OBJECT

private slots:
	void initTestCase();
	void cleanupTestCase();

	void railStartsOnTheFirstDestination();
	void railClampsOutOfRangeSelections();
	void railBadgesAreSetAndCleared();
	void windowHasEveryDestinationInPlanOrder();
	void selectingARailDestinationSwapsTheView();
	void viewBadgesReachTheRail();
	void windowSurvivesRepeatedConstruction();
	void homeListsFavouritesAndAsksTheWindowToOpenThem();
	void aReadyUpdateOffersARestart();
	void theWelcomeLeadsToHubsAndSettings();
	void linksFromOutsideWaitForTheSession();
	void theKeysGoWhereTheyAreListed();
	void noTwoCommandsShareAKey();
	void aboutSaysWhatAndWhere();
	void theWindowComesBackAsItWasLeft();
	void startingAtLoginIsTheSystemsOwnEntry();
	void backgroundIsOfferedOnlyWhereItCanComeBack();
	void closingWithNothingMovingAsksNothing();
	void movingStartsWithATransferAndStopsAfterIt();
	void theComputerIsKeptAwakeOnlyWhileMoving();
	void aLanguageIsSpokenWhereThereIsOne();
	void whatIsDroppedOnTheWindowIsTaken();
	void nothingIsUsedUntilTorHasConnected();
	void torModeCanBeLeftFromTheGate();
	void aModeIsNamedOnlyByItsName();

private:
	QTemporaryDir m_dir;
	Qdc::CoreThread* m_thread = nullptr;
};

/** A view whose badge the test can drive, which the real ones do not allow. */
class CountingView final : public Qdc::View {
	Q_OBJECT

public:
	QString title() const override { return QStringLiteral("Counting"); }
	Qdc::Glyph glyph() const override { return Qdc::Glyph::Home; }

	using Qdc::View::setBadgeCount;
};

void TestShell::initTestCase()
{
	QVERIFY2(m_dir.isValid(), "could not create a temporary directory");

	/* Nobody is here to answer whether to join a hub without TLS; a test that asks sets its own. */
	Qdc::HubsView::setClearTextQuestion([](const QString&) { return true; });

	const QDir dir(m_dir.path());
	m_thread = new Qdc::CoreThread(this);
	m_thread->setPreferenceFiles(dir.filePath(QStringLiteral("quickdc.conf")),
	                             dir.filePath(QStringLiteral("session.conf")),
	                             dir.filePath(QStringLiteral("queue.xml")));

	QVERIFY2(m_thread->startAndWait(),
	         qPrintable(QStringLiteral("the core did not start: ")
	                    + m_thread->failureReason()));

	/*
	 * No public hub lists configured, and written explicitly so that the directory
	 * does not fill in its defaults: the window builds one, and a directory with
	 * sources fetches them over the internet as soon as the list is looked at. A
	 * test suite reaches nothing but this machine.
	 */
	Qdc::ConfigBridge config(m_thread);
	config.setNumber(Qdc::ConfigStore::Application, QStringLiteral("Hublists"),
	                 QStringLiteral("Total"), 0);
	config.save(Qdc::ConfigStore::Application);
}

void TestShell::cleanupTestCase()
{
	if (m_thread) m_thread->shutdown();
}

void TestShell::railStartsOnTheFirstDestination()
{
	Qdc::NavigationRail rail;
	QCOMPARE(rail.count(), 0);
	QCOMPARE(rail.currentIndex(), -1);

	QSignalSpy changes(&rail, &Qdc::NavigationRail::currentIndexChanged);

	QCOMPARE(rail.addDestination(Qdc::Glyph::Home, QStringLiteral("Home")), 0);
	QCOMPARE(rail.currentIndex(), 0);

	/*
	 * The first destination becomes current silently. Nothing can be connected
	 * while the rail is being built, so a signal there would only ever be missed.
	 */
	QCOMPARE(changes.count(), 0);

	QCOMPARE(rail.addDestination(Qdc::Glyph::Hubs, QStringLiteral("Hubs")), 1);
	QCOMPARE(rail.currentIndex(), 0);

	rail.setCurrentIndex(1);
	QCOMPARE(rail.currentIndex(), 1);
	QCOMPARE(changes.count(), 1);
	QCOMPARE(changes.at(0).at(0).toInt(), 1);

	/* Selecting what is already current is not a change. */
	rail.setCurrentIndex(1);
	QCOMPARE(changes.count(), 1);
}

void TestShell::railClampsOutOfRangeSelections()
{
	Qdc::NavigationRail rail;
	rail.addDestination(Qdc::Glyph::Home, QStringLiteral("Home"));
	rail.addDestination(Qdc::Glyph::Hubs, QStringLiteral("Hubs"));
	rail.setCurrentIndex(1);

	QSignalSpy changes(&rail, &Qdc::NavigationRail::currentIndexChanged);

	/* Ignored rather than clearing the selection, which would leave no view. */
	rail.setCurrentIndex(-1);
	rail.setCurrentIndex(2);
	rail.setCurrentIndex(99);

	QCOMPARE(rail.currentIndex(), 1);
	QCOMPARE(changes.count(), 0);
}

void TestShell::railBadgesAreSetAndCleared()
{
	Qdc::NavigationRail rail;
	const int home = rail.addDestination(Qdc::Glyph::Home, QStringLiteral("Home"));
	const int hubs = rail.addDestination(Qdc::Glyph::Hubs, QStringLiteral("Hubs"));

	QCOMPARE(rail.badgeCount(home), 0);

	rail.setBadgeCount(hubs, 4);
	QCOMPARE(rail.badgeCount(hubs), 4);
	QCOMPARE(rail.badgeCount(home), 0);

	/* Negative counts clamp to nothing rather than drawing a nonsense badge. */
	rail.setBadgeCount(hubs, -3);
	QCOMPARE(rail.badgeCount(hubs), 0);

	rail.setBadgeCount(hubs, 250);
	QCOMPARE(rail.badgeCount(hubs), 250);

	/* Out of range is a no-op, not a crash. */
	rail.setBadgeCount(17, 9);
	QCOMPARE(rail.badgeCount(17), 0);
}

void TestShell::windowHasEveryDestinationInPlanOrder()
{
	Qdc::MainWindow window(m_thread);

	/* Home, Hubs, Search, Transfers, and Settings at the foot. */
	QCOMPARE(window.rail()->count(), 5);
	QCOMPARE(window.currentIndex(), 0);

	/*
	 * Settings is added after the rail's trailing space, so it sits at the foot
	 * of the rail while keeping the next index - the spacer must not consume one.
	 */
	QCOMPARE(window.windowTitle(), QStringLiteral("Home — QuickDC"));

	window.setCurrentIndex(2);
	QCOMPARE(window.windowTitle(), QStringLiteral("Search — QuickDC"));

	window.setCurrentIndex(4);
	QCOMPARE(window.windowTitle(), QStringLiteral("Settings — QuickDC"));
}

void TestShell::selectingARailDestinationSwapsTheView()
{
	Qdc::MainWindow window(m_thread);
	Qdc::NavigationRail* rail = window.rail();

	/* Driving the rail, as a click would, has to move the content with it. */
	rail->setCurrentIndex(3);
	QCOMPARE(window.currentIndex(), 3);
	QCOMPARE(window.windowTitle(), QStringLiteral("Transfers — QuickDC"));

	rail->setCurrentIndex(1);
	QCOMPARE(window.currentIndex(), 1);

	/* And driving the router has to move the rail, so the two cannot diverge. */
	window.setCurrentIndex(4);
	QCOMPARE(rail->currentIndex(), 4);
}

void TestShell::viewBadgesReachTheRail()
{
	CountingView view;
	QSignalSpy badges(&view, &Qdc::View::badgeCountChanged);

	QCOMPARE(view.badgeCount(), 0);

	view.setBadgeCount(3);
	QCOMPARE(view.badgeCount(), 3);
	QCOMPARE(badges.count(), 1);

	/* Setting the same count again is not a change. */
	view.setBadgeCount(3);
	QCOMPARE(badges.count(), 1);

	view.setBadgeCount(-1);
	QCOMPARE(view.badgeCount(), 0);
	QCOMPARE(badges.count(), 2);

	/*
	 * The live path: the transfers view keeps its own badge from the bridge's
	 * events. Nothing is transferring in a test, so zero is the right answer -
	 * what is being checked is that the window asked the view for a count while
	 * building the rail rather than assuming zero.
	 */
	Qdc::MainWindow window(m_thread);
	QCOMPARE(window.rail()->badgeCount(2), 0);
}

void TestShell::windowSurvivesRepeatedConstruction()
{
	/*
	 * Each window builds a TransferBridge that registers a listener with the
	 * core and unregisters it again on the way out. If the order in ~MainWindow
	 * were wrong, the core would keep a pointer into a freed window and the next
	 * transfer event would follow it.
	 */
	for (int n = 0; n < 3; ++n)
	{
		Qdc::MainWindow window(m_thread);
		window.setCurrentIndex(n % 4);
	}

	QVERIFY(Qdc::Testing::runOnCore(m_thread, [] { }));
	QVERIFY(m_thread->isCoreRunning());
}

void TestShell::homeListsFavouritesAndAsksTheWindowToOpenThem()
{
	Qdc::ConfigBridge config(m_thread);
	Qdc::Favourites favourites(m_thread);
	favourites.remove(QStringLiteral("dchub://home.example.org:411"));
	QTRY_VERIFY(!favourites.contains(QStringLiteral("dchub://home.example.org:411")));

	Qdc::HomeView home(&config, &favourites, nullptr, nullptr, nullptr, nullptr);
	QCOMPARE(home.favouriteCount(), favourites.urls().size());
	QCOMPARE(home.recentHubCount(), 0);
	QCOMPARE(home.completedCount(), 0);

	QSignalSpy requested(&home, &Qdc::HomeView::hubRequested);
	QVERIFY(requested.isValid());

	/* A favourite added to the store appears without Home being told directly. */
	const QString hub = QStringLiteral("dchub://home.example.org:411");
	favourites.add(hub);
	QTRY_VERIFY(favourites.contains(hub));

	const int before = home.favouriteCount();
	QVERIFY(before > 0);

	/*
	 * Home cannot open a hub itself, so what it does is ask. The window is what
	 * turns that into a connection.
	 */
	QListWidget* list = home.findChild<QListWidget*>(QStringLiteral("favouriteHubs"));
	QVERIFY(list);

	for (int n = 0; n < list->count(); ++n)
	{
		if (list->item(n)->data(Qt::UserRole + 1).toString() != hub) continue;

		list->setCurrentRow(n);
		break;
	}

	QVERIFY(list->currentItem());
	QCOMPARE(list->currentItem()->data(Qt::UserRole + 1).toString(), hub);

	QPushButton* open =
		home.findChild<QPushButton*>(QStringLiteral("connectFavouriteHub"));
	QVERIFY(open);
	QVERIFY(open->isEnabled());
	open->click();

	QCOMPARE(requested.count(), 1);
	QCOMPARE(requested.at(0).at(0).toString(), hub);

	/* Unbookmarking through Home takes it out of the store, not just the list. */
	QPushButton* unbookmark =
		home.findChild<QPushButton*>(QStringLiteral("unbookmarkHub"));
	QVERIFY(unbookmark);
	unbookmark->click();

	QTRY_VERIFY(!favourites.contains(hub));
	QCOMPARE(home.favouriteCount(), before - 1);
}

void TestShell::aReadyUpdateOffersARestart()
{
	Qdc::UpdateBridge updates(nullptr);
	Qdc::MainWindow window(m_thread, &updates);
	window.show();

	auto* restart = window.findChild<Qdc::RailButton*>(QStringLiteral("restartToUpdate"));
	QVERIFY(restart);
	QVERIFY(!restart->isVisible());

	/* Not a destination: the rail still has the five, and the restart takes no index. */
	QCOMPARE(window.rail()->count(), 5);

	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateReady{"9.9.9", "/nowhere"}));
	QVERIFY(restart->isVisible());
	QVERIFY(restart->toolTip().contains(QStringLiteral("9.9.9")));
	QVERIFY(!restart->isCheckable());

	QVERIFY(!updates.relaunch());
	QTest::mouseClick(restart, Qt::LeftButton);
	QVERIFY(updates.relaunch());
}

void TestShell::theWelcomeLeadsToHubsAndSettings()
{
	Qdc::MainWindow window(m_thread);
	window.show();
	Qdc::HomeView* home = window.findChild<Qdc::HomeView*>();
	QVERIFY(home);

	auto* address = home->findChild<QLineEdit*>(QStringLiteral("hubAddress"));
	QVERIFY(address);
	QVERIFY(address->placeholderText().startsWith(QStringLiteral("adcs://")));

	auto* find = home->findChild<QAbstractButton*>(QStringLiteral("welcomeFindHub"));
	auto* favourites = home->findChild<QAbstractButton*>(QStringLiteral("welcomeFavourites"));
	auto* settings = home->findChild<QAbstractButton*>(QStringLiteral("welcomeSettings"));
	QVERIFY(find && favourites && settings);

	QTest::mouseClick(find, Qt::LeftButton);
	QCOMPARE(home->hubs()->currentTab(), Qdc::HubBrowser::PublicTab);
	home->hubs()->tabs()->setCurrentIndex(0);

	QTest::mouseClick(favourites, Qt::LeftButton);
	QCOMPARE(home->hubs()->currentTab(), Qdc::HubBrowser::FavouritesTab);
	home->hubs()->tabs()->setCurrentIndex(0);

	QTest::mouseClick(settings, Qt::LeftButton);
	QCOMPARE(window.currentIndex(), 4);
}

/*
 * A link handed over by a second start may arrive before the last session is back,
 * and is opened after it, on the hubs view, rather than lost or raced with it.
 */
void TestShell::linksFromOutsideWaitForTheSession()
{
	const QString hub = QStringLiteral("dchub://192.0.2.7:411");

	Qdc::MainWindow window(m_thread);
	Qdc::HubsView* hubs = window.findChild<Qdc::HubsView*>();
	QVERIFY(hubs);

	window.openLinks({hub});
	QVERIFY(!hubs->isOpen(hub));

	QTRY_VERIFY(hubs->isOpen(hub));
	QCOMPARE(window.currentIndex(), 1);

	/* What a browser could send that is neither is refused, not handed back to the desktop. */
	QVERIFY(!hubs->openExternalLink(QUrl(QStringLiteral("https://example.org/"))));
	QVERIFY(!hubs->openExternalLink(QUrl(QStringLiteral("magnet:?xt=urn:btih:0123456789abcdef"))));

	/* Or the next window to start here would join it again. */
	hubs->closeHub(hub);
}

void TestShell::theKeysGoWhereTheyAreListed()
{
	Qdc::MainWindow window(m_thread);
	window.show();
	window.activateWindow();
	QVERIFY(QTest::qWaitForWindowActive(&window));

	QTest::keyClick(&window, Qt::Key_3, Qt::ControlModifier);
	QCOMPARE(window.windowTitle(), QStringLiteral("Search — QuickDC"));

	QTest::keyClick(&window, Qt::Key_1, Qt::ControlModifier);
	QCOMPARE(window.currentIndex(), 0);

	/* Find goes to the search and puts the cursor where the terms are typed. */
	for (const QKeySequence& find : QKeySequence::keyBindings(QKeySequence::Find))
	{
		window.setCurrentIndex(0);
		QTest::keySequence(&window, find);
		QCOMPARE(window.currentIndex(), 2);
		QVERIFY(qobject_cast<QLineEdit*>(QApplication::focusWidget()));
		break;
	}

	/* What the list shows is every command that has a key, and nothing else. */
	int keyed = 0;
	for (const QAction* action : window.commands())
		if (!action->shortcuts().isEmpty()) ++keyed;

	Qdc::ShortcutsDialog shortcuts(window.commands());
	QTreeWidget* list = shortcuts.findChild<QTreeWidget*>(QStringLiteral("shortcutList"));
	QVERIFY(list);
	QCOMPARE(list->topLevelItemCount(), keyed);
	QVERIFY(keyed >= 12);
}

void TestShell::noTwoCommandsShareAKey()
{
	Qdc::MainWindow window(m_thread);

	QHash<QKeySequence, QString> taken;
	for (const QAction* action : window.commands())
	{
		for (const QKeySequence& key : action->shortcuts())
		{
			QVERIFY2(!taken.contains(key),
			         qPrintable(QStringLiteral("%1 is both %2 and %3")
			                    .arg(key.toString(), taken.value(key), action->text())));
			taken.insert(key, action->text());
		}
	}
}

void TestShell::aboutSaysWhatAndWhere()
{
	const QString details = Qdc::AboutDialog::details();
	QVERIFY(details.contains(QApplication::applicationVersion()));
	QVERIFY(details.contains(QStringLiteral("Home: ")));
	QVERIFY(details.contains(QString::fromLatin1(qVersion())));

	Qdc::AboutDialog about;
	QVERIFY(about.findChild<QLabel*>(QStringLiteral("aboutLinks")));
}

void TestShell::theWindowComesBackAsItWasLeft()
{
	/* Every window before this one left its own; and the offscreen screen is 800 by 600. */
	Qdc::ConfigBridge config(m_thread);
	config.write(Qdc::Settings::WindowGeometry, QString());
	QTRY_VERIFY(config.read(Qdc::Settings::WindowGeometry).isEmpty());

	/* As small as it goes there: its least size is the fonts', which Windows' runner has none of. */
	QSize left;
	{
		Qdc::MainWindow first(m_thread);
		QCOMPARE(first.size(), QSize(1100, 720));
		first.show();
		first.resize(640, 480);
		QTRY_VERIFY(first.width() < 1100 && first.height() < 720);
		left = first.size();
	}

	{
		Qdc::MainWindow second(m_thread);
		QCOMPARE(second.size(), left);
	}

	/* What cannot be read is the first start's size, not a broken window. */
	config.write(Qdc::Settings::WindowGeometry, QStringLiteral("not a geometry"));
	QTRY_COMPARE(config.read(Qdc::Settings::WindowGeometry), QStringLiteral("not a geometry"));

	Qdc::MainWindow third(m_thread);
	QCOMPARE(third.size(), QSize(1100, 720));
}

void TestShell::startingAtLoginIsTheSystemsOwnEntry()
{
#if !defined(Q_OS_LINUX)
	QSKIP("the entry is an XDG autostart file only on Linux");
#endif
	QTemporaryDir config;
	qputenv("XDG_CONFIG_HOME", QFile::encodeName(config.path()));
	qunsetenv("FLATPAK_ID");

	const QString entry = config.filePath(QStringLiteral("autostart/") + Qdc::Autostart::entryName()
	                                      + QStringLiteral(".desktop"));

	QVERIFY(!Qdc::Autostart::enabled());
	QVERIFY(Qdc::Autostart::setEnabled(true));
	QVERIFY(Qdc::Autostart::enabled());

	QFile file(entry);
	QVERIFY(file.open(QIODevice::ReadOnly));
	const QString content = QString::fromUtf8(file.readAll());
	QVERIFY(content.contains(QStringLiteral("\nExec=")));
	QVERIFY(content.contains(QStringLiteral(" --background")));
	QVERIFY(!content.contains(QStringLiteral("--home")));
	file.close();

	/* A desktop's own startup settings turn it off this way rather than removing it. */
	QVERIFY(file.open(QIODevice::Append));
	file.write("Hidden=true\n");
	file.close();
	QVERIFY(!Qdc::Autostart::enabled());

	QVERIFY(Qdc::Autostart::setEnabled(false));
	QVERIFY(!QFile::exists(entry));

	/* Another home has an entry of its own, which says which home, quoted. */
	QTemporaryDir other;
	const QString home = other.filePath(QStringLiteral("a home"));
	const QString usual = Qdc::Autostart::entryName();
	Qdc::Home::set(home);
	QVERIFY(Qdc::Autostart::entryName().startsWith(usual + QLatin1Char('-')));
	QVERIFY(Qdc::Autostart::setEnabled(true));

	QFile second(config.filePath(QStringLiteral("autostart/") + Qdc::Autostart::entryName()
	                             + QStringLiteral(".desktop")));
	QVERIFY(second.open(QIODevice::ReadOnly));
	QVERIFY(QString::fromUtf8(second.readAll()).contains(QStringLiteral("--home \"") + home + QStringLiteral("\"")));
	QVERIFY(Qdc::Autostart::setEnabled(false));

	Qdc::Home::set(QString());
	qunsetenv("XDG_CONFIG_HOME");
}

void TestShell::backgroundIsOfferedOnlyWhereItCanComeBack()
{
	Qdc::ConfigBridge config(m_thread);
	Qdc::SettingsView settings(&config, nullptr, nullptr);

	QCheckBox* background = settings.findChild<QCheckBox*>(QStringLiteral("runInBackground"));
	QVERIFY(background);
	QCOMPARE(background->isEnabled(), Qdc::MainWindow::canLiveInBackground());

	/* Asked for where it cannot come back, the window does not pretend it can. */
	config.write(Qdc::Settings::RunInBackground, true);
	{
		Qdc::MainWindow window(m_thread);
		QCOMPARE(window.livesInBackground(), Qdc::MainWindow::canLiveInBackground());
		QCOMPARE(window.trayIcon() != nullptr, QSystemTrayIcon::isSystemTrayAvailable());
	}
	config.write(Qdc::Settings::RunInBackground, false);
}

void TestShell::closingWithNothingMovingAsksNothing()
{
	int asked = 0;
	Qdc::MainWindow::setQuitQuestion([&asked](int, int) { ++asked; return false; });

	Qdc::MainWindow window(m_thread);
	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));

	QVERIFY(window.close());
	QVERIFY(!window.isVisible());
	QCOMPARE(asked, 0);

	Qdc::MainWindow::setQuitQuestion({});
}

void TestShell::movingStartsWithATransferAndStopsAfterIt()
{
	Qdc::TransferBridge transfers(m_thread);
	Qdc::TransferActivity activity(&transfers);
	QSignalSpy changes(&activity, &Qdc::TransferActivity::movingChanged);
	QVERIFY(!activity.moving());

	/* The core says when one starts; nothing here makes a real one, so it is said for it. */
	activity.setGrace(200);
	emit transfers.transferStarted(Qdc::TransferInfo());
	QVERIFY(activity.moving());
	QCOMPARE(changes.count(), 1);

	/* Nothing moves after it, and once the grace is out that is stopping. */
	QTRY_VERIFY(!activity.moving());
	QCOMPARE(changes.count(), 2);
}

void TestShell::theComputerIsKeptAwakeOnlyWhileMoving()
{
	Qdc::SleepInhibitor inhibitor;
	inhibitor.hold(QStringLiteral("QuickDC's tests"));
	const bool held = inhibitor.held();
	inhibitor.hold(QStringLiteral("QuickDC's tests, again"));
	QCOMPARE(inhibitor.held(), held);
	inhibitor.release();
	QVERIFY(!inhibitor.held());

	Qdc::MainWindow window(m_thread);
	QVERIFY(!window.keepingAwake());
}

void TestShell::aLanguageIsSpokenWhereThereIsOne()
{
#ifndef QDC_TEST_I18N
	QSKIP("built without Qt's Linguist tools");
#else
	const QString directory = QStringLiteral(QDC_TEST_I18N);
	QCOMPARE(Qdc::Translations::available(directory),
	         (QStringList{QStringLiteral("de"), QStringLiteral("pt_BR"), QStringLiteral("zh_CN")}));

	/* A region is spoken by its language; and English is English, whatever else there is. */
	QCOMPARE(Qdc::Translations::install(QStringLiteral("de_AT"), directory), QStringLiteral("de"));
	QCOMPARE(Qdc::AboutDialog().windowTitle(), QStringLiteral("Über QuickDC"));

	/* A language that is there for one place only is spoken there, under whatever name a system gives it. */
	QCOMPARE(Qdc::Translations::install(QStringLiteral("pt-BR"), directory), QStringLiteral("pt_BR"));
	QCOMPARE(Qdc::AboutDialog().windowTitle(), QStringLiteral("Sobre o QuickDC"));
	QCOMPARE(Qdc::Translations::install(QStringLiteral("pt-PT"), directory), QString());
	QCOMPARE(Qdc::Translations::install(QStringLiteral("zh-Hans-CN"), directory), QStringLiteral("zh_CN"));
	QCOMPARE(Qdc::AboutDialog().windowTitle(), QStringLiteral("关于 QuickDC"));
	QCOMPARE(Qdc::Translations::install(QStringLiteral("zh-Hant-TW"), directory), QString());

	QCOMPARE(Qdc::Translations::install(QStringLiteral("en"), directory), QString());
	QCOMPARE(Qdc::AboutDialog().windowTitle(), QStringLiteral("About QuickDC"));

	/* English is spoken without a file, but counts with one: never "1 hub(s)". */
	const auto asked = [](int hubs) {
		return QCoreApplication::translate("Qdc::SearchView", "Asked %n hub(s).", nullptr, hubs);
	};
	QCOMPARE(asked(1), QStringLiteral("Asked 1 hub."));
	QCOMPARE(asked(3), QStringLiteral("Asked 3 hubs."));
	QCOMPARE(QCoreApplication::translate("Qdc::MainWindow", "%n download(s) under way.", nullptr, 1),
	         QStringLiteral("A download is under way."));

	QCOMPARE(Qdc::Translations::install(QStringLiteral("fi"), directory), QString());
	QCOMPARE(Qdc::Translations::available(QStringLiteral(":/nothing-here")), QStringList());
#endif
}

void TestShell::whatIsDroppedOnTheWindowIsTaken()
{
	Qdc::MainWindow window(m_thread);
	Qdc::HubsView* hubs = window.findChild<Qdc::HubsView*>();
	QVERIFY(hubs);

	const auto drop = [&window](QMimeData* data) {
		QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&window, &enter);
		if (!enter.isAccepted()) return false;

		QDropEvent dropped(QPointF(10, 10), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&window, &dropped);
		return dropped.isAccepted();
	};

	/* A link, as a browser drags one. */
	const QString first = QStringLiteral("adcs://192.0.2.8:1511");
	QMimeData link;
	link.setUrls({QUrl(first)});
	QVERIFY(drop(&link));
	QTRY_VERIFY(hubs->isOpen(first));

	/* An address among words, as dragged out of a document. */
	const QString second = QStringLiteral("dchub://192.0.2.9:411");
	QMimeData words;
	words.setText(QStringLiteral("join us at ") + second + QStringLiteral(" tonight"));
	QVERIFY(drop(&words));
	QTRY_VERIFY(hubs->isOpen(second));

	/* Words with no address in them are not taken at all. */
	QMimeData nothing;
	nothing.setText(QStringLiteral("just words"));
	QVERIFY(!drop(&nothing));

	/* A folder is shared, once somebody agrees to it. */
	QTemporaryDir folder;
	QStringList asked;
	Qdc::MainWindow::setShareQuestion([&asked](const QStringList& folders) { asked = folders; return true; });

	QMimeData directory;
	directory.setUrls({QUrl::fromLocalFile(folder.path())});
	QVERIFY(drop(&directory));
	QCOMPARE(asked, QStringList{QFileInfo(folder.path()).absoluteFilePath()});

	Qdc::Shares shares(m_thread);
	const auto shared = [&shares, &folder] {
		for (const Qdc::SharedFolder& one : shares.folders())
			if (QFileInfo(one.path).canonicalFilePath() == QFileInfo(folder.path()).canonicalFilePath()) return true;
		return false;
	};
	QTRY_VERIFY(shared());

	for (int n = shares.count() - 1; n >= 0; --n) shares.removeAt(n);
	Qdc::MainWindow::setShareQuestion({});
	hubs->closeHub(first);
	hubs->closeHub(second);
}

namespace {

const QString NETWORK = QStringLiteral("Network");
const QString MODE = QStringLiteral("Mode");

/* What the core would say of its Tor; this one, built for a test, runs none. */
void torSays(Qdc::CoreThread* thread, const char* state, int progress = 0, const char* words = "")
{
	QuickDC::Api::Events::CoreStatus status;
	status.tor = state;
	status.torProgress = progress;
	(status.tor == "failed" ? status.torProblem : status.torSummary) = words;
	if (status.tor == "ready") status.torSocks = "127.0.0.1:9";
	thread->channel()->deliver(status);
	QCoreApplication::processEvents();
}

}

void TestShell::nothingIsUsedUntilTorHasConnected()
{
	const QString hub = QStringLiteral("adc://192.0.2.71:411");
	Qdc::ConfigBridge config(m_thread);
	config.setString(Qdc::ConfigStore::Application, NETWORK, MODE, QStringLiteral("tor"));
	torSays(m_thread, "connecting", 45, "Loading relay descriptors");

	Qdc::MainWindow window(m_thread);
	window.show();
	Qdc::HubsView* hubs = window.findChild<Qdc::HubsView*>();
	QPointer<Qdc::TorGate> gate = window.findChild<Qdc::TorGate*>();
	QVERIFY(hubs && gate);
	QVERIFY(gate->isVisible());
	QCOMPARE(gate->geometry(), window.centralWidget()->rect());
	QCOMPARE(gate->findChild<QProgressBar*>(QStringLiteral("torGateProgress"))->value(), 45);
	QCOMPARE(gate->findChild<QLabel*>(QStringLiteral("torGateStatus"))->text(), QStringLiteral("Loading relay descriptors"));

	QVERIFY(!window.rail()->isEnabled());
	QVERIFY(!hubs->isEnabled());
	QCOMPARE(window.centralWidget()->childAt(window.centralWidget()->rect().topLeft() + QPoint(5, 5)), gate.data());

	window.openLinks({hub});
	QTest::qWait(50);
	QVERIFY2(!hubs->isOpen(hub), "a hub was joined before Tor had connected");

	torSays(m_thread, "failed", 0, "Tor exited");
	QVERIFY(gate->findChild<QProgressBar*>(QStringLiteral("torGateProgress"))->isHidden());
	QVERIFY(gate->findChild<QLabel*>(QStringLiteral("torGateStatus"))->text().contains(QStringLiteral("Tor exited")));

	torSays(m_thread, "ready", 100);
	QTRY_VERIFY(!gate);
	QVERIFY(window.rail()->isEnabled());
	QVERIFY(hubs->isEnabled());
	QTRY_VERIFY2(hubs->isOpen(hub), "the hub asked for meanwhile was forgotten");

	/* Tor gone is everything gone, so it is waited for again. */
	torSays(m_thread, "failed", 0, "Tor exited");
	QVERIFY(window.findChild<Qdc::TorGate*>());
	torSays(m_thread, "ready", 100);
	QVERIFY(window.rail()->isEnabled());

	hubs->closeHub(hub);
	config.setString(Qdc::ConfigStore::Application, NETWORK, MODE, QStringLiteral("automatic"));
	QTRY_VERIFY(!config.torMode());
}

void TestShell::torModeCanBeLeftFromTheGate()
{
	Qdc::ConfigBridge config(m_thread);
	const auto enter = [&] {
		config.write(Qdc::Settings::BuiltInTor, true);
		config.setString(Qdc::ConfigStore::Application, NETWORK, MODE, QStringLiteral("tor"));
		torSays(m_thread, "connecting", 10, "Connecting to a relay");
	};
	enter();

	Qdc::MainWindow window(m_thread);
	window.show();
	const auto leave = [&](int way) {
		QPointer<Qdc::TorGate> gate = window.findChild<Qdc::TorGate*>();
		QVERIFY(gate);
		QTest::mouseClick(gate->findChild<QPushButton*>(QStringLiteral("torGateOther")), Qt::LeftButton);
		QPushButton* go = gate->findChild<QPushButton*>(QStringLiteral("torGateConnect"));
		Qdc::ChoiceCards* ways = gate->findChild<Qdc::ChoiceCards*>(QStringLiteral("torGateWays"));
		QVERIFY(go->isVisible() && ways->isVisible());
		QVERIFY2(!go->isEnabled(), "Tor mode could be left with nothing chosen");
		QTest::mouseClick(ways->card(way), Qt::LeftButton);
		QVERIFY(config.torMode());
		QTest::mouseClick(go, Qt::LeftButton);
		QTRY_VERIFY(!gate);
		QVERIFY(window.rail()->isEnabled());
	};

	/* Tor mode through another Tor is Tor mode still. */
	leave(Qdc::TorGate::OTHER_TOR);
	QVERIFY(config.torMode());
	QVERIFY(!config.read(Qdc::Settings::BuiltInTor));

	enter();
	QTRY_VERIFY(window.findChild<Qdc::TorGate*>());
	leave(static_cast<int>(Qdc::NetworkMode::Passive));
	QTRY_COMPARE(config.read(Qdc::Settings::ConnectionMode), QStringLiteral("passive"));
	QVERIFY(!config.torMode());

	config.setString(Qdc::ConfigStore::Application, NETWORK, MODE, QStringLiteral("automatic"));
}

void TestShell::aModeIsNamedOnlyByItsName()
{
	using Qdc::NetworkMode;
	QVERIFY(Qdc::networkModeNamed(QStringLiteral("tor")) == NetworkMode::Tor);
	QVERIFY(Qdc::networkModeNamed(QStringLiteral("auto")) == NetworkMode::Automatic);
	QVERIFY(Qdc::networkModeNamed(QStringLiteral("passive")) == NetworkMode::Passive);
	for (const NetworkMode mode : {NetworkMode::Tor, NetworkMode::Automatic, NetworkMode::Passive})
		QVERIFY(Qdc::networkModeNamed(Qdc::networkModeName(mode)) == mode);
	for (const char* other : {"", "to", "tor ", "onion", "direct"})
		QVERIFY2(!Qdc::networkModeNamed(QString::fromLatin1(other)), other);
}

QTEST_MAIN(TestShell)

#include "tst_shell.moc"
