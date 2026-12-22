/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include <core/configbridge.h>
#include <core/updatebridge.h>
#include <api/protocol.h>
#include <core/corethread.h>
#include <core/dropbridge.h>
#include <core/shares.h>
#include <core/transferbridge.h>
#include <core/testing.h>
#include <gui/reachabilitypanel.h>
#include <gui/settingspictures.h>
#include <gui/settingsview.h>
#include <gui/theme.h>
#include <gui/settingswidgets.h>
#include <gui/setupview.h>
#include <gui/themepicker.h>

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QMessageBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QCheckBox>
#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <core/hubdirectory.h>
#include <core/suppressed.h>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QSpinBox>
#include <QScrollArea>
#include <QToolButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QTest>

/**
 * Settings: the shared folder list, and the form's binding to the configuration.
 *
 * The form is driven through its fields, found by name, and
 * the values are checked where they end up - in the core's own preference store -
 * because that is the contract: what is typed here is what the core reads next
 * time it looks.
 */
class TestSettings : public QObject {
	Q_OBJECT

private slots:
	void initTestCase();
	void cleanupTestCase();

	void sharesRoundTripThroughTheStore();
	void sharesRejectDuplicatesAndDescendants();
	void sharesNameDefaultsToTheFolderName();
	void sharesStripTheSeparatorFromNames();
	void sharesShrinkWithoutLeavingATail();

	void formLoadsTheStoredValues();
	void anUnsetFieldShowsWhatTheCoreUses();
	void openingThePageWritesNothing();
	void formDoesNotWaitForABusyCore();
	void aTextFieldAppliesWhenItIsLeft();
	void numbersAndSwitchesApplyAtOnce();
	void figuresAreWrittenInTheUnitsTheCoreReads();
	void aSettingChangedElsewhereShowsOnThePage();
	void aFigureTheCoreWouldClampShowsAsClamped();
	void formAddsAFolderWithQtsOwnChooser();

	void eachConnectionModeAppliesWhenChosen();
	void automaticDecidesTheSettingsUnderIt();
	void passiveTurnsOffWhatItCannotUse();
	void aModeThatHidesThePortDoesNotRewriteIt();
	void aModeShowsOnlyThePlumbingItIsAbout();
	void theModeCardsAreNeverCutShort();
	void theSetupWritesWhatWasChosenAndThenLetsGo();
	void aNicknameHubsTurnAwayIsRefused();
	void anOlderInstallationKeepsTheWayItConnects();
	void theSetupsCardsAreNeverCutShort();
	void theSwitchesUnderAdvancedApplyWhenTicked();
	void aTickOnItsWayIsNotUndoneByAReload();
	void eachModeSaysInAWordWhatItDoesInstead();
	void thePageSaysWhichPortIsInUse();
	void noModeOffersAFieldForTheReachabilityServer();
	void aServerNamedByHandSurvivesChoosingAMode();
	void theCostlySwitchesSayWhatTheyCost();

	void thePanelDrawsItsThreeAnswersApart();
	void aFamilyNobodyMeasuredIsNotDrawnAsAFailure();
	void aVerdictForOneFamilyLeavesTheOtherAlone();
	void aServersOwnWordsCannotBecomeMarkupInATooltip();
	void hidingThePortsLeavesTheAddress();
	void everyRunThatStartsAlsoEndsTheCheckingLine();
	void anUnconfiguredServerSaysSoRatherThanNothing();

	void thePagesThatDiscloseSaySoInOneLine();
	void updatesAreTurnedOffWhereTheCoreReadsIt();
	void diagnosticsAreOfferedOnlyWhereTheyCanBeSent();
	void aWebProxyIsKeptAndSaysWhenItStopsThings();
	void aThemeIsChosenFromItsPreview();
	void notificationsAreKeptAndCanBeTried();
	void theDiagramDrawsWhatWasMeasured();
	void updatesCanBeCheckedForAndSayWhereTheyStand();
	void transferSpeedsAreLimitedInBytesASecond();
	void thePicturesFollowWhatThePageSays();
	void aHubIsListedOnlyWhenAskedAndSaysWhyNot();
	void theHubListsAreChangedOnTheConnectionPage();
	void theLocalHubsBoardsAreAddedChangedAndRemoved();
	void theSuppressedAreListedToBeRemoved();

private:
	QString scratch(const QString& name) const;

	/** Let the core carry out what was asked of it, and its answers arrive here. */
	void settle();

	void clearShares(Qdc::Shares& shares);

	/** A field by object name, so the form's internals stay private. */
	template<typename T>
	T* field(Qdc::SettingsView& view, const QString& label) const;

	QTemporaryDir m_dir;
	Qdc::CoreThread* m_thread = nullptr;
	Qdc::ConfigBridge* m_config = nullptr;
};

QString TestSettings::scratch(const QString& name) const
{
	return QDir(m_dir.path()).filePath(name);
}

void TestSettings::settle()
{
	QVERIFY(Qdc::Testing::runOnCore(m_thread, [] {}));
	QCoreApplication::sendPostedEvents();
	QCoreApplication::processEvents();
}

void TestSettings::initTestCase()
{
	QVERIFY2(m_dir.isValid(), "could not create a temporary directory");

	m_thread = new Qdc::CoreThread(this);
	m_thread->setPreferenceFiles(scratch(QStringLiteral("quickdc.conf")),
	                             scratch(QStringLiteral("session.conf")),
	                             scratch(QStringLiteral("queue.xml")));

	QVERIFY2(m_thread->startAndWait(),
	         qPrintable(QStringLiteral("the core did not start: ")
	                    + m_thread->failureReason()));

	m_config = new Qdc::ConfigBridge(m_thread, this);
}

void TestSettings::cleanupTestCase()
{
	if (m_thread) m_thread->shutdown();
}

/** Take every folder out of the share, and wait for the core to say so. */
void TestSettings::clearShares(Qdc::Shares& shares)
{
	while (shares.count() > 0)
	{
		const int before = shares.count();
		shares.removeAt(0);
		QTRY_COMPARE(shares.count(), before - 1);
	}
}

void TestSettings::sharesRoundTripThroughTheStore()
{
	const QString music = scratch(QStringLiteral("Music"));
	const QString video = scratch(QStringLiteral("Video"));
	QVERIFY(QDir().mkpath(music));
	QVERIFY(QDir().mkpath(video));

	{
		Qdc::Shares shares(m_thread);
		QVERIFY(shares.folders().isEmpty());

		QSignalSpy changes(&shares, &Qdc::Shares::changed);

		shares.add(music);
		shares.add(video, QStringLiteral("Films"));
		QTRY_COMPARE(changes.count(), 2);
		QCOMPARE(shares.count(), 2);
	}

	/* A second one reads back what the first asked for, in order. */
	Qdc::Shares reloaded(m_thread);
	QCOMPARE(reloaded.count(), 2);
	QCOMPARE(reloaded.folders().at(0).path, music);
	QCOMPARE(reloaded.folders().at(0).name, QStringLiteral("Music"));
	QCOMPARE(reloaded.folders().at(1).path, video);
	QCOMPARE(reloaded.folders().at(1).name, QStringLiteral("Films"));

	/*
	 * Stored as it always was: the virtual name, a colon, the real path - so a
	 * list from before the core kept it reads the same.
	 */
	QTRY_COMPARE(m_config->getString(Qdc::ConfigStore::Application,
		QStringLiteral("Shares"), QStringLiteral("Share 1")), QStringLiteral("Films:") + video);

	QCOMPARE(m_config->getNumber(Qdc::ConfigStore::Application,
		QStringLiteral("Shares"), QStringLiteral("Total shares")), 2);

	reloaded.renameAt(1, QStringLiteral("Movies"));
	QTRY_COMPARE(reloaded.folders().at(1).name, QStringLiteral("Movies"));

	reloaded.removeAt(0);
	QTRY_COMPARE(reloaded.count(), 1);
	QCOMPARE(reloaded.folders().at(0).path, video);

	clearShares(reloaded);
}

void TestSettings::sharesRejectDuplicatesAndDescendants()
{
	const QString parent = scratch(QStringLiteral("Library"));
	const QString child = scratch(QStringLiteral("Library/Records"));
	QVERIFY(QDir().mkpath(child));

	Qdc::Shares shares(m_thread);
	clearShares(shares);

	QSignalSpy refused(&shares, &Qdc::Shares::refused);

	shares.add(parent);
	QTRY_COMPARE(shares.count(), 1);

	/* The same folder twice, a trailing separator naming the same folder, and one
	   inside it - which would put every file in it into the file list twice. */
	shares.add(parent);
	shares.add(parent + QLatin1Char('/'));
	shares.add(child);
	QTRY_COMPARE(refused.count(), 3);
	for (const QList<QVariant>& one : refused)
		QCOMPARE(one.at(1).value<Qdc::ShareRefusal>(), Qdc::ShareRefusal::AlreadyShared);
	QCOMPARE(shares.count(), 1);

	/* The other way round is allowed: the parent was not shared before. */
	clearShares(shares);
	shares.add(child);
	shares.add(parent);
	QTRY_COMPARE(shares.count(), 2);

	refused.clear();
	shares.add(QString());
	QTRY_COMPARE(refused.count(), 1);
	QCOMPARE(refused.at(0).at(1).value<Qdc::ShareRefusal>(), Qdc::ShareRefusal::NotAFolder);
	QCOMPARE(shares.count(), 2);

	clearShares(shares);
}

void TestSettings::sharesNameDefaultsToTheFolderName()
{
	const QString folder = scratch(QStringLiteral("Photographs"));
	QVERIFY(QDir().mkpath(folder));

	Qdc::Shares shares(m_thread);
	clearShares(shares);

	shares.add(folder);
	QTRY_COMPARE(shares.count(), 1);
	QCOMPARE(shares.folders().first().name, QStringLiteral("Photographs"));

	clearShares(shares);
}

