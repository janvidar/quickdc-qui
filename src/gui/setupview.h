/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef QDC_GUI_SETUPVIEW_H
#define QDC_GUI_SETUPVIEW_H

#include <QList>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace Qdc {

class ChoiceCards;
class ConfigBridge;

/**
 * The first start: how to connect, updates and crash reports, and a nickname, in
 * three steps. The core reaches out to nothing until it is finished (the core's
 * [Setup] Done), and the window offers nothing else; all of it can be changed
 * under Settings after. An installation older than the setup goes through it
 * once too, with its own answers filled in and a mode set up by hand kept.
 */
class SetupView final : public QWidget {
	Q_OBJECT

public:
	explicit SetupView(ConfigBridge* config, QWidget* parent = nullptr);

	/** 0 to 2. */
	int step() const;

	/** Why 'nickname' will not do, in words; empty where it will. */
	static QString nicknameProblem(const QString& nickname);

signals:
	/** Everything is written, and the core told it may go ahead. */
	void finished();

private:
	QWidget* buildConnection();
	QWidget* buildConsent();
	QWidget* buildNickname();

	void showStep(int step);
	void refresh();
	void finish();

	ConfigBridge* m_config;
	bool m_ownTor;
	/* The mode an installation older than the setup already has, chosen at the start; -1 for none. */
	int m_kept;
	/* One shown at a time; hidden rather than stacked, so the buttons stay under the one shown. */
	QList<QWidget*> m_steps;
	int m_step = 0;
	QLabel* m_progress;
	ChoiceCards* m_mode = nullptr;
	QLabel* m_modeHint = nullptr;
	QCheckBox* m_updates = nullptr;
	QCheckBox* m_reports = nullptr;
	QLabel* m_reportsHint = nullptr;
	QLineEdit* m_nickname = nullptr;
	QLabel* m_nicknameHint = nullptr;
	QPushButton* m_back;
	QPushButton* m_next;
};

}

#endif
