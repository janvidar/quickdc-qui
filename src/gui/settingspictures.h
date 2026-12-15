/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_SETTINGSPICTURES_H
#define HAVE_QUICKDC_QUI_SETTINGSPICTURES_H

#include "settingswidgets.h"

#include <core/updatebridge.h>

#include <QWidget>

#include <optional>

namespace Qdc {

/** A section's picture, drawn beside its title. */
enum class SectionArt { Key, Folder, Downloads, Board, Shield, Bell };
ChoicePicture sectionPicture(SectionArt art);

/** A painted picture of fixed height that follows the theme; what it shows is set from outside. */
class SettingsPicture : public QWidget {
	Q_OBJECT

public:
	explicit SettingsPicture(int height, QWidget* parent = nullptr);

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

	/** What the picture says, in words: its accessible description, and what tests read. */
	virtual QString summary() const = 0;

protected:
	void paintEvent(QPaintEvent* event) override;
	void changeEvent(QEvent* event) override;

	virtual void paint(QPainter& painter, const Theme& t) = 0;

	/** Something shown changed. */
	void refresh();

private:
	int m_height;
};

/** How others see you: your row in a hub's user list, and what hovering over it shows. */
class ProfilePreview final : public SettingsPicture {
	Q_OBJECT

public:
	explicit ProfilePreview(QWidget* parent = nullptr);

	void setProfile(const QString& nickname, const QString& description, const QString& email);
	QString summary() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	QString m_nickname;
	QString m_description;
	QString m_email;
};

/** The hub this computer runs, with people around it while it runs. */
class HubPicture final : public SettingsPicture {
	Q_OBJECT

public:
	explicit HubPicture(QWidget* parent = nullptr);

	void setRunning(bool running);
	void setName(const QString& name);
	void setCapacity(int users);
	void setPort(quint16 port);

	QString summary() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	bool m_running = false;
	QString m_name;
	int m_capacity = 0;
	quint16 m_port = 0;
};

/** So many at once: a seat for each upload slot, a lane for each download. */
class SeatsPicture final : public SettingsPicture {
	Q_OBJECT

public:
	enum class Kind { Uploads, Downloads };

	explicit SeatsPicture(Kind kind, QWidget* parent = nullptr);

	/** 0 for as many as there are, where the setting allows it. */
	void setCount(int count);
	int count() const { return m_count; }

	QString summary() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	Kind m_kind;
	int m_count = 0;
};

/** A dial for one direction's speed limit: filled up to the limit, full and open-ended without one. */
class SpeedDial final : public SettingsPicture {
	Q_OBJECT

public:
	explicit SpeedDial(bool upload, QWidget* parent = nullptr);

	/** Bytes a second, 0 for no limit. */
	void setLimit(quint64 bytesPerSecond);
	quint64 limit() const { return m_limit; }

	/** How fast that direction moves now, drawn inside the limit; unknown until first given. */
	void setCurrent(quint64 bytesPerSecond);
	std::optional<quint64> current() const { return m_current; }

	QString summary() const override;

	QSize sizeHint() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	bool m_upload;
	quint64 m_limit = 0;
	std::optional<quint64> m_current;
};

/** A picture sent in chat, as it arrives: shown, or waiting for a click. */
class ChatPicturePreview final : public SettingsPicture {
	Q_OBJECT

public:
	explicit ChatPicturePreview(QWidget* parent = nullptr);

	void setFetching(bool fetching);
	QString summary() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	bool m_fetching = true;
};

/** A notification as the switches on the page would have it look. */
class NotificationPreview final : public SettingsPicture {
	Q_OBJECT

public:
	explicit NotificationPreview(QWidget* parent = nullptr);

	void setDesktop(bool on);
	void setShowText(bool on);
	void setSound(bool on);
	void setAttention(bool on);

	QString summary() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	bool m_desktop = true;
	bool m_showText = true;
	bool m_sound = false;
	bool m_attention = true;
};

/** Where the updater stands, as one round badge. */
class UpdatePicture final : public SettingsPicture {
	Q_OBJECT

public:
	explicit UpdatePicture(QWidget* parent = nullptr);

	void setState(UpdateBridge::State state);
	QString summary() const override;

	QSize sizeHint() const override;

protected:
	void paint(QPainter& painter, const Theme& t) override;

private:
	UpdateBridge::State m_state = UpdateBridge::State::Idle;
};

}

#endif // HAVE_QUICKDC_QUI_SETTINGSPICTURES_H