void TestSettings::sharesStripTheSeparatorFromNames()
{
	const QString folder = scratch(QStringLiteral("Odd"));
	QVERIFY(QDir().mkpath(folder));

	Qdc::Shares shares(m_thread);
	clearShares(shares);

	/*
	 * A colon in the virtual name would be read back as the end of the name, so it
	 * is removed rather than stored and mis-parsed.
	 */
	shares.add(folder, QStringLiteral("a:b:c"));
	QTRY_COMPARE(shares.count(), 1);
	QCOMPARE(shares.folders().first().name, QStringLiteral("abc"));

	Qdc::Shares reloaded(m_thread);
	QCOMPARE(reloaded.folders().first().name, QStringLiteral("abc"));
	QCOMPARE(reloaded.folders().first().path, folder);

	clearShares(reloaded);
}

void TestSettings::sharesShrinkWithoutLeavingATail()
{
	Qdc::Shares shares(m_thread);
	clearShares(shares);

	for (int n = 0; n < 5; ++n)
	{
		const QString path = scratch(QStringLiteral("bulk%1").arg(n));
		QVERIFY(QDir().mkpath(path));
		shares.add(path, QStringLiteral("share%1").arg(n));
	}
	QTRY_COMPARE(shares.count(), 5);

	for (int left = 4; left >= 2; --left)
	{
		shares.removeAt(2);
		QTRY_COMPARE(shares.count(), left);
	}

	/*
	 * The group is numbered, so a shorter list has to clear the keys the longer one
	 * used - otherwise reloading finds the old tail still there.
	 */
	QTRY_VERIFY(!m_config->contains(Qdc::ConfigStore::Application, QStringLiteral("Shares"),
	                                QStringLiteral("Share 2")));
	QCOMPARE(m_config->getNumber(Qdc::ConfigStore::Application, QStringLiteral("Shares"),
	                             QStringLiteral("Total shares")), 2);

	clearShares(shares);
}

void TestSettings::formLoadsTheStoredValues()
{
	using Qdc::ConfigStore;

	m_config->setString(ConfigStore::Application, QStringLiteral("User"),
	                    QStringLiteral("Nickname"), QStringLiteral("tester"));
	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"),
	                    QStringLiteral("Slots"), 9);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	QCOMPARE(view.findChild<QLineEdit*>(QStringLiteral("identityNickname"))->text(), QStringLiteral("tester"));
	QCOMPARE(view.findChild<QSpinBox*>(QStringLiteral("transfersSlots"))->value(), 9);
}

