/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef HAVE_QDC_UISETTINGS_H
#define HAVE_QDC_UISETTINGS_H

#include <QString>

/**
 * Every setting the interface reads, each named once with its default.
 *
 * The core's own are its schema's (quickdc/core/config/settings.h), handed on by
 * uisettings.cpp because a view may not include a core header: a field left unset on
 * the settings page shows what the core will really do. The page once kept copies of
 * those defaults, and an empty nickname field stood for "QuickDC" while its "Active
 * mode" default disagreed with the core's. The ones defined here are the interface's
 * alone - the core stores them and never reads them.
 */
namespace Qdc::Settings {

struct Text   { const char* group; const char* key; const char* fallback; };
struct Number { const char* group; const char* key; int fallback; };
struct Flag   { const char* group; const char* key; bool fallback; };

extern const Text   Nickname;
extern const Text   Description;
extern const Text   Email;
extern const Text   Password;
extern const Text   ClientId;
extern const Text   ConnectionMode;
extern const Flag   ActiveMode;
extern const Number Port;
extern const Text   Bind;
extern const Text   Address;
extern const Text   ReachabilityServer;
extern const Flag   ForceActiveMode;
extern const Flag   UseUpnp;
extern const Number Slots;
extern const Number MaxDownloads;
extern const Number ChunkSize;
extern const Number UploadLimit;
extern const Number DownloadLimit;
extern const Text   DownloadDirectory;
extern const Flag   HubEnabled;
extern const Text   HubName;
extern const Text   HubDescription;
extern const Number HubMaxUsers;
extern const Number HubMaxHistory;
extern const Number HubMaxSendQueue;
extern const Number HubMaxPerAddress;
extern const Number HubMaxHandshakes;
extern const Number HubHandshakeTimeout;
extern const Number HubIdleTimeout;
extern const Number HubLingerTimeout;
extern const Flag   HubCheckClaims;
extern const Flag   HubListed;
extern const Text   HubListServer;
extern const Text   HubPublicAddress;

extern const Flag   ChatMediaFetch;
extern const Number ChatMediaLimit;
extern const Number ChatMediaKeepDays;

extern const Flag   BoardPrefetch;
extern const Flag   BoardServe;
extern const Number BoardKeepDays;
extern const Number BoardCache;

extern const Flag   UpdatesEnabled;
extern const Text   WebProxy;
extern const Flag   BuiltInTor;
extern const Text   TorProxy;
extern const Text   TorControl;
extern const Text   TorControlPassword;
/** False from the first start until the setup is finished; see src/gui/setupview.h. */
extern const Flag   SetupDone;

/** The language spoken, as a locale name ("nb"); empty to follow the system's. */
inline constexpr Text   Language          {"Interface", "Language", ""};

/** The colour scheme by name; empty or "Automatic" to follow the desktop's light or dark. */
inline constexpr Text   ThemeName         {"Interface", "Theme", ""};

/** Closing the window leaves QuickDC running, in the tray or the Dock; see MainWindow::livesInBackground(). */
inline constexpr Flag   RunInBackground      {"Interface", "Run in background", false};
/** The computer is kept from sleeping by itself while files are moving. */
inline constexpr Flag   KeepAwake            {"Interface", "Keep awake while moving", true};

/** Quitting while files are moving asks first, until told not to. */
inline constexpr Flag   AskBeforeQuitting    {"Interface", "Ask before quitting", true};

/** Said once, the first time the window closed and QuickDC stayed. */
inline constexpr Flag   BackgroundExplained  {"Interface", "Background explained", false};

/** The window's size, place and state as Qt saves them, base64; empty for the first start's. */
inline constexpr Text   WindowGeometry    {"Interface", "Window geometry", ""};

/** Others in a conversation are told when something is being written in it. */
inline constexpr Flag   ShareTyping          {"Interface", "Tell when typing", true};

/** What to be told of while QuickDC is open, and how. */
inline constexpr Flag   NotifyPrivate        {"Notifications", "Private messages", true};
inline constexpr Flag   NotifyMention        {"Notifications", "Mentions", true};
inline constexpr Flag   NotifyBoardPost      {"Notifications", "Board posts", false};
inline constexpr Flag   NotifyDesktop        {"Notifications", "Desktop", true};
inline constexpr Flag   NotifySound          {"Notifications", "Sound", false};
inline constexpr Flag   NotifyAttention      {"Notifications", "Attention", true};
inline constexpr Flag   NotifyShowText       {"Notifications", "Show text", true};
inline constexpr Flag   NotifyInFront        {"Notifications", "In front", false};

/** Crash reports and the count of use: asked once, off unless agreed to, and the ID agreed under. */
inline constexpr Flag   DiagnosticsAsked     {"Diagnostics", "Asked", false};
inline constexpr Flag   DiagnosticsEnabled   {"Diagnostics", "Enabled", false};
inline constexpr Text   DiagnosticsInstallId {"Diagnostics", "Install ID", ""};

/** For matching a change notice, or reading a hub's own value in the session store. */
template <typename Setting> QString groupOf(const Setting& setting) { return QString::fromUtf8(setting.group); }
template <typename Setting> QString keyOf(const Setting& setting) { return QString::fromUtf8(setting.key); }

}

#endif // HAVE_QDC_UISETTINGS_H
