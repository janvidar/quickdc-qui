/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef QDC_GUI_TORGATE_H
#define QDC_GUI_TORGATE_H

#include <QWidget>

class QFrame;
class QLabel;
class QProgressBar;
class QPushButton;

namespace Qdc {

class ChoiceCards;
class ConfigBridge;

/**
 * What lies over the whole window in Tor mode until QuickDC's own Tor has
 * connected: how far it has come, and a way out of Tor mode for where it never
 * does. The core holds every connection meanwhile (network/tor.h); this is what
 * says so, and keeps anything from being asked for that would only wait.
 *
 * Follows its parent's size. Whoever owns it disables what is under it.
 */
class TorGate final : public QWidget {
	Q_OBJECT

public:
	/** The choice of a Tor already running here, among the NetworkMode values. */
	static constexpr int OTHER_TOR = 100;

	explicit TorGate(ConfigBridge* config, QWidget* parent);

	/**
	 * Whether there is anything to wait for. Not with a Tor QuickDC does not run
	 * itself: nothing says how far that one is.
	 */
	static bool wanted(const ConfigBridge* config);

	/** Shown afresh, on how Tor is doing. */
	void open();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	QWidget* buildStatus();
	QWidget* buildChoice();

	void showChoice(bool choosing);
	void refresh();
	void describeChoice();
	void choose();
	void paintMark();

	ConfigBridge* m_config;
	QFrame* m_card;
	QWidget* m_status;
	QWidget* m_choice;
	QLabel* m_mark = nullptr;
	QLabel* m_title = nullptr;
	QProgressBar* m_progress = nullptr;
	QLabel* m_phase = nullptr;
	QPushButton* m_other = nullptr;
	ChoiceCards* m_ways = nullptr;
	QLabel* m_hint = nullptr;
	QPushButton* m_connect = nullptr;
};

}

#endif // QDC_GUI_TORGATE_H