/* The page kept defaults of its own once, and they drifted from the core's. */
void TestSettings::anUnsetFieldShowsWhatTheCoreUses()
{
	using Qdc::ConfigStore;

	m_config->remove(ConfigStore::Application, QStringLiteral("User"), QStringLiteral("Nickname"));
	m_config->remove(ConfigStore::Application, QStringLiteral("User"), QStringLiteral("Description"));
	m_config->remove(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Max users"));
	m_config->remove(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Enabled"));

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	QCOMPARE(view.findChild<QLineEdit*>(QStringLiteral("identityNickname"))->text(), QStringLiteral("QuickDC"));
	QCOMPARE(view.findChild<QLineEdit*>(QStringLiteral("identityDescription"))->text(), QStringLiteral("QuickDC user"));
	QCOMPARE(view.findChild<QSpinBox*>(QStringLiteral("localHubUsers"))->value(), 128);
	QVERIFY(!view.findChild<QCheckBox*>(QStringLiteral("localHubEnabled"))->isChecked());
}

/*
 * Nothing is written by looking: a forced claim, a gateway search, a hub answering
 * strangers and posts fetched ahead are each a disclosure somebody has to choose.
 */
void TestSettings::openingThePageWritesNothing()
{
	using Qdc::ConfigStore;

	const QList<QPair<QString, QString>> keys = {
		{QStringLiteral("Network"), QStringLiteral("Force active mode")},
		{QStringLiteral("Network"), QStringLiteral("UseUPnP")},
		{QStringLiteral("Local hub"), QStringLiteral("Enabled")},
		{QStringLiteral("Boards"), QStringLiteral("Fetch a thread ahead")},
		{QStringLiteral("User"), QStringLiteral("Nickname")},
	};
	for (const auto& [group, key] : keys) m_config->remove(ConfigStore::Application, group, key);

	Qdc::Shares shares(m_thread);
	settle();
	{
		Qdc::SettingsView view(m_config, &shares);
		view.load();
		settle();
	}
	settle();

	for (const auto& [group, key] : keys)
		QVERIFY2(!m_config->contains(ConfigStore::Application, group, key),
		         qPrintable(group + QLatin1Char('/') + key + QStringLiteral(" was written by opening the page")));
}

void TestSettings::formDoesNotWaitForABusyCore()
{
	Qdc::ConfigBridge config(m_thread);
	Qdc::Shares shares(m_thread);

	/* The page reads the bridge's copy; a blocking read per key once waited out a core turn each. */
	Qdc::Testing::post(m_thread, [] { QThread::msleep(1500); });

	QElapsedTimer timer;
	timer.start();

	Qdc::SettingsView view(&config, &shares);
	view.load();
	view.findChild<QSpinBox*>(QStringLiteral("transfersSlots"))->setValue(4);

	/* Half the core's turn: waiting for it at all takes the whole of it, while building
	   the page took up to 330 ms on a loaded Windows runner. */
	const qint64 spent = timer.elapsed();
	QVERIFY2(spent < 750, qPrintable(QStringLiteral("the page took %1 ms while the core was busy").arg(spent)));
}

void TestSettings::aTextFieldAppliesWhenItIsLeft()
{
	using Qdc::ConfigStore;

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	QLineEdit* nick = view.findChild<QLineEdit*>(QStringLiteral("identityNickname"));
	nick->setText(QStringLiteral("  typed  "));
	settle();
	QVERIFY(m_config->getString(ConfigStore::Application, QStringLiteral("User"), QStringLiteral("Nickname")) != QStringLiteral("typed"));

	emit nick->editingFinished();
	settle();
	QCOMPARE(m_config->getString(ConfigStore::Application, QStringLiteral("User"), QStringLiteral("Nickname")),
	         QStringLiteral("typed"));
}

void TestSettings::numbersAndSwitchesApplyAtOnce()
{
	using Qdc::ConfigStore;

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	view.findChild<QSpinBox*>(QStringLiteral("transfersDownloads"))->setValue(7);
	QCheckBox* fetch = view.findChild<QCheckBox*>(QStringLiteral("chatFetch"));
	fetch->setChecked(!fetch->isChecked());
	const bool fetching = fetch->isChecked();
	settle();

	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Max downloads")), 7);
	QCOMPARE(m_config->getBool(ConfigStore::Application, QStringLiteral("Chat media"), QStringLiteral("Fetch automatically"), !fetching),
	         fetching);
}

/* On by default, as the core has it, and off where the updater looks. */
void TestSettings::updatesAreTurnedOffWhereTheCoreReadsIt()
{
	using Qdc::ConfigStore;

	Qdc::Shares shares(m_thread);
	Qdc::SettingsView view(m_config, &shares);
	settle();

	QCheckBox* enabled = view.findChild<QCheckBox*>(QStringLiteral("updatesEnabled"));
	QVERIFY(enabled);
	QVERIFY(enabled->isChecked());

	enabled->setChecked(false);
	settle();
	QCOMPARE(m_config->getBool(ConfigStore::Application, QStringLiteral("Updates"), QStringLiteral("Enabled"), true), false);
}

/* One that is not usable is kept too: dropping it would let requests out directly. */
void TestSettings::aWebProxyIsKeptAndSaysWhenItStopsThings()
{
	using Qdc::ConfigStore;

	Qdc::Shares shares(m_thread);
	Qdc::SettingsView view(m_config, &shares);
	settle();

	QLineEdit* proxy = view.findChild<QLineEdit*>(QStringLiteral("connectionWebProxy"));
	QLabel* hint = view.findChild<QLabel*>(QStringLiteral("connectionWebProxyHint"));
	QVERIFY(proxy && hint);
	QVERIFY(proxy->text().isEmpty());
	QVERIFY(hint->isHidden());

	const auto enter = [&](const char* text) {
		proxy->setText(QString::fromLatin1(text));
		emit proxy->editingFinished();
		settle();
		return m_config->getString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Web proxy"));
	};

	QCOMPARE(enter(" http://proxy.example:3128 "), QStringLiteral("http://proxy.example:3128"));
	QVERIFY(!hint->isHidden());
	QVERIFY2(!hint->text().contains(QStringLiteral("stopped")), qPrintable(hint->text()));

	QCOMPARE(enter("proxy.example:3128"), QStringLiteral("proxy.example:3128"));
	QVERIFY2(hint->text().contains(QStringLiteral("stopped")), qPrintable(hint->text()));

	QCOMPARE(enter(""), QString());
	QVERIFY(hint->isHidden());
}

/* Off by default; the page is there only in a build that can report, and writes where the app reads. */
void TestSettings::diagnosticsAreOfferedOnlyWhereTheyCanBeSent()
{
	using Qdc::ConfigStore;
	Qdc::Shares shares(m_thread);

	qApp->setProperty("quickdcCrashReports", false);
	{
		Qdc::SettingsView view(m_config, &shares);
		QVERIFY(!view.findChild<QCheckBox*>(QStringLiteral("diagnosticsEnabled")));
	}

	qApp->setProperty("quickdcCrashReports", true);
	Qdc::SettingsView view(m_config, &shares);
	settle();
	QCheckBox* enabled = view.findChild<QCheckBox*>(QStringLiteral("diagnosticsEnabled"));
	QVERIFY(enabled);
	QVERIFY(!enabled->isChecked());

	enabled->setChecked(true);
	settle();
	QCOMPARE(m_config->getBool(ConfigStore::Application, QStringLiteral("Diagnostics"), QStringLiteral("Enabled"), false), true);
	qApp->setProperty("quickdcCrashReports", QVariant());
}

/* The core reads bytes; a page that wrote back what it showed would shrink these on every edit. */
void TestSettings::figuresAreWrittenInTheUnitsTheCoreReads()
{
	using Qdc::ConfigStore;

	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Chunk size"), 2 * 1024 * 1024);
	m_config->setNumber(ConfigStore::Application, QStringLiteral("Boards"), QStringLiteral("Cache size"), 128 * 1024 * 1024);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	QSpinBox* chunk = view.findChild<QSpinBox*>(QStringLiteral("transfersChunk"));
	QCOMPARE(chunk->value(), 2048);
	chunk->setValue(4096);

	QSpinBox* cache = view.findChild<QSpinBox*>(QStringLiteral("boardsCache"));
	QCOMPARE(cache->value(), 128);
	cache->setValue(64);

	QSpinBox* queue = view.findChild<QSpinBox*>(QStringLiteral("localHubSendQueue"));
	queue->setValue(96);
	settle();

	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Chunk size")), 4 * 1024 * 1024);
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Boards"), QStringLiteral("Cache size")), 64 * 1024 * 1024);
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Max send queue bytes")), 96 * 1024);
}

void TestSettings::aSettingChangedElsewhereShowsOnThePage()
{
	using Qdc::ConfigStore;

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Slots"), 5);
	QTRY_COMPARE(view.findChild<QSpinBox*>(QStringLiteral("transfersSlots"))->value(), 5);

	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Slots"), 6);
	QTRY_COMPARE(view.findChild<QSpinBox*>(QStringLiteral("transfersSlots"))->value(), 6);
}

/* Shown as what the hub will use, and not written back until somebody edits it. */
void TestSettings::aFigureTheCoreWouldClampShowsAsClamped()
{
	using Qdc::ConfigStore;

	m_config->setNumber(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Max users"), 999999);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	settle();

	QCOMPARE(view.findChild<QSpinBox*>(QStringLiteral("localHubUsers"))->value(), 65536);
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Max users")), 999999);

	m_config->remove(ConfigStore::Application, QStringLiteral("Local hub"), QStringLiteral("Max users"));
}

void TestSettings::formAddsAFolderWithQtsOwnChooser()
{
	const QString folder = scratch(QStringLiteral("Clicked"));
	QVERIFY(QDir().mkpath(folder));

	Qdc::Shares shares(m_thread);
	clearShares(shares);

	settle();
	Qdc::SettingsView view(m_config, &shares);

	QPushButton* add = nullptr;
	for (QPushButton* button : view.findChildren<QPushButton*>())
	{
		if (button->text().startsWith(QStringLiteral("Add folder"))) add = button;
	}

	QVERIFY2(add, "the form has no Add folder button");

	QListWidget* list = view.findChild<QListWidget*>(QStringLiteral("sharingFolders"));
	QVERIFY(list);
	QCOMPARE(list->count(), 0);

	/*
	 * Driven by clicking, unlike the rest of the form, because what broke was the
	 * press and not the store: the chooser was the platform's, and asked for
	 * modally that one returns at once with nothing chosen - a button that did
	 * nothing at all. So the option that refuses it is asserted here as well.
	 */
	bool sawTheChooser = false;
	bool refusedThePlatform = false;
	bool directoriesOnly = false;

	/*
	 * Looked for repeatedly rather than once, because the chooser runs an event loop
	 * of its own: a single shot scheduled before the click is answered before the
	 * chooser is even built, and the loop it then enters is where this has to fire.
	 */
	QTimer watcher;
	watcher.setInterval(20);

	QObject::connect(&watcher, &QTimer::timeout,
	                 [&folder, &sawTheChooser, &refusedThePlatform, &directoriesOnly] {
		for (QWidget* widget : QApplication::topLevelWidgets())
		{
			QFileDialog* dialog = qobject_cast<QFileDialog*>(widget);
			if (!dialog) continue;

			refusedThePlatform =
				dialog->testOption(QFileDialog::DontUseNativeDialog);
			directoriesOnly = dialog->fileMode() == QFileDialog::Directory;

			/*
			 * Typed rather than picked out of the listing. The listing is
			 * filled in as the model reads the directory, so selecting a row
			 * that is not there yet leaves whichever folder is open as the
			 * answer; accept() takes the typed path from the filesystem.
			 */
			if (QLineEdit* typed =
				dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
			{
				typed->setText(folder);
			}

			sawTheChooser = true;
			QMetaObject::invokeMethod(dialog, "accept");
			return;
		}
	});

	watcher.start();

	add->click();

	/* Opened a turn later, so the click is over before there is anything to choose. */
	QCOMPARE(list->count(), 0);

	QTRY_VERIFY(sawTheChooser);
	QTRY_COMPARE(list->count(), 1);

	watcher.stop();

	QVERIFY2(refusedThePlatform,
	         "the chooser was left to the platform, which is what did nothing");
	QVERIFY2(directoriesOnly, "the chooser offered files as well as folders");

	QCOMPARE(shares.count(), 1);
	QCOMPARE(shares.folders().first().path, folder);
	QCOMPARE(shares.folders().first().name, QStringLiteral("Clicked"));

	clearShares(shares);
}

/**
 * A verdict, as one would arrive from a DROP server.
 *
 * Built here rather than measured, which is the only way the drawing gets covered
 * at all: a real one takes a server outside willing to connect back.
 */
Qdc::ReachabilityVerdict measured(bool ipv6, Qdc::ReachabilityReach tcp,
                                  Qdc::ReachabilityReach udp)
{
	Qdc::ReachabilityVerdict verdict;

	verdict.ran = true;
	verdict.ipv6 = ipv6;
	verdict.publicAddress = ipv6 ? QStringLiteral("2001:db8::1")
	                             : QStringLiteral("198.51.100.7");
	verdict.classification = QStringLiteral("global");
	verdict.port = 1411;

	verdict.tcpReached = tcp;
	verdict.udpReached = udp;

	/* The server's own word for each outcome; empty means it did not test. */
	verdict.tcp = tcp == Qdc::ReachabilityReach::Reached ? QStringLiteral("open")
	                                                     : QStringLiteral("filtered");
	verdict.udp = udp == Qdc::ReachabilityReach::Reached ? QStringLiteral("open")
	                                                     : QStringLiteral("no_response");

	verdict.observedAt = QDateTime::fromSecsSinceEpoch(1700000000);

	return verdict;
}

/** What a cell is showing, as an image, so two states can be told apart. */
QImage cellShape(const Qdc::ReachabilityPanel& panel, const QString& name)
{
	const QLabel* icon = panel.findChild<QLabel*>(name + QStringLiteral("Icon"));
	if (!icon) return QImage();

	return icon->pixmap().toImage();
}

/**
 * Reached, blocked and unmeasured are three different pictures.
 *
 * The whole reason the panel draws a shape at all is that colour is not enough:
 * somebody who cannot tell the green from the red has to be able to read the answer
 * off the form of it. So it is not enough that the three states differ - they must
 * differ in the pixels, and a change that gave two of them the same glyph in
 * different inks would pass every other test here.
 */
void TestSettings::thePanelDrawsItsThreeAnswersApart()
{
	Qdc::ReachabilityPanel panel;

	const QImage unmeasured = cellShape(panel, QStringLiteral("reachabilityTcp4"));
	QVERIFY(!unmeasured.isNull());

	panel.setVerdict(measured(false, Qdc::ReachabilityReach::Reached,
	                          Qdc::ReachabilityReach::Blocked));

	const QImage reached = cellShape(panel, QStringLiteral("reachabilityTcp4"));
	const QImage blocked = cellShape(panel, QStringLiteral("reachabilityUdp4"));

	QVERIFY2(reached != blocked, "reached and blocked are drawn the same");
	QVERIFY2(reached != unmeasured, "reached and unmeasured are drawn the same");
	QVERIFY2(blocked != unmeasured, "blocked and unmeasured are drawn the same");
}

/**
 * A family nobody measured is drawn as nothing known, not as a port that failed.
 *
 * This is the distinction the whole panel turns on. A host with no IPv6 route
 * reports nothing for IPv6, and drawing that as a failure would send somebody off
 * to fix a network that is working perfectly - so the unmeasured family has to
 * carry the same picture it had before either family was measured, and not the one
 * the measured-and-blocked family carries.
 */
void TestSettings::aFamilyNobodyMeasuredIsNotDrawnAsAFailure()
{
	Qdc::ReachabilityPanel panel;

	const QImage nothing = cellShape(panel, QStringLiteral("reachabilityTcp6"));

	/* IPv4 measured and blocked; IPv6 not measured at all. */
	panel.setVerdict(measured(false, Qdc::ReachabilityReach::Blocked,
	                          Qdc::ReachabilityReach::Blocked));

	QCOMPARE(panel.addressText(true), QStringLiteral("not measured"));
	QCOMPARE(panel.portText(true, false), QStringLiteral("not measured"));
	QCOMPARE(panel.portText(true, true), QStringLiteral("not measured"));

	QCOMPARE(cellShape(panel, QStringLiteral("reachabilityTcp6")), nothing);

	QVERIFY2(cellShape(panel, QStringLiteral("reachabilityTcp4")) != nothing,
	         "a measured failure is drawn the same as never having asked");

	/*
	 * And a probe the server ran but could not classify is the same picture again.
	 * It carries a word, so the run did happen, but 'Unknown' is not a soft
	 * 'Blocked': the server having failed at its end says nothing whatever about
	 * this client, and withdrawing an active claim over somebody else's outage is
	 * the one mistake here that cannot be seen from the outside.
	 */
	Qdc::ReachabilityVerdict unclassified = measured(true,
		Qdc::ReachabilityReach::Unknown, Qdc::ReachabilityReach::Unknown);

	unclassified.tcp = QStringLiteral("error");
	unclassified.udp = QStringLiteral("error");

	panel.setVerdict(unclassified);

	QCOMPARE(panel.portText(true, false), QStringLiteral("check failed"));
	QCOMPARE(cellShape(panel, QStringLiteral("reachabilityTcp6")), nothing);
}

/**
 * The second family to arrive does not wipe the first.
 *
 * One run answers for one family and they finish one after the other, so a panel
 * that drew each as it came would spend most of its life describing half the
 * client while claiming to describe all of it.
 */
void TestSettings::aVerdictForOneFamilyLeavesTheOtherAlone()
{
	Qdc::ReachabilityPanel panel;

	panel.setVerdict(measured(false, Qdc::ReachabilityReach::Reached,
	                          Qdc::ReachabilityReach::Reached));
	panel.setVerdict(measured(true, Qdc::ReachabilityReach::Blocked,
	                          Qdc::ReachabilityReach::Blocked));

	QVERIFY(panel.addressText(false).contains(QStringLiteral("198.51.100.7")));
	QVERIFY(panel.addressText(true).contains(QStringLiteral("2001:db8::1")));

	QCOMPARE(panel.portText(false, false), QStringLiteral("open"));
	QCOMPARE(panel.portText(true, false), QStringLiteral("blocked"));
	QCOMPARE(panel.portText(true, true), QStringLiteral("no answer"));
}

/**
 * A reason from the server reaches a tooltip as text, never as markup.
 *
 * Every word of it was written by a third party, and a tooltip cannot be put on
 * plain text the way the labels can: Qt hands the string to a label on
 * Qt::AutoText, which would read markup in it as markup. So a server that returned
 * a bold tag would be setting the type in this client's own chrome, and one that
 * returned an image tag would have it fetch a resource.
 */
void TestSettings::aServersOwnWordsCannotBecomeMarkupInATooltip()
{
	Qdc::ReachabilityPanel panel;

	Qdc::ReachabilityVerdict verdict = measured(false,
		Qdc::ReachabilityReach::Blocked, Qdc::ReachabilityReach::Blocked);

	verdict.reason = QStringLiteral("<b>bold</b> & <img src=x>");

	panel.setVerdict(verdict);

	const QLabel* cell =
		panel.findChild<QLabel*>(QStringLiteral("reachabilityTcp4"));
	QVERIFY(cell);

	const QString tip = cell->toolTip();

	QVERIFY2(tip.contains(QStringLiteral("&lt;b&gt;")), "the tag was not escaped");
	QVERIFY2(!tip.contains(QStringLiteral("<b>")), "the tag survived as markup");
	QVERIFY2(!tip.contains(QStringLiteral("<img")), "an image tag survived");
}

/**
 * With the ports hidden the address stays, and the port rows go entirely.
 *
 * For a client that is not trying to be reached: the address is still worth
 * showing, and an inbound answer is a question nobody asked. Hidden rather than
 * drawn as dashes, because a dash invites somebody to go and find out and there is
 * nothing to find out.
 */
void TestSettings::hidingThePortsLeavesTheAddress()
{
	Qdc::ReachabilityPanel panel;

	panel.setVerdict(measured(false, Qdc::ReachabilityReach::Reached,
	                          Qdc::ReachabilityReach::Reached));
	panel.setShowPorts(false);

	QVERIFY(panel.addressText(false).contains(QStringLiteral("198.51.100.7")));

	const QLabel* tcp =
		panel.findChild<QLabel*>(QStringLiteral("reachabilityTcp4"));
	QVERIFY(tcp);
	QVERIFY2(tcp->isHidden(), "a port row is still shown");

	panel.setShowPorts(true);
	QVERIFY2(!tcp->isHidden(), "the port rows did not come back");
}

/**
 * Whatever ends a run also takes the checking line down.
 *
 * The line is the one piece of this page that a user waits on, so a state it can
 * enter and not leave is a page that looks busy for the life of the window. Both
 * ways out are checked because they are different code paths: a verdict replaces
 * what is shown, and a failure leaves every row alone and only says nobody asked.
 */
void TestSettings::everyRunThatStartsAlsoEndsTheCheckingLine()
{
	const auto checkingIsShown = [](const Qdc::ReachabilityPanel& panel) {
		for (const QLabel* label : panel.findChildren<QLabel*>())
		{
			if (label->text().contains(QStringLiteral("Checking"))) return true;
		}
		return false;
	};

	{
		Qdc::ReachabilityPanel panel;

		panel.setChecking(true);
		QVERIFY(checkingIsShown(panel));

		panel.setVerdict(measured(false, Qdc::ReachabilityReach::Reached,
		                          Qdc::ReachabilityReach::Reached));

		QVERIFY2(!checkingIsShown(panel), "a verdict left the page saying it was checking");
	}

	{
		Qdc::ReachabilityPanel panel;

		panel.setChecking(true);
		QVERIFY(checkingIsShown(panel));

		panel.setFailure(QStringLiteral("the server could not be reached"));

		QVERIFY2(!checkingIsShown(panel), "a failure left the page saying it was checking");
	}
}

/**
 * With no server named, asking for a check says why rather than going quiet.
 *
 * The core's own call answers a bare false for this, which is indistinguishable
 * from a run already being in flight - so the bridge has to recognise the
 * unconfigured case itself and say so. Silence here is what would leave somebody
 * looking at a page that never answers, and no measurement is attempted, so this
 * costs no network: the refusal happens before anything is dialled.
 *
 * The other half - a run that does start, and says so - cannot be reached from
 * here. A core built with named preference files, which is every core a test has,
 * deliberately has no reachability check at all: it has no listening socket, so
 * there is nothing to measure. That half is pinned in the core's own suite, where
 * a check can be constructed directly; see dropcheck_a_run_says_that_it_started.
 */
void TestSettings::anUnconfiguredServerSaysSoRatherThanNothing()
{
	using Qdc::ConfigStore;

	m_config->setString(ConfigStore::Application, QStringLiteral("Network"),
	                    QStringLiteral("Reachability server"), QString());
	m_config->save(ConfigStore::Application);

	Qdc::DropBridge bridge(m_thread);

	QSignalSpy failed(&bridge, &Qdc::DropBridge::checkFailed);
	QSignalSpy started(&bridge, &Qdc::DropBridge::checkStarted);

	bridge.recheck();

	QVERIFY2(failed.wait(5000), "asking with no server named reported nothing at all");

	const QString reason = failed.takeFirst().at(0).toString();
	QVERIFY2(!reason.isEmpty(), "the refusal carried no sentence to show");

	QCOMPARE(started.count(), 0);
}

/** The stored mode, as the core would read it. */
QString storedMode(Qdc::ConfigBridge* config)
{
	return config->getString(Qdc::ConfigStore::Application,
	                         QStringLiteral("Network"), QStringLiteral("Mode"));
}

/** Pick 'token' from the list as somebody would: activated, not merely set. */
void chooseMode(Qdc::SettingsView& view, const QString& token)
{
	const Qdc::NetworkMode mode = token == QLatin1String("automatic") ? Qdc::NetworkMode::Automatic
		: token == QLatin1String("passive") ? Qdc::NetworkMode::Passive
		: token == QLatin1String("tor") ? Qdc::NetworkMode::Tor
		: Qdc::NetworkMode::Advanced;

	Qdc::ChoiceCards* cards = view.findChild<Qdc::ChoiceCards*>(QStringLiteral("connectionMode"));
	QVERIFY(cards);
	Qdc::ChoiceCard* card = cards->card(static_cast<int>(mode));
	QVERIFY(card);
	QTest::mouseClick(card, Qt::LeftButton);
	QVERIFY(card->isChecked());
}

/** Bring a page to the front, so that hidden means hidden by the page and not by the stack. */
void openPage(Qdc::SettingsView& view, const QString& name)
{
	QListWidget* pages = view.findChild<QListWidget*>(QStringLiteral("settingsPages"));
	QVERIFY(pages);
	for (int i = 0; i < pages->count(); i++)
		if (pages->item(i)->text() == name) pages->setCurrentRow(i);
	QCOMPARE(pages->currentItem()->text(), name);
}

/* A view built on the stack is never shown, so ask whether anything between widget and view is hidden. */
bool shown(Qdc::SettingsView& view, const QWidget* widget)
{
	return widget && widget->isVisibleTo(&view);
}

QString visibleText(Qdc::SettingsView& view)
{
	QStringList said;
	for (const QLabel* label : view.findChildren<QLabel*>())
		if (label->isVisibleTo(&view)) said.append(label->text());
	return said.join(QLatin1Char('\n'));
}

QToolButton* moreSettings(Qdc::SettingsView& view, const QWidget* inside)
{
	for (QToolButton* button : view.findChildren<QToolButton*>())
		if (button->text() == QStringLiteral("More settings") && inside->isAncestorOf(button)) return button;
	return nullptr;
}

void TestSettings::eachConnectionModeAppliesWhenChosen()
{
	for (const QString& token : {QStringLiteral("automatic"), QStringLiteral("advanced"), QStringLiteral("passive"),
	                             QStringLiteral("tor")})
	{
		Qdc::Shares shares(m_thread);
		settle();
		{
			Qdc::SettingsView view(m_config, &shares);
			chooseMode(view, token);
			QTRY_COMPARE(storedMode(m_config), token);
		}

		settle();
		Qdc::SettingsView reopened(m_config, &shares);
		Qdc::ChoiceCards* cards = reopened.findChild<Qdc::ChoiceCards*>(QStringLiteral("connectionMode"));
		QTRY_VERIFY(cards->currentValue() >= 0);
		QTRY_COMPARE(cards->card(cards->currentValue())->text().toLower(), token);
	}
}

/* Picking automatic says "don't ask me", so nothing may depend on what the hidden switches held. */
void TestSettings::automaticDecidesTheSettingsUnderIt()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), true);
	m_config->setString(ConfigStore::Application, group, QStringLiteral("Reachability server"), QString());

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	chooseMode(view, QStringLiteral("automatic"));
	QTRY_VERIFY2(m_config->getBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false),
	             "automatic did not ask the gateway to forward the port");
	QTRY_VERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("Active mode"), false));
	QTRY_VERIFY2(!m_config->getBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), true),
	             "automatic forced a claim it is supposed to establish");
	QTRY_VERIFY2(!m_config->getString(ConfigStore::Application, group, QStringLiteral("Reachability server")).isEmpty(),
	             "automatic left nobody to ask");
}

