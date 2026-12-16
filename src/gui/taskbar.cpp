/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "taskbar.h"

#include <QWidget>

#if defined(Q_OS_WIN)
#include <shobjidl.h>
#elif defined(QDC_HAVE_DBUS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QVariantMap>
#endif

#if defined(Q_OS_WIN)

namespace {

ITaskbarList3* taskbar()
{
	static ITaskbarList3* list = nullptr;
	static bool tried = false;

	/* Qt has initialised COM on this thread already, for drag and drop. */
	if (!tried)
	{
		tried = true;
		if (FAILED(::CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3,
		                              reinterpret_cast<void**>(&list))) || FAILED(list->HrInit()))
			list = nullptr;
	}

	return list;
}

}

void Qdc::showTaskbarProgress(QWidget* window, int downloads, double fraction)
{
	ITaskbarList3* list = taskbar();
	if (!list || !window) return;

	const HWND handle = reinterpret_cast<HWND>(window->winId());

	if (downloads <= 0)
		list->SetProgressState(handle, TBPF_NOPROGRESS);
	else if (fraction < 0)
		list->SetProgressState(handle, TBPF_INDETERMINATE);
	else
	{
		list->SetProgressState(handle, TBPF_NORMAL);
		list->SetProgressValue(handle, static_cast<ULONGLONG>(qBound(0.0, fraction, 1.0) * 1000), 1000);
	}
}

#elif defined(QDC_HAVE_DBUS)

void Qdc::showTaskbarProgress(QWidget*, int downloads, double fraction)
{
	static int shownDownloads = -1;
	static double shownFraction = -2;
	if (downloads == shownDownloads && qAbs(fraction - shownFraction) < 0.005) return;
	shownDownloads = downloads;
	shownFraction = fraction;

	/* No figure for a fraction not known yet: the count alone says something is happening. */
	const QVariantMap properties{
		{QStringLiteral("count"), qint64(downloads)},
		{QStringLiteral("count-visible"), downloads > 0},
		{QStringLiteral("progress"), qBound(0.0, fraction, 1.0)},
		{QStringLiteral("progress-visible"), downloads > 0 && fraction >= 0},
	};

	QDBusMessage update = QDBusMessage::createSignal(QStringLiteral("/org/extatic/QuickDC/LauncherEntry"),
		QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
	update << QStringLiteral("application://%1.desktop").arg(QGuiApplication::desktopFileName()) << properties;
	QDBusConnection::sessionBus().send(update);
}

#else

void Qdc::showTaskbarProgress(QWidget*, int, double)
{
}

#endif
