/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include <core/configbridge.h>
#include <core/corethread.h>
#include <core/home.h>
#include <core/instance.h>
#include <core/updatebridge.h>

#include "diagnostics.h"
#include <gui/mainwindow.h>
#include <gui/theme.h>
#include <gui/translations.h>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileOpenEvent>
#include <QIcon>
#include <QMessageBox>
#include <QPointer>
#include <QSocketNotifier>
#include <QTimer>

#include <functional>
#include <optional>
#include <utility>

#include <csignal>
#include <cstdio>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

#ifndef _WIN32
/**
 * A self-pipe, so that a signal can be turned into an ordinary event.
 *
 * [0] is read by the event loop, [1] is written by the handler.
 */
int signal_pipe[2] = {-1, -1};

/**
 * Nothing here but a write.
 *
 * A signal can arrive anywhere, including part way through an allocation, so a
 * handler that called into Qt or the core would be free to deadlock or corrupt
 * whatever it interrupted. Poking a descriptor is async-signal-safe; the event
 * loop does the actual work.
 */
void on_terminate(int)
{
	const char byte = 1;

	/* Nothing useful to do about a failure here, and nothing safe to say. */
	const ssize_t written = ::write(signal_pipe[1], &byte, 1);
	(void) written;
}

/**
 * Ask the event loop to quit when the process is asked to stop.
 *
 * Without this, a SIGTERM - from a logout, a kill, or a session manager - takes
 * the process down where it stands, skipping the window's teardown and the flush
 * of the download queue and hash cache with it. The reference command line client
 * installs the same handlers for the same reason.
 *
 * @return false if the plumbing could not be set up, in which case the signals
 *         keep their default behaviour and an abrupt exit is still possible.
 */
bool install_signal_handlers(QObject* owner)
{
	if (::pipe(signal_pipe) != 0) return false;

	/*
	 * Non-blocking, so a storm of signals filling the pipe cannot wedge the
	 * handler - a full pipe already means a quit is pending.
	 */
	for (const int end : {0, 1})
	{
		const int flags = ::fcntl(signal_pipe[end], F_GETFL, 0);
		if (flags != -1) ::fcntl(signal_pipe[end], F_SETFL, flags | O_NONBLOCK);
	}

	QSocketNotifier* notifier =
		new QSocketNotifier(signal_pipe[0], QSocketNotifier::Read, owner);

	QObject::connect(notifier, &QSocketNotifier::activated, qApp, [] {
		char discard[16];
		while (::read(signal_pipe[0], discard, sizeof(discard)) > 0)
		{
			/* The bytes say only that a signal arrived. */
		}

		QCoreApplication::quit();
	});

	::signal(SIGINT, on_terminate);
	::signal(SIGTERM, on_terminate);
	::signal(SIGHUP, on_terminate);

	return true;
}
#else
/* Windows has no such signals; Qt turns the end of a session into an ordinary quit. */
bool install_signal_handlers(QObject*)
{
	return false;
}
#endif

/** macOS opens a link in the running application by sending it this, not by starting another. */
class LinkEvents final : public QObject {
public:
	explicit LinkEvents(std::function<void(const QString&)> open)
		: m_open(std::move(open))
	{
	}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		if (event->type() == QEvent::FileOpen)
		{
			const QUrl url = static_cast<QFileOpenEvent*>(event)->url();

			if (url.isValid() && !url.isLocalFile())
			{
				m_open(url.toString());
				return true;
			}
		}

		return QObject::eventFilter(watched, event);
	}

private:
	std::function<void(const QString&)> m_open;
};

}