void TestSettings::passiveTurnsOffWhatItCannotUse()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), true);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), true);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	/* Each waited for: the core writes the keys one at a time. */
	chooseMode(view, QStringLiteral("passive"));
	QTRY_VERIFY(!m_config->getBool(ConfigStore::Application, group, QStringLiteral("Active mode"), true));
	QTRY_VERIFY(!m_config->getBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), true));
	QTRY_VERIFY(!m_config->getBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), true));
}

/* The port is handed to every peer; a mode that does not show it must not move it. */
void TestSettings::aModeThatHidesThePortDoesNotRewriteIt()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setNumber(ConfigStore::Application, group, QStringLiteral("Port"), 1409);
	m_config->setString(ConfigStore::Application, group, QStringLiteral("Bind"), QStringLiteral("10.0.0.5"));

	Qdc::Shares shares(m_thread);
	settle();
	{
		Qdc::SettingsView view(m_config, &shares);
		chooseMode(view, QStringLiteral("automatic"));
		QTRY_COMPARE(storedMode(m_config), QStringLiteral("automatic"));
		chooseMode(view, QStringLiteral("advanced"));
		QTRY_COMPARE(storedMode(m_config), QStringLiteral("advanced"));
	}

	QCOMPARE(m_config->getNumber(ConfigStore::Application, group, QStringLiteral("Port")), 1409);
	QCOMPARE(m_config->getString(ConfigStore::Application, group, QStringLiteral("Bind")), QStringLiteral("10.0.0.5"));
	m_config->setString(ConfigStore::Application, group, QStringLiteral("Bind"), QStringLiteral("127.0.0.1"));
}

