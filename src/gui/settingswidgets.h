/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_SETTINGSWIDGETS_H
#define HAVE_QUICKDC_QUI_SETTINGSWIDGETS_H

#include "theme.h"

#include <core/coretypes.h>
#include <core/dropbridge.h>

#include <QAbstractButton>
#include <QFrame>
#include <QList>

#include <functional>

class QButtonGroup;
class QFormLayout;
class QHBoxLayout;
class QLabel;
class QVBoxLayout;

namespace Qdc {

/** A titled card that a settings page is built of: what belongs together, together. */
class SettingsSection final : public QFrame {
	Q_OBJECT

public:
	SettingsSection(const QString& title, QWidget* parent, const QString& description = QString());

	/** Fields go here, a label beside each. */
	QFormLayout* form() const { return m_form; }

	/** Anything that is not a row of the form, under it. */
	QVBoxLayout* body() const { return m_body; }

	/** A small picture of what the section is about, beside its title. */
	void setPicture(std::function<void(QPainter&, const QRectF&, const Theme&)> picture);

private:
	QFormLayout* m_form;
	QVBoxLayout* m_body;
	QHBoxLayout* m_header;
};

/** A small picture for a choice, painted in the theme in force. */
using ChoicePicture = std::function<void(QPainter&, const QRectF&, const Theme&)>;

/** The picture on a connection mode's card: which way connections go, and who sets it up. */
ChoicePicture connectionPicture(NetworkMode mode);

/** One choice among a few: a picture, a name and a line saying what it does. */
class ChoiceCard final : public QAbstractButton {
	Q_OBJECT

public:
	ChoiceCard(int value, const QString& title, const QString& description,
	           ChoicePicture picture, QWidget* parent);

	int value() const { return m_value; }
	QString description() const { return m_description; }

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	int heightForWidth(int width) const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;

private:
	int m_value;
	QString m_description;
	ChoicePicture m_picture;
	bool m_hovered = false;
};

/** A drop-down's worth of choices laid out side by side as cards, one of them chosen. */
class ChoiceCards final : public QWidget {
	Q_OBJECT

public:
	explicit ChoiceCards(QWidget* parent = nullptr);

	ChoiceCard* addChoice(int value, const QString& title, const QString& description,
	                      ChoicePicture picture);

	/** -1 where nothing is chosen. */
	int currentValue() const;

	/** Does not emit activated(). */
	void setCurrentValue(int value);

	ChoiceCard* card(int value) const;
	QList<ChoiceCard*> cards() const { return m_cards; }

signals:
	/** Somebody chose @a value. */
	void activated(int value);

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	QButtonGroup* m_group;
	QList<ChoiceCard*> m_cards;
};

/**
 * This computer, the router and the internet, and which way connections can go
 * between them: out always, in where the check found the port open.
 *
 * Drawn from what is known and nothing more. Out is not measured and is drawn as
 * working because every client connects out; in is drawn open, blocked or not
 * checked from the last verdict, and refused outright in passive mode.
 */
class ConnectionDiagram final : public QWidget {
	Q_OBJECT

public:
	explicit ConnectionDiagram(QWidget* parent = nullptr);

	enum class Inbound { Open, Blocked, Unchecked, Checking, Refused };

	void setMode(NetworkMode mode, bool upnp);
	void setPort(quint16 port);
	void setVerdict(const ReachabilityVerdict& verdict);
	void setChecking(bool checking);

	Inbound inbound() const;

	/** What the picture says, in words: its accessible description and what tests read. */
	QString summary() const;

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	/** What summary() says may have moved. */
	void changed();

protected:
	void paintEvent(QPaintEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	void refresh();
	QString routerLine() const;

	NetworkMode m_mode = NetworkMode::Automatic;
	bool m_upnp = true;
	quint16 m_port = 0;
	bool m_checking = false;

	/* Per family, as the panel keeps them: IPv4 first. */
	ReachabilityVerdict m_verdicts[2];
};

}

#endif // HAVE_QUICKDC_QUI_SETTINGSWIDGETS_H
