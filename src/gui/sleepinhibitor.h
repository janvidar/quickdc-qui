/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_SLEEPINHIBITOR_H
#define HAVE_QUICKDC_QUI_SLEEPINHIBITOR_H

#include <QString>

#include <memory>

namespace Qdc {

/**
 * Keeps the computer from going to sleep by itself, and nothing more: the screen
 * still dims and locks, and sleep that somebody asks for still happens.
 *
 * The Inhibit portal on Linux (in a Flatpak and out of one), a power assertion on
 * macOS, a power request on Windows. Where none can be had, holding does nothing.
 */
class SleepInhibitor final {
public:
	SleepInhibitor();
	~SleepInhibitor();

	SleepInhibitor(const SleepInhibitor&) = delete;
	SleepInhibitor& operator=(const SleepInhibitor&) = delete;

	/** @param reason what the system shows for it, where it shows anything. */
	void hold(const QString& reason);
	void release();

	bool held() const;

private:
	struct Platform;
	std::unique_ptr<Platform> m_platform;
};

}

#endif // HAVE_QUICKDC_QUI_SLEEPINHIBITOR_H