/* However the hint under them wraps, at any width, the cards keep the height their words need. */
void TestSettings::theModeCardsAreNeverCutShort()
{
	using Qdc::ConfigStore;
	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Connection"));
	view.show();
	QVERIFY(QTest::qWaitForWindowExposed(&view));

	Qdc::ChoiceCards* cards = view.findChild<Qdc::ChoiceCards*>(QStringLiteral("connectionMode"));
	QCheckBox* builtIn = view.findChild<QCheckBox*>(QStringLiteral("connectionBuiltInTor"));
	QVERIFY(cards && builtIn);

	for (const int width : {1280, 1100, 820, 700, 600})
	{
		view.resize(width, 800);
		for (const char* mode : {"advanced", "tor", "passive", "automatic", "tor"})
		{
			chooseMode(view, QString::fromLatin1(mode));
			for (const bool own : {true, false})
			{
				if (QLatin1String(mode) == QLatin1String("tor")) builtIn->setChecked(own);
				for (int n = 0; n < 3; n++) QCoreApplication::processEvents();
				for (const Qdc::ChoiceCard* card : cards->cards())
					QVERIFY2(card->height() >= card->heightForWidth(card->width()),
						qPrintable(QStringLiteral("%1 at %2 wide in %3: %4 high, its words need %5")
							.arg(card->text()).arg(width).arg(QLatin1String(mode))
							.arg(card->height()).arg(card->heightForWidth(card->width()))));
			}
		}
	}
	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));
	settle();
}

/* Nothing is written until the end, and the core is let go only after the rest. */
void TestSettings::theSetupWritesWhatWasChosenAndThenLetsGo()
{
	/* A new installation's: automatic, which is no choice of anybody's. */
	m_config->setString(Qdc::ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));
	m_config->write(Qdc::Settings::SetupDone, false);
	m_config->write(Qdc::Settings::Nickname, QStringLiteral("before"));
	settle();

	Qdc::SetupView setup(m_config);
	QSignalSpy finished(&setup, &Qdc::SetupView::finished);
	QPushButton* next = setup.findChild<QPushButton*>(QStringLiteral("setupNext"));
	Qdc::ChoiceCards* modes = setup.findChild<Qdc::ChoiceCards*>(QStringLiteral("setupMode"));
	QCheckBox* updates = setup.findChild<QCheckBox*>(QStringLiteral("setupUpdates"));
	QLineEdit* nickname = setup.findChild<QLineEdit*>(QStringLiteral("setupNickname"));
	QVERIFY(next && modes && updates && nickname);

	QCOMPARE(nickname->text(), QStringLiteral("before"));
	QVERIFY2(!next->isEnabled(), "went on with no way to connect chosen");
	QTest::mouseClick(modes->card(static_cast<int>(Qdc::NetworkMode::Tor)), Qt::LeftButton);
	QVERIFY(next->isEnabled());
	next->click();
	QCOMPARE(setup.step(), 1);
	updates->setChecked(false);
	next->click();
	QCOMPARE(setup.step(), 2);

	nickname->setText(QStringLiteral("two words"));
	QVERIFY2(!next->isEnabled(), "finished with a nickname hubs turn away");
	QVERIFY2(!m_config->read(Qdc::Settings::SetupDone), "was let go before the end");
	nickname->setText(QStringLiteral("chosen"));
	next->click();
	QCOMPARE(finished.count(), 1);
	settle();

	QCOMPARE(m_config->read(Qdc::Settings::Nickname), QStringLiteral("chosen"));
	QVERIFY(!m_config->read(Qdc::Settings::UpdatesEnabled));
	QCOMPARE(m_config->read(Qdc::Settings::ConnectionMode), QStringLiteral("tor"));
	QVERIFY(m_config->read(Qdc::Settings::SetupDone));

	m_config->write(Qdc::Settings::UpdatesEnabled, true);
	m_config->setString(Qdc::ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));
	settle();
}

/* The setup's cards show all their words too, at any width. */
void TestSettings::theSetupsCardsAreNeverCutShort()
{
	m_config->setString(Qdc::ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));
	m_config->write(Qdc::Settings::SetupDone, false);
	settle();

	/* As the window has it: styled, and put into a stack already showing. */
	Qdc::applyTheme(Qdc::defaultTheme());
	QStackedWidget window;
	window.addWidget(new QWidget);
	window.resize(1280, 800);
	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));
	Qdc::SetupView* setup = new Qdc::SetupView(m_config);
	window.addWidget(setup);
	window.setCurrentWidget(setup);
	Qdc::ChoiceCards* modes = setup->findChild<Qdc::ChoiceCards*>(QStringLiteral("setupMode"));
	QVERIFY(modes);
	for (const int width : {1280, 900, 640, 480})
	{
		window.resize(width, 800);
		for (Qdc::ChoiceCard* chosen : modes->cards())
		{
			/* Choosing one changes the words under them, and the room left. */
			QTest::mouseClick(chosen, Qt::LeftButton);
			for (int n = 0; n < 3; n++) QCoreApplication::processEvents();
			for (const Qdc::ChoiceCard* card : modes->cards())
				QVERIFY2(card->height() >= card->heightForWidth(card->width()),
					qPrintable(QStringLiteral("%1 at %2 wide, %3 chosen: %4 high, its words need %5")
						.arg(card->text()).arg(width).arg(chosen->text()).arg(card->height())
						.arg(card->heightForWidth(card->width()))));
		}
	}
	qApp->setStyleSheet(QString());
	m_config->write(Qdc::Settings::SetupDone, true);
	settle();
}

/* Asked once like any other, an installation set up by hand finds that on offer and chosen, and kept. */
void TestSettings::anOlderInstallationKeepsTheWayItConnects()
{
	using Qdc::ConfigStore;
	const auto walk = [this](const QString& nick) {
		Qdc::SetupView setup(m_config);
		QPushButton* next = setup.findChild<QPushButton*>(QStringLiteral("setupNext"));
		Qdc::ChoiceCards* modes = setup.findChild<Qdc::ChoiceCards*>(QStringLiteral("setupMode"));
		QLineEdit* nickname = setup.findChild<QLineEdit*>(QStringLiteral("setupNickname"));
		if (!next || !modes || !nickname) return -2;
		const int chosen = modes->currentValue();
		if (!next->isEnabled()) return -3;
		next->click();
		next->click();
		nickname->setText(nick);
		next->click();
		settle();
		return chosen;
	};

	m_config->write(Qdc::Settings::SetupDone, false);
	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->write(Qdc::Settings::UseUpnp, true);
	m_config->write(Qdc::Settings::Port, 4242);
	settle();
	QCOMPARE(walk(QStringLiteral("older")), static_cast<int>(Qdc::NetworkMode::Advanced));
	QCOMPARE(m_config->read(Qdc::Settings::ConnectionMode), QStringLiteral("advanced"));
	QVERIFY2(m_config->read(Qdc::Settings::UseUpnp), "the forwarding set up by hand was undone");
	QCOMPARE(m_config->read(Qdc::Settings::Port), 4242);
	QVERIFY(m_config->read(Qdc::Settings::SetupDone));

	/* Tor through a Tor of its own choosing stays so, whatever QuickDC carries. */
	m_config->write(Qdc::Settings::SetupDone, false);
	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("tor"));
	m_config->write(Qdc::Settings::BuiltInTor, false);
	settle();
	QCOMPARE(walk(QStringLiteral("older")), static_cast<int>(Qdc::NetworkMode::Tor));
	QVERIFY2(!m_config->read(Qdc::Settings::BuiltInTor), "a Tor set up by hand was swapped for QuickDC's own");

	m_config->write(Qdc::Settings::BuiltInTor, true);
	m_config->write(Qdc::Settings::UseUpnp, false);
	m_config->remove(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Port"));
	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));
	settle();
}

void TestSettings::aNicknameHubsTurnAwayIsRefused()
{
	for (const char* fine : {"alice", "Bob_42", "ÆØÅ", "[tag]nick"})
		QVERIFY2(Qdc::SetupView::nicknameProblem(QString::fromUtf8(fine)).isEmpty(), fine);
	for (const char* refused : {"", "  ", "two words", "dollar$", "pipe|", "<angle>", "tab\there"})
		QVERIFY2(!Qdc::SetupView::nicknameProblem(QString::fromUtf8(refused)).isEmpty(), refused);
}