int main(int argc, char** argv)
{
	QApplication application(argc, argv);

	QApplication::setApplicationName(QStringLiteral("QuickDC"));
	QApplication::setApplicationDisplayName(QStringLiteral("QuickDC"));
	QApplication::setOrganizationName(QStringLiteral("QuickDC"));
	QApplication::setOrganizationDomain(QStringLiteral("extatic.org"));
	QApplication::setApplicationVersion(QStringLiteral(QUICKDC_QUI_VERSION_STRING));
	/* For the settings page, which offers the switch only where it does something. */
	application.setProperty("quickdcCrashReports", Qdc::Diagnostics::available());
	/* For the About dialog: which stream of builds this one came from. */
	application.setProperty("quickdcChannel", QStringLiteral(QUICKDC_QUI_CHANNEL));

	/*
	 * The application id, not the name of the executable. An installed desktop
	 * entry is named after the former, and this is what a Wayland compositor
	 * matches a window against to find it - so a mismatch costs the window its
	 * icon and its association with whatever launched it.
	 */
	QApplication::setDesktopFileName(QStringLiteral(QUICKDC_QUI_APP_ID));

	/*
	 * X11 wants the icon on the window itself rather than looked up from the
	 * entry, and a themed lookup is the only way to reach the one the package
	 * installed: every other figure this application shows, it paints. Empty
	 * where nothing is installed, which is what an uninstalled build had anyway.
	 */
	QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral(QUICKDC_QUI_APP_ID)));

	/*
	 * Before any widget is built, so nothing is created against the platform
	 * palette and restyled afterwards. The default rather than the stored choice,
	 * which cannot be read until the core is up - and this one has a message box to
	 * style if the core does not come up at all.
	 */
	Qdc::applyTheme(Qdc::defaultTheme());

	/* The system's language for anything said before there is a configuration to ask. */
	Qdc::Translations::install(QString());

	QCommandLineParser arguments;
	arguments.setApplicationDescription(QApplication::translate("main", "A client for the Direct Connect file sharing networks."));
	arguments.addHelpOption();
	arguments.addVersionOption();

	const QCommandLineOption homeOption(QStringLiteral("home"),
		QApplication::translate("main", "Keep configuration, shares, queue and downloads in <directory> "
		                                "rather than ~/.quickdc. A start over another home runs beside this one."),
		QApplication::translate("main", "directory"));
	arguments.addOption(homeOption);

	const QCommandLineOption backgroundOption(QStringLiteral("background"),
		QApplication::translate("main", "Start without the window: in the tray if QuickDC is kept running "
		                                "when closed, minimised if not. What starting at login asks for."));
	arguments.addOption(backgroundOption);

	const QCommandLineOption modeOption(QStringLiteral("network-mode"),
		QApplication::translate("main", "Connect as <mode> says in this run, whatever the settings say: tor, auto or passive. "
		                                "The settings are left as they are."),
		QApplication::translate("main", "mode"));
	arguments.addOption(modeOption);

	/* Hidden: reports this run whatever was chosen, and crashes a few seconds in. */
	QCommandLineOption testCrash(QStringLiteral("test-crash"));
	testCrash.setFlags(QCommandLineOption::HiddenFromHelp);
	arguments.addOption(testCrash);

	arguments.addPositionalArgument(QStringLiteral("links"),
		QApplication::translate("main", "Hub addresses (adc://, adcs://, dchub://) or magnets to open."),
		QStringLiteral("[links...]"));
	arguments.process(application);

	if (arguments.isSet(homeOption))
	{
		const QString home = arguments.value(homeOption).trimmed();
		if (home.isEmpty()) arguments.showHelp(1);
		Qdc::Home::set(home.startsWith(QStringLiteral("~/")) ? QDir::homePath() + home.mid(1) : home);
	}

	std::optional<Qdc::NetworkMode> mode;
	if (arguments.isSet(modeOption))
	{
		/* Never a guess: started some other way than was asked for, it could give away an address. */
		mode = Qdc::networkModeNamed(arguments.value(modeOption).trimmed().toLower());
		if (!mode)
		{
			std::fprintf(stderr, "QuickDC: --network-mode takes tor, auto or passive, not \"%s\"\n",
				qPrintable(arguments.value(modeOption)));
			return 1;
		}
	}

	/*
	 * Before the core, which would otherwise be built a second time over files the
	 * first is writing. A second start hands its links over and is done.
	 */
	Qdc::Instance instance(Qdc::Home::resolved());

	/* The one running keeps its own mode, so links meant for another are not handed to it. */
	switch (instance.claim(mode ? QStringList() : arguments.positionalArguments()))
	{
		case Qdc::Instance::Outcome::Primary:
			break;

		case Qdc::Instance::Outcome::Forwarded:
			if (!mode) return 0;
			QMessageBox::warning(nullptr, QApplication::applicationName(),
				QApplication::translate("main", "QuickDC is already running, and goes on connecting the way it does now. "
				                                "Quit it first to start it with --network-mode."));
			return 1;

		case Qdc::Instance::Outcome::Unreachable:
			QMessageBox::critical(nullptr, QApplication::applicationName(),
				QApplication::translate("main", "QuickDC is already running over %1 and is not answering.\n\n"
				                                "To run another beside it, start it with --home and a directory of its own.")
					.arg(QDir::toNativeSeparators(Qdc::Home::resolved())));
			return 1;
	}

	/* Collected until there is a window to open them in. */
	QPointer<Qdc::MainWindow> shown;
	QStringList early = arguments.positionalArguments();

	QObject::connect(&instance, &Qdc::Instance::requested, &application,
		[&shown, &early](const QStringList& links, const QString& activation) {
			if (!shown)
			{
				early += links;
				return;
			}

			shown->present(activation);
			shown->openLinks(links);
		});

	LinkEvents linkEvents([&shown, &early](const QString& link) {
		if (!shown)
		{
			early.append(link);
			return;
		}

		shown->openLinks({link});
	});
	application.installEventFilter(&linkEvents);

	/*
	 * Declared before the window so that it outlives it. The window's bridges
	 * unregister themselves from the core as they go, which means the core has
	 * to still be there when the window is destroyed - and destruction runs in
	 * reverse order of declaration.
	 */
	Qdc::CoreThread core;
	if (mode) core.setModeForRun(*mode);
	if (!Qdc::Home::isDefault()) core.setHomeDirectory(Qdc::Home::directory());

	/*
	 * Blocks: the core reads the configuration, scans the shares and opens a
	 * listening socket before it is usable. Failing here rather than starting a
	 * window that cannot do anything, because there is nothing a user could do
	 * about it from inside one.
	 */
	if (!core.startAndWait())
	{
		QMessageBox::critical(nullptr, QApplication::applicationName(),
			QApplication::translate("main", "QuickDC could not start.\n\n%1")
				.arg(core.failureReason()));
		return 1;
	}

	install_signal_handlers(&application);

	/*
	 * The chosen scheme, now that there is a configuration to ask - and still before
	 * the window, so it is built against the theme it will be shown in rather than
	 * restyled a moment later.
	 *
	 * The core stores this and ignores it, which is what the interface's own settings
	 * want: one configuration file rather than a second one for a single key.
	 */
	{
		Qdc::ConfigBridge config(&core);

		Qdc::applyThemeChoice(config.read(Qdc::Settings::ThemeName));

		if (const QString language = config.read(Qdc::Settings::Language); !language.isEmpty())
			Qdc::Translations::install(language);
	}

	/* Does nothing unless QDC_THEME_WATCH is set; see watchThemes(). */
	Qdc::watchThemes(&application);

	int status = 0;

	/* Collects what the updater makes ready during the session, for the quit to install. */
	Qdc::UpdateBridge updates(&core);
	bool updatesWanted = true;

	Qdc::ConfigBridge diagnosticsConfig(&core);
	Qdc::Diagnostics diagnostics(&diagnosticsConfig, QStringLiteral(QUICKDC_QUI_VERSION_STRING),
		QStringLiteral(QUICKDC_QUI_CHANNEL));
	QObject::connect(&updates, &Qdc::UpdateBridge::failed, &diagnostics, [&diagnostics](const QString&, const QString& code) {
		diagnostics.report(QStringLiteral("An update failed: ") + code);
	});

	/* To see a report through from the crash to the server. */
	if (arguments.isSet(testCrash))
	{
		diagnostics.startForTest();
		QTimer::singleShot(3000, [] {
			std::fprintf(stderr, "QuickDC: crashing, as --test-crash asked\n");
			volatile int* nowhere = nullptr;
			*nowhere = 1;
		});
	}
	else
	{
		/* The first start asks in its setup, before anything could crash worth reporting. */
		if (diagnosticsConfig.read(Qdc::Settings::SetupDone)) diagnostics.askOnce(nullptr);
		diagnostics.apply();
	}

	/*
	 * The window is scoped so that it is destroyed before the core is stopped.
	 *
	 * Its bridges unregister themselves from the core as they go, and each of them
	 * does so by blocking on a job on the core thread - which only runs while the
	 * core is up. Shutting down first left every one of those jobs refused, so the
	 * sessions and listeners were never unregistered at all.
	 */
	{
		/* The window decides by itself when closing it quits: it may only be hiding. */
		QApplication::setQuitOnLastWindowClosed(false);

		Qdc::MainWindow window(&core, &updates);
		if (!arguments.isSet(backgroundOption)) window.show();
		else if (!window.livesInBackground()) window.showMinimized();

		shown = &window;
		window.openLinks(std::exchange(early, {}));

		status = QApplication::exec();
	}

	/* Read while the core is up: turned off during the session means not installed at its end. */
	{
		const Qdc::ConfigBridge config(&core);
		updatesWanted = config.read(Qdc::Settings::UpdatesEnabled);
		if (const Qdc::ConnectionMode now = config.connectionMode(); now.forRun)
			updates.setRelaunchMode(Qdc::networkModeName(now.mode));
	}

	/*
	 * Explicit rather than left to the destructor, so that flushing the download
	 * queue and the hash cache happens here, where a failure could still be
	 * reported, rather than silently on the way out of scope.
	 */
	core.shutdown();

	/* After the core, so nothing of this version is still writing while it is replaced. */
	if ((updatesWanted || updates.relaunch()) && !updates.readyVersion().isEmpty())
	{
		QString why;
		if (!updates.installOnQuit(&why))
			std::fprintf(stderr, "QuickDC: the update to %s was not installed: %s\n",
				qPrintable(updates.readyVersion()), qPrintable(why));
		else if (!why.isEmpty())
			std::fprintf(stderr, "QuickDC: %s\n", qPrintable(why));
	}

	return status;
}
