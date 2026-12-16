/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "sleepinhibitor.h"

#if defined(Q_OS_MACOS)
#include <IOKit/pwr_mgt/IOPMLib.h>
#elif defined(Q_OS_WIN)
#include <string>
#include <windows.h>
#elif defined(QDC_HAVE_DBUS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#endif

#if defined(Q_OS_MACOS)

struct Qdc::SleepInhibitor::Platform {
	IOPMAssertionID assertion = kIOPMNullAssertionID;

	void hold(const QString& reason)
	{
		CFStringRef name = reason.toCFString();
		if (IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleSystemSleep, kIOPMAssertionLevelOn,
		                                name, &assertion) != kIOReturnSuccess)
			assertion = kIOPMNullAssertionID;
		CFRelease(name);
	}

	void release()
	{
		IOPMAssertionRelease(assertion);
		assertion = kIOPMNullAssertionID;
	}

	bool held() const { return assertion != kIOPMNullAssertionID; }
};

#elif defined(Q_OS_WIN)

struct Qdc::SleepInhibitor::Platform {
	HANDLE request = INVALID_HANDLE_VALUE;

	void hold(const QString& reason)
	{
		std::wstring text = reason.toStdWString();

		REASON_CONTEXT context = {};
		context.Version = POWER_REQUEST_CONTEXT_VERSION;
		context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
		context.Reason.SimpleReasonString = text.data();

		request = ::PowerCreateRequest(&context);
		if (request == INVALID_HANDLE_VALUE) return;

		if (!::PowerSetRequest(request, PowerRequestSystemRequired))
		{
			::CloseHandle(request);
			request = INVALID_HANDLE_VALUE;
		}
	}

	void release()
	{
		::PowerClearRequest(request, PowerRequestSystemRequired);
		::CloseHandle(request);
		request = INVALID_HANDLE_VALUE;
	}

	bool held() const { return request != INVALID_HANDLE_VALUE; }
};

#elif defined(QDC_HAVE_DBUS)

struct Qdc::SleepInhibitor::Platform {
	/* The portal's request: closing it is what lets the system sleep again. */
	QString handle;

	void hold(const QString& reason)
	{
		QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
			QStringLiteral("/org/freedesktop/portal/desktop"), QStringLiteral("org.freedesktop.portal.Inhibit"),
			QStringLiteral("Inhibit"));

		/* 4 is suspend; idle (8) would keep the screen from locking as well, which is not ours to stop. */
		call << QString() << 4u << QVariantMap{{QStringLiteral("reason"), reason}};

		const QDBusReply<QDBusObjectPath> reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 2000);
		if (reply.isValid()) handle = reply.value().path();
	}

	void release()
	{
		QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(
			QStringLiteral("org.freedesktop.portal.Desktop"), handle,
			QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")), QDBus::NoBlock);
		handle.clear();
	}

	bool held() const { return !handle.isEmpty(); }
};

#else

struct Qdc::SleepInhibitor::Platform {
	void hold(const QString&) {}
	void release() {}
	bool held() const { return false; }
};

#endif

Qdc::SleepInhibitor::SleepInhibitor()
	: m_platform(std::make_unique<Platform>())
{
}

Qdc::SleepInhibitor::~SleepInhibitor()
{
	release();
}

void Qdc::SleepInhibitor::hold(const QString& reason)
{
	if (!m_platform->held()) m_platform->hold(reason);
}

void Qdc::SleepInhibitor::release()
{
	if (m_platform->held()) m_platform->release();
}

bool Qdc::SleepInhibitor::held() const
{
	return m_platform->held();
}