void TestSettings::aModeShowsOnlyThePlumbingItIsAbout()
{
	using Qdc::ConfigStore;

	m_config->setString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"), QStringLiteral("automatic"));

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Connection"));

	const QSpinBox* port = view.findChild<QSpinBox*>(QStringLiteral("connectionPort"));
	const QLabel* inUse = view.findChild<QLabel*>(QStringLiteral("connectionPortInUse"));
	const QCheckBox* upnp = view.findChild<QCheckBox*>(QStringLiteral("connectionUpnp"));
	const QCheckBox* forced = view.findChild<QCheckBox*>(QStringLiteral("connectionForceActive"));
	QVERIFY(port && inUse && upnp && forced);

	QVERIFY2(!shown(view, port), "automatic showed the port it chooses itself");
	QVERIFY2(shown(view, inUse), "automatic did not say which port it is using");
	QVERIFY2(!shown(view, upnp), "automatic showed the forwarding switch it decides");
	QVERIFY2(!shown(view, forced), "automatic showed a claim it never forces");
	QVERIFY2(!visibleText(view).contains(QStringLiteral("Bind to")), "a hidden field left its label standing");

	chooseMode(view, QStringLiteral("advanced"));
	QVERIFY2(shown(view, port), "advanced did not show the port");
	QVERIFY2(!shown(view, inUse), "advanced said the port twice");
	QVERIFY2(shown(view, upnp), "advanced did not show the forwarding switch");
	QVERIFY2(!shown(view, forced), "the forced claim was not under More settings");

	const QWidget* connectionPage = port;
	while (connectionPage && !qobject_cast<const QScrollArea*>(connectionPage)) connectionPage = connectionPage->parentWidget();
	QToolButton* more = moreSettings(view, connectionPage);
	QVERIFY(more && shown(view, more));
	more->setChecked(true);
	QVERIFY2(shown(view, forced), "More settings did not show the forced claim");

	chooseMode(view, QStringLiteral("passive"));
	QVERIFY2(!shown(view, port), "passive showed a port nothing connects to");
	QVERIFY2(!shown(view, upnp), "passive showed a switch that forwards nothing");
	QVERIFY2(!shown(view, forced), "passive showed a claim it cannot honour");

	const QLabel* tcp = view.findChild<QLabel*>(QStringLiteral("reachabilityTcp4"));
	const QLabel* address = view.findChild<QLabel*>(QStringLiteral("reachabilityAddress4"));
	QVERIFY(tcp && address);
	QVERIFY2(!shown(view, tcp), "passive asked whether an unoffered port was reached");
	QVERIFY2(shown(view, address), "passive hid the address as well as the ports");

	const QLineEdit* tor = view.findChild<QLineEdit*>(QStringLiteral("connectionTorProxy"));
	const QLineEdit* web = view.findChild<QLineEdit*>(QStringLiteral("connectionWebProxy"));
	QVERIFY(tor && web);
	QVERIFY2(!shown(view, tor), "passive showed where Tor is");
	QVERIFY2(shown(view, web), "passive hid the web proxy");

	QCheckBox* ownTor = view.findChild<QCheckBox*>(QStringLiteral("connectionBuiltInTor"));
	const QLabel* torStatus = view.findChild<QLabel*>(QStringLiteral("connectionTorStatus"));
	QVERIFY(ownTor && torStatus);
	QVERIFY2(!shown(view, ownTor), "passive offered a Tor of its own");

	chooseMode(view, QStringLiteral("tor"));
	QVERIFY2(shown(view, ownTor) && ownTor->isChecked(), "Tor mode did not offer QuickDC's own Tor first");
	QVERIFY2(shown(view, torStatus), "Tor mode did not say how its own Tor is doing");
	QVERIFY2(!shown(view, tor), "Tor mode asked where a Tor is while running its own");

	ownTor->click();
	settle();
	QVERIFY2(shown(view, tor), "Tor mode did not ask where the Tor it is to use is");
	QVERIFY2(!shown(view, torStatus), "Tor mode reported on a Tor it does not run");
	QVERIFY2(!m_config->getBool(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Built-in Tor"), true),
	         "turning off QuickDC's own Tor was not kept");
	ownTor->click();
	settle();

	QVERIFY2(!shown(view, web), "Tor mode showed a web proxy it does not use");
	QVERIFY2(!shown(view, address), "Tor mode showed a check it never makes");
	QVERIFY2(!shown(view, port) && !shown(view, upnp), "Tor mode showed a port nothing connects to");

	m_config->remove(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Mode"));
}

void TestSettings::theSwitchesUnderAdvancedApplyWhenTicked()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	settle();

	view.findChild<QCheckBox*>(QStringLiteral("connectionUpnp"))->setChecked(true);
	QTRY_VERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false));

	view.findChild<QCheckBox*>(QStringLiteral("connectionForceActive"))->setChecked(true);
	QTRY_VERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false));
	QVERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false));

	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false);
}

/*
 * A reload before the core has answered a tick would show what it said before the tick,
 * and the next tick would send that back. Seen on a loaded Windows runner as UPnP
 * turned off again by ticking the switch under it.
 */
void TestSettings::aTickOnItsWayIsNotUndoneByAReload()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	settle();

	Qdc::Testing::post(m_thread, [] { QThread::msleep(300); });
	view.findChild<QCheckBox*>(QStringLiteral("connectionUpnp"))->setChecked(true);
	view.load();
	QVERIFY(view.findChild<QCheckBox*>(QStringLiteral("connectionUpnp"))->isChecked());
	view.findChild<QCheckBox*>(QStringLiteral("connectionForceActive"))->setChecked(true);

	QTRY_VERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false));
	QVERIFY(m_config->getBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false));

	m_config->setBool(ConfigStore::Application, group, QStringLiteral("UseUPnP"), false);
	m_config->setBool(ConfigStore::Application, group, QStringLiteral("Force active mode"), false);
}

/* A mode that hides the switches says, briefly, what it does in their place; and only its own. */
void TestSettings::eachModeSaysInAWordWhatItDoesInstead()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Connection"));

	chooseMode(view, QStringLiteral("automatic"));
	QTRY_VERIFY(visibleText(view).contains(QStringLiteral("checks it with drop.quickdc.org")));
	const QString automatic = visibleText(view);
	QVERIFY(automatic.contains(QStringLiteral("asks the router to forward it")));
	QVERIFY(!automatic.contains(QStringLiteral("passive users")));

	chooseMode(view, QStringLiteral("passive"));
	const QString passive = visibleText(view);
	QVERIFY(passive.contains(QStringLiteral("Peers cannot connect to you")));
	QVERIFY(passive.contains(QStringLiteral("transfers with other passive users do not work")));
	QVERIFY(!passive.contains(QStringLiteral("asks the router")));
}

void TestSettings::thePageSaysWhichPortIsInUse()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");

	m_config->setString(ConfigStore::Application, group, QStringLiteral("Mode"), QStringLiteral("advanced"));
	m_config->setString(ConfigStore::Application, group, QStringLiteral("Bind"), QStringLiteral("127.0.0.1"));
	m_config->setString(ConfigStore::Application, group, QStringLiteral("Bind6"), QString());
	m_config->setNumber(ConfigStore::Application, group, QStringLiteral("Port"), 41711);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	const QLabel* status = view.findChild<QLabel*>(QStringLiteral("connectionPortStatus"));
	QVERIFY(status);

	settle();
	const Qdc::PeerPort port = m_config->peerPort();
	const QString expected = !port.bound ? QStringLiteral("Not listening")
		: port.bound == port.configured ? QStringLiteral("Listening")
		: QStringLiteral("%1 is in use, listening on %2").arg(port.configured).arg(port.bound);
	QTRY_COMPARE(status->text(), expected);
}

void TestSettings::noModeOffersAFieldForTheReachabilityServer()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Connection"));

	for (const QString& token : {QStringLiteral("automatic"), QStringLiteral("advanced"), QStringLiteral("passive")})
	{
		chooseMode(view, token);
		QVERIFY2(!visibleText(view).contains(QStringLiteral("Reachability server")),
		         qPrintable(QStringLiteral("a server field is offered in ") + token));
	}
}

/* The only way to measure against a server of one's own; choosing a mode must not replace it. */
void TestSettings::aServerNamedByHandSurvivesChoosingAMode()
{
	using Qdc::ConfigStore;
	const QString group = QStringLiteral("Network");
	const QString key = QStringLiteral("Reachability server");

	m_config->setString(ConfigStore::Application, group, key, QStringLiteral("drop.example.org"));

	for (const QString& token : {QStringLiteral("automatic"), QStringLiteral("advanced"), QStringLiteral("passive")})
	{
		Qdc::Shares shares(m_thread);
		settle();
		Qdc::SettingsView view(m_config, &shares);
		chooseMode(view, token);
		QTRY_COMPARE(storedMode(m_config), token);
		QCOMPARE(m_config->getString(ConfigStore::Application, group, key), QStringLiteral("drop.example.org"));
	}

	m_config->setString(ConfigStore::Application, group, key, QString());
	{
		Qdc::Shares shares(m_thread);
		settle();
		Qdc::SettingsView view(m_config, &shares);
		chooseMode(view, QStringLiteral("automatic"));
		QTRY_COMPARE(m_config->getString(ConfigStore::Application, group, key), QStringLiteral("drop.quickdc.org"));
	}
}

/* The cost of these is paid out of sight, so the switch itself says it. */
void TestSettings::theCostlySwitchesSayWhatTheyCost()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	QVERIFY(view.findChild<QCheckBox*>(QStringLiteral("connectionForceActive"))->toolTip()
		.contains(QStringLiteral("peers fail to reach you")));
	QVERIFY(view.findChild<QCheckBox*>(QStringLiteral("connectionUpnp"))->toolTip()
		.contains(QStringLiteral("local network")));
}

/* Said on the page, in a line: what reading a post, fetching a picture and running a hub give away. */
void TestSettings::thePagesThatDiscloseSaySoInOneLine()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	openPage(view, QStringLiteral("Chat and boards"));
	QVERIFY(visibleText(view).contains(QStringLiteral("can tell others you have read it")));

	openPage(view, QStringLiteral("Chat and boards"));
	QVERIFY(visibleText(view).contains(QStringLiteral("tells its sender you are online")));

	openPage(view, QStringLiteral("Local hub"));
	const QString hub = visibleText(view);
	QVERIFY(hub.contains(QStringLiteral("can join")));
	QVERIFY(hub.contains(QStringLiteral("there is no password")));
}

/* Every scheme is offered as a picture of itself; clicking one keeps it and puts it in force at once. */
void TestSettings::aThemeIsChosenFromItsPreview()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Appearance"));

	const QList<Qdc::ThemeSwatch*> swatches = view.findChildren<Qdc::ThemeSwatch*>();
	QStringList offered;
	for (const Qdc::ThemeSwatch* swatch : swatches) offered << swatch->scheme().name;
	for (const QString& name : {QStringLiteral("Indigo"), QStringLiteral("Dark"), QStringLiteral("Dusk"),
	                            QStringLiteral("Ember"), QStringLiteral("Forest"), QStringLiteral("Graphite"),
	                            QStringLiteral("Lagoon")})
		QVERIFY2(offered.contains(name), qPrintable(name));

	/* Nothing stored is the choice that follows the desktop, offered first. */
	QCOMPARE(swatches.constFirst()->scheme().name, Qdc::AUTOMATIC_THEME);
	QVERIFY(swatches.constFirst()->isChecked());

	Qdc::ThemeSwatch* forest = nullptr;
	for (Qdc::ThemeSwatch* swatch : swatches)
		if (swatch->scheme().name == QStringLiteral("Forest")) forest = swatch;
	QVERIFY(forest && !forest->isChecked());

	QTest::mouseClick(forest, Qt::LeftButton);
	QVERIFY(forest->isChecked());
	QCOMPARE(Qdc::theme().name, QStringLiteral("Forest"));
	QCOMPARE(m_config->read(Qdc::Settings::ThemeName), QStringLiteral("Forest"));

	/* The reload a write sets off leaves the same swatch in place and still chosen. */
	QTest::qWait(50);
	QCOMPARE(view.findChildren<Qdc::ThemeSwatch*>().size(), swatches.size());
	QVERIFY(forest->isChecked());

	/* And back: following the desktop, which offscreen is never dark. */
	QTest::mouseClick(swatches.constFirst(), Qt::LeftButton);
	QCOMPARE(m_config->read(Qdc::Settings::ThemeName), Qdc::AUTOMATIC_THEME);
	QCOMPARE(Qdc::theme().name, Qdc::desktopIsDark() ? QStringLiteral("Dark") : Qdc::defaultTheme().name);

	m_config->write(Qdc::Settings::ThemeName, QString());
	Qdc::applyTheme(Qdc::defaultTheme());
}

/* The Notifications page keeps what is ticked, and its button asks for a notification to be shown. */
void TestSettings::notificationsAreKeptAndCanBeTried()
{
	namespace S = Qdc::Settings;
	Qdc::Shares shares(m_thread);
	settle();
	const bool posts = m_config->read(S::NotifyBoardPost);
	m_config->write(S::NotifyBoardPost, false);

	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Notifications"));

	QCheckBox* box = view.findChild<QCheckBox*>(QStringLiteral("notifyBoardPost"));
	QVERIFY(box);
	QTRY_VERIFY(!box->isChecked());
	QTest::mouseClick(box, Qt::LeftButton);
	QVERIFY(m_config->read(S::NotifyBoardPost));

	QSignalSpy tried(&view, &Qdc::SettingsView::testNotificationRequested);
	QTest::mouseClick(view.findChild<QPushButton*>(QStringLiteral("notifyTest")), Qt::LeftButton);
	QCOMPARE(tried.size(), 1);

	m_config->write(S::NotifyBoardPost, posts);
}

/* In is open, blocked or unchecked as the last verdict says, and refused outright when passive; out is never in doubt. */
void TestSettings::theDiagramDrawsWhatWasMeasured()
{
	using Inbound = Qdc::ConnectionDiagram::Inbound;
	Qdc::ConnectionDiagram diagram;
	diagram.setMode(Qdc::NetworkMode::Automatic, true);
	diagram.setPort(4000);
	QCOMPARE(diagram.inbound(), Inbound::Unchecked);

	diagram.setChecking(true);
	QCOMPARE(diagram.inbound(), Inbound::Checking);

	Qdc::ReachabilityVerdict lookup;
	lookup.ran = true;
	lookup.addressOnly = true;
	diagram.setVerdict(lookup);
	QCOMPARE(diagram.inbound(), Inbound::Unchecked);

	Qdc::ReachabilityVerdict v4;
	v4.ran = true;
	v4.tcpReached = Qdc::ReachabilityReach::Blocked;
	diagram.setVerdict(v4);
	QCOMPARE(diagram.inbound(), Inbound::Blocked);
	QVERIFY(diagram.summary().contains(QStringLiteral("4000")));

	Qdc::ReachabilityVerdict v6 = v4;
	v6.ipv6 = true;
	v6.tcpReached = Qdc::ReachabilityReach::Reached;
	diagram.setVerdict(v6);
	QCOMPARE(diagram.inbound(), Inbound::Open);

	diagram.setMode(Qdc::NetworkMode::Passive, false);
	QCOMPARE(diagram.inbound(), Inbound::Refused);
}

void TestSettings::updatesCanBeCheckedForAndSayWhereTheyStand()
{
	Qdc::Shares shares(m_thread);
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Updates"));

	QPushButton* check = view.findChild<QPushButton*>(QStringLiteral("checkForUpdates"));
	QLabel* state = view.findChild<QLabel*>(QStringLiteral("updateState"));
	QVERIFY(check);
	QVERIFY(state);

	/* Nothing to check with: the button cannot do anything. */
	QVERIFY(!check->isEnabled());

	/* This build has no channel, or updates are off; either way the core says it cannot. */
	Qdc::UpdateBridge updates(m_thread);
	view.setUpdates(&updates);
	QVERIFY(check->isEnabled());
	QTest::mouseClick(check, Qt::LeftButton);
	QTRY_COMPARE(updates.state(), Qdc::UpdateBridge::State::Failed);
	QVERIFY2(state->text().startsWith(QStringLiteral("Could not check")), qPrintable(state->text()));
	QVERIFY(check->isEnabled());

	/* The reason is for whoever is sitting here; what a report may carry is the kind alone. */
	QSignalSpy failed(&updates, &Qdc::UpdateBridge::failed);
	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateFailed{
		QuickDC::Api::Events::UpdateFailed::Why::Storage, "could not be written to /home/me/.quickdc/updates"}));
	QCOMPARE(failed.size(), 1);
	QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Storage"));

	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateCurrent{"1.0.0", "1.0.0"}));
	QCOMPARE(state->text(), QStringLiteral("Up to date."));

	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateAvailable{"9.9.9"}));
	QVERIFY(!check->isEnabled());
	QVERIFY(state->text().contains(QStringLiteral("9.9.9")));

	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateReady{"9.9.9", "/nowhere"}));
	QVERIFY(state->text().contains(QStringLiteral("is ready")));

	/* A later scheduled check does not take the ready one away. */
	updates.onCoreEvent(QuickDC::Api::Event(QuickDC::Api::Events::UpdateCurrent{"1.0.0", "1.0.0"}));
	QCOMPARE(updates.state(), Qdc::UpdateBridge::State::Ready);
	QCOMPARE(updates.readyVersion(), QStringLiteral("9.9.9"));
	QCOMPARE(view.findChild<Qdc::UpdatePicture*>()->summary(), QStringLiteral("Ready to restart"));
}

/* Off until ticked; the core reads bytes a second for all transfers in a direction, 0 for none. */
void TestSettings::transferSpeedsAreLimitedInBytesASecond()
{
	using Qdc::ConfigStore;
	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Upload limit"), 0);
	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Download limit"), 0);

	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Transfers and sharing"));

	QCheckBox* limitUploads = view.findChild<QCheckBox*>(QStringLiteral("transfersLimitUploads"));
	QSpinBox* uploadRate = view.findChild<QSpinBox*>(QStringLiteral("transfersUploadLimit"));
	Qdc::SpeedDial* uploadDial = view.findChild<Qdc::SpeedDial*>(QStringLiteral("uploadDial"));
	QVERIFY(limitUploads && uploadRate && uploadDial);
	QVERIFY(!limitUploads->isChecked());
	QVERIFY(!uploadRate->isEnabled());
	QCOMPARE(uploadDial->limit(), quint64(0));

	limitUploads->setChecked(true);
	settle();
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Upload limit")),
	         uploadRate->value() * 1024);

	uploadRate->setValue(256);
	settle();
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Upload limit")), 256 * 1024);
	QCOMPARE(uploadDial->limit(), quint64(256 * 1024));
	QVERIFY(uploadDial->summary().contains(QStringLiteral("no faster than")));

	limitUploads->setChecked(false);
	settle();
	QCOMPARE(m_config->getNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Upload limit")), 0);
	QCOMPARE(uploadDial->summary(), QStringLiteral("Uploads are not limited."));

	/* Set from elsewhere, it shows here. */
	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Download limit"), 512 * 1024);
	QCheckBox* limitDownloads = view.findChild<QCheckBox*>(QStringLiteral("transfersLimitDownloads"));
	QTRY_VERIFY(limitDownloads->isChecked());
	QCOMPARE(view.findChild<QSpinBox*>(QStringLiteral("transfersDownloadLimit"))->value(), 512);
	QCOMPARE(view.findChild<Qdc::SpeedDial*>(QStringLiteral("downloadDial"))->limit(), quint64(512 * 1024));

	m_config->setNumber(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Download limit"), 0);
	settle();

	/* With somewhere to read them from, the dials say how fast things move now: nothing, here. */
	QVERIFY(!uploadDial->current());
	Qdc::TransferBridge transfers(m_thread);
	view.setTransfers(&transfers);
	QTRY_VERIFY(uploadDial->current().has_value());
	QCOMPARE(*uploadDial->current(), quint64(0));
	QCOMPARE(view.findChild<Qdc::SpeedDial*>(QStringLiteral("downloadDial"))->current().value_or(1), quint64(0));
}

/* Each picture is drawn from the fields beside it, as they are typed and ticked. */
void TestSettings::thePicturesFollowWhatThePageSays()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);

	openPage(view, QStringLiteral("Identity"));
	QLineEdit* nickname = view.findChild<QLineEdit*>(QStringLiteral("identityNickname"));
	nickname->setText(QStringLiteral("periwinkle"));
	QVERIFY(view.findChild<Qdc::ProfilePreview*>()->summary().contains(QStringLiteral("periwinkle")));

	openPage(view, QStringLiteral("Local hub"));
	QCheckBox* hub = view.findChild<QCheckBox*>(QStringLiteral("localHubEnabled"));
	Qdc::HubPicture* hubPicture = view.findChild<Qdc::HubPicture*>();
	QCOMPARE(hubPicture->summary().contains(QStringLiteral("is running")), hub->isChecked());

	openPage(view, QStringLiteral("Transfers and sharing"));
	QSpinBox* uploadSlots = view.findChild<QSpinBox*>(QStringLiteral("transfersSlots"));
	uploadSlots->setValue(7);
	QCOMPARE(view.findChild<Qdc::SeatsPicture*>(QStringLiteral("uploadSeats"))->count(), 7);

	openPage(view, QStringLiteral("Chat and boards"));
	QCheckBox* fetch = view.findChild<QCheckBox*>(QStringLiteral("chatFetch"));
	Qdc::ChatPicturePreview* picture = view.findChild<Qdc::ChatPicturePreview*>();
	fetch->setChecked(false);
	QVERIFY(picture->summary().contains(QStringLiteral("waits for you")));
	fetch->setChecked(true);
	QVERIFY(picture->summary().contains(QStringLiteral("shows as it arrives")));

	openPage(view, QStringLiteral("Notifications"));
	QCheckBox* desktop = view.findChild<QCheckBox*>(QStringLiteral("notifyDesktop"));
	Qdc::NotificationPreview* toast = view.findChild<Qdc::NotificationPreview*>();
	desktop->setChecked(true);
	QVERIFY(toast->summary().contains(QStringLiteral("a notification")));
	desktop->setChecked(false);
	QVERIFY(!toast->summary().contains(QStringLiteral("a notification")));
	desktop->setChecked(true);
	settle();
}

/*
 * Listing the hub is offered only with the hub on, and is off until ticked; ticked
 * with no address to give, the page says why nothing is listed. The test core's
 * list server is a closed port of this machine, so nothing can leave it.
 */
void TestSettings::aHubIsListedOnlyWhenAskedAndSaysWhyNot()
{
	Qdc::Shares shares(m_thread);
	m_config->write(Qdc::Settings::HubListServer, QStringLiteral("http://127.0.0.1:1/register"));
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Local hub"));

	QCheckBox* hub = view.findChild<QCheckBox*>(QStringLiteral("localHubEnabled"));
	QCheckBox* listed = view.findChild<QCheckBox*>(QStringLiteral("localHubListed"));
	QLineEdit* address = view.findChild<QLineEdit*>(QStringLiteral("localHubPublicAddress"));
	QLabel* status = view.findChild<QLabel*>(QStringLiteral("localHubListingStatus"));
	QVERIFY(hub && listed && address && status);

	QVERIFY(!hub->isChecked());
	QVERIFY(!listed->isChecked());
	QVERIFY(!listed->isEnabled());
	QVERIFY(!address->isEnabled());

	hub->setChecked(true);
	QVERIFY(listed->isEnabled());
	QVERIFY(!address->isEnabled());
	listed->setChecked(true);
	QVERIFY(address->isEnabled());

	QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith(QStringLiteral("Not listed yet:")), 10000);

	listed->setChecked(false);
	hub->setChecked(false);
	QTRY_VERIFY_WITH_TIMEOUT(status->text().isEmpty(), 10000);
	settle();
}

/*
 * A board is a [Local hub board NAME] group: added from a title, its name made of it,
 * changed without its name changing, and removed by taking every key out of it.
 */
void TestSettings::theLocalHubsBoardsAreAddedChangedAndRemoved()
{
	Qdc::Shares shares(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	openPage(view, QStringLiteral("Local hub"));

	QListWidget* list = view.findChild<QListWidget*>(QStringLiteral("localHubBoards"));
	QPushButton* add = view.findChild<QPushButton*>(QStringLiteral("localHubBoardAdd"));
	QPushButton* edit = view.findChild<QPushButton*>(QStringLiteral("localHubBoardEdit"));
	QPushButton* remove = view.findChild<QPushButton*>(QStringLiteral("localHubBoardRemove"));
	QCheckBox* hub = view.findChild<QCheckBox*>(QStringLiteral("localHubEnabled"));
	QVERIFY(list && add && edit && remove && hub);
	QCOMPARE(list->count(), 0);
	QVERIFY(!list->isEnabled());
	hub->setChecked(true);
	QVERIFY(add->isEnabled());
	QVERIFY(!edit->isEnabled());

	const QString group = QStringLiteral("Local hub board site-news");
	const auto inDialog = [](std::function<void(QDialog*)> act) {
		QTimer::singleShot(0, [act] {
			QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			act(dialog);
		});
	};

	inDialog([](QDialog* dialog) {
		QLineEdit* title = dialog->findChild<QLineEdit*>(QStringLiteral("boardTitle"));
		QLineEdit* name = dialog->findChild<QLineEdit*>(QStringLiteral("boardName"));
		QTest::keyClicks(title, QStringLiteral("Site news!"));
		QCOMPARE(name->text(), QStringLiteral("site-news"));
		QComboBox* posting = dialog->findChild<QComboBox*>(QStringLiteral("boardPosting"));
		posting->setCurrentIndex(1);
		dialog->accept();
	});
	add->click();

	QCOMPARE(m_config->getString(Qdc::ConfigStore::Application, group, QStringLiteral("Title")), QStringLiteral("Site news!"));
	QCOMPARE(m_config->getNumber(Qdc::ConfigStore::Application, group, QStringLiteral("User permissions")), 13);
	QCOMPARE(m_config->getNumber(Qdc::ConfigStore::Application, group, QStringLiteral("Max entries")), 512);
	QCOMPARE(list->count(), 1);
	QCOMPARE(list->item(0)->text(), QStringLiteral("Site news! (site-news)"));

	list->setCurrentRow(0);
	inDialog([](QDialog* dialog) {
		QLineEdit* name = dialog->findChild<QLineEdit*>(QStringLiteral("boardName"));
		QVERIFY(name->isReadOnly());
		QComboBox* posting = dialog->findChild<QComboBox*>(QStringLiteral("boardPosting"));
		QCOMPARE(posting->currentIndex(), 1);
		dialog->findChild<QLineEdit*>(QStringLiteral("boardDescription"))->setText(QStringLiteral("What is new"));
		dialog->accept();
	});
	edit->click();
	QCOMPARE(m_config->getString(Qdc::ConfigStore::Application, group, QStringLiteral("Description")), QStringLiteral("What is new"));
	QCOMPARE(list->count(), 1);

	list->setCurrentRow(0);
	QTimer::singleShot(0, [] {
		QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
		QVERIFY(box);
		box->button(QMessageBox::Yes)->click();
	});
	remove->click();
	QVERIFY(m_config->keys(Qdc::ConfigStore::Application, group).isEmpty());
	QVERIFY(!m_config->groups(Qdc::ConfigStore::Application).contains(group));
	QCOMPARE(list->count(), 0);
	hub->setChecked(false);
	settle();
}

/* The public hub lists are shown, added to, removed from and reset, at once. */
void TestSettings::theHubListsAreChangedOnTheConnectionPage()
{
	Qdc::Shares shares(m_thread);
	Qdc::HubDirectory directory(m_thread);
	settle();
	Qdc::SettingsView view(m_config, &shares);
	view.setHubDirectory(&directory);
	openPage(view, QStringLiteral("Connection"));

	QListWidget* lists = view.findChild<QListWidget*>(QStringLiteral("hubListSources"));
	QLineEdit* url = view.findChild<QLineEdit*>(QStringLiteral("hubListUrl"));
	QPushButton* add = view.findChild<QPushButton*>(QStringLiteral("hubListAdd"));
	QPushButton* remove = view.findChild<QPushButton*>(QStringLiteral("hubListRemove"));
	QPushButton* reset = view.findChild<QPushButton*>(QStringLiteral("hubListReset"));
	QVERIFY(lists && url && add && remove && reset);

	const auto shown = [lists] {
		QStringList urls;
		for (int n = 0; n < lists->count(); n++) urls << lists->item(n)->data(Qt::UserRole).toString();
		return urls;
	};
	const QString ours = QStringLiteral("http://127.0.0.1:1/hublist.xml");

	reset->click();
	QTRY_COMPARE(shown(), QStringList{QStringLiteral("https://hublist.uhub.org/hublist.xml.bz2")});
	QVERIFY(!remove->isEnabled());

	url->setText(ours);
	add->click();
	QTRY_VERIFY(shown().contains(ours));
	QVERIFY(url->text().isEmpty());

	lists->setCurrentRow(static_cast<int>(shown().indexOf(ours)));
	QVERIFY(remove->isEnabled());
	remove->click();
	QTRY_VERIFY(!shown().contains(ours));

	url->setText(ours);
	add->click();
	QTRY_VERIFY(shown().contains(ours));
	reset->click();
	QTRY_COMPARE(shown(), QStringList{QStringLiteral("https://hublist.uhub.org/hublist.xml.bz2")});
	settle();
}

/* Who is not to be notified about is listed on the Notifications page, and taken off it there. */
void TestSettings::theSuppressedAreListedToBeRemoved()
{
	Qdc::Shares shares(m_thread);
	Qdc::SuppressedUsers suppressed(m_config);
	Qdc::UserInfo chatty;
	chatty.nick = QStringLiteral("chatty");
	chatty.sourceId = QStringLiteral("CID-CHATTY");
	suppressed.add(chatty);
	settle();

	Qdc::SettingsView view(m_config, &shares);
	view.setSuppressedUsers(&suppressed);
	openPage(view, QStringLiteral("Notifications"));

	QListWidget* list = view.findChild<QListWidget*>(QStringLiteral("suppressedUsers"));
	QPushButton* remove = view.findChild<QPushButton*>(QStringLiteral("suppressedRemove"));
	QVERIFY(list && remove);
	QCOMPARE(list->count(), 1);
	QCOMPARE(list->item(0)->text(), QStringLiteral("chatty"));
	QVERIFY(!remove->isEnabled());

	list->setCurrentRow(0);
	remove->click();
	QCOMPARE(suppressed.entries().size(), 0);
	QCOMPARE(list->count(), 0);
	QVERIFY(!list->isVisibleTo(&view));
	settle();
}

QTEST_MAIN(TestSettings)

#include "tst_settings.moc"
