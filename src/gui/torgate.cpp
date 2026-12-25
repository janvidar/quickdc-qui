/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "torgate.h"

#include "glyphs.h"
#include "settingswidgets.h"
#include "theme.h"
#include "widgets.h"

#include <core/configbridge.h>

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

namespace S = Qdc::Settings;

constexpr int CARD_WIDTH = 700;
constexpr int CARD_MARGIN = 20;
constexpr int MARK = 56;

}

Qdc::TorGate::TorGate(ConfigBridge* config, QWidget* parent)
	: QWidget(parent)
	, m_config(config)
	, m_card(new QFrame(this))
{
	setObjectName(QStringLiteral("torGate"));
	hide();

	m_card->setObjectName(QStringLiteral("settingsSection"));
	m_status = buildStatus();
	m_choice = buildChoice();

	QVBoxLayout* inside = new QVBoxLayout(m_card);
	inside->setContentsMargins(28, 24, 28, 24);
	inside->addWidget(m_status);
	inside->addWidget(m_choice);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->addWidget(m_card, 0, Qt::AlignCenter);

	connect(m_config, &ConfigBridge::peerPortChanged, this, &TorGate::refresh);
	parent->installEventFilter(this);
	paintMark();
}

bool Qdc::TorGate::wanted(const ConfigBridge* config)
{
	if (!config || !config->torMode() || !config->read(S::BuiltInTor)) return false;

	/* Empty from a core that runs no Tor at all, which is one a test builds. */
	const PeerPort port = config->peerPort();
	return !port.told || (!port.tor.isEmpty() && port.tor != QLatin1String("ready"));
}

QWidget* Qdc::TorGate::buildStatus()
{
	QWidget* page = new QWidget(m_card);

	m_mark = new QLabel(page);
	m_mark->setAlignment(Qt::AlignCenter);

	m_title = new QLabel(page);
	m_title->setObjectName(QStringLiteral("settingsHeading"));
	m_title->setAlignment(Qt::AlignCenter);

	m_progress = new QProgressBar(page);
	m_progress->setObjectName(QStringLiteral("torGateProgress"));
	m_progress->setAccessibleName(tr("Connecting to Tor"));
	m_progress->setRange(0, 100);

	m_phase = new QLabel(page);
	m_phase->setObjectName(QStringLiteral("torGateStatus"));
	m_phase->setTextFormat(Qt::PlainText);
	m_phase->setAlignment(Qt::AlignCenter);
	m_phase->setWordWrap(true);

	QLabel* note = makeNote(tr("Hubs, hub lists and everything else wait until Tor has connected, so that "
		"nothing goes around it."), page);
	note->setAlignment(Qt::AlignCenter);

	m_other = new QPushButton(tr("Connect another way…"), page);
	m_other->setObjectName(QStringLiteral("torGateOther"));
	connect(m_other, &QPushButton::clicked, this, [this] { showChoice(true); });

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(12);
	layout->addWidget(m_mark);
	layout->addWidget(m_title);
	layout->addWidget(m_progress);
	layout->addWidget(m_phase);
	layout->addWidget(note);
	layout->addWidget(m_other, 0, Qt::AlignCenter);
	return page;
}

QWidget* Qdc::TorGate::buildChoice()
{
	QWidget* page = new QWidget(m_card);

	QLabel* heading = new QLabel(tr("Connect another way"), page);
	heading->setObjectName(QStringLiteral("settingsHeading"));

	m_ways = new ChoiceCards(page);
	m_ways->setObjectName(QStringLiteral("torGateWays"));
	m_ways->addChoice(static_cast<int>(NetworkMode::Automatic), tr("Automatic"),
	                  tr("Without Tor: picks a port and forwards it"),
	                  connectionPicture(NetworkMode::Automatic));
	/* What the settings say, where it is only this run that was started in Tor mode. */
	if (m_config->read(S::ConnectionMode) == QLatin1String("advanced"))
		m_ways->addChoice(static_cast<int>(NetworkMode::Advanced), tr("Advanced"),
		                  tr("Without Tor: the port and forwarding you set up"),
		                  connectionPicture(NetworkMode::Advanced));
	m_ways->addChoice(static_cast<int>(NetworkMode::Passive), tr("Passive"),
	                  tr("Without Tor: only connects out"),
	                  connectionPicture(NetworkMode::Passive));
	m_ways->addChoice(OTHER_TOR, tr("Another Tor"),
	                  tr("One already running on this computer"),
	                  connectionPicture(NetworkMode::Tor));
	connect(m_ways, &ChoiceCards::activated, this, &TorGate::describeChoice);

	m_hint = makeNote(QString(), page);
	m_hint->setObjectName(QStringLiteral("torGateHint"));

	QPushButton* back = new QPushButton(tr("Keep waiting for Tor"), page);
	back->setObjectName(QStringLiteral("torGateBack"));
	connect(back, &QPushButton::clicked, this, [this] { showChoice(false); });

	m_connect = new QPushButton(tr("Connect this way"), page);
	m_connect->setObjectName(QStringLiteral("torGateConnect"));
	connect(m_connect, &QPushButton::clicked, this, &TorGate::choose);

	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->addWidget(back);
	buttons->addStretch(1);
	buttons->addWidget(m_connect);

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(12);
	layout->addWidget(heading);
	layout->addWidget(m_ways);
	layout->addWidget(m_hint);
	layout->addLayout(buttons);
	return page;
}

void Qdc::TorGate::open()
{
	setGeometry(parentWidget()->rect());
	refresh();
	showChoice(false);
	show();
	raise();
	m_other->setFocus();
}

void Qdc::TorGate::showChoice(bool choosing)
{
	/* Nothing chosen beforehand: leaving Tor mode is not to be a button pressed twice. */
	m_ways->setCurrentValue(-1);
	describeChoice();

	/* Hidden first, so the card is never as tall as both. */
	(choosing ? m_status : m_choice)->hide();
	(choosing ? m_choice : m_status)->show();
	if (!choosing) m_other->setFocus();
}

void Qdc::TorGate::describeChoice()
{
	const int way = m_ways->currentValue();
	m_connect->setEnabled(way >= 0);

	if (way < 0)
		m_hint->setText(tr("Choose one to go on."));
	else if (way == OTHER_TOR)
		m_hint->setText(tr("Everything goes through the Tor at %1, such as the Tor service or Tor Browser. If it is "
			"not there, nothing connects. Where it is can be changed under Settings, Connection.")
			.arg(m_config->read(S::TorProxy)));
	else
		m_hint->setText(tr("This turns Tor mode off, now and for later starts: hubs that are open connect at once, "
			"and they and other users see your IP address. Tor mode can be turned on again under Settings, Connection."));
}

void Qdc::TorGate::choose()
{
	const int way = m_ways->currentValue();
	if (way < 0) return;

	if (way == OTHER_TOR)
		m_config->write(S::BuiltInTor, false);
	else
		m_config->setConnectionMode(static_cast<NetworkMode>(way), m_config->read(S::UseUpnp),
			m_config->read(S::ForceActiveMode));

	/* Gone when the core says so, not before. */
	m_connect->setEnabled(false);
}

void Qdc::TorGate::refresh()
{
	const PeerPort port = m_config->peerPort();
	const bool failed = port.tor == QLatin1String("failed");
	const bool connecting = port.tor == QLatin1String("connecting");

	m_title->setText(failed ? tr("Tor is not running") : tr("Connecting to Tor"));
	m_progress->setVisible(!failed);
	m_progress->setValue(connecting ? port.torProgress : 0);
	m_phase->setText(failed ? tr("%1. Trying again shortly.").arg(port.torProblem)
		: connecting && !port.torSummary.isEmpty() ? port.torSummary
		: tr("Starting Tor…"));
}

void Qdc::TorGate::paintMark()
{
	m_mark->setPixmap(glyph_icon(Glyph::Onion, theme().accent, devicePixelRatioF(), MARK).pixmap(MARK, MARK));
}

bool Qdc::TorGate::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == parentWidget() && event->type() == QEvent::Resize) setGeometry(parentWidget()->rect());
	return QWidget::eventFilter(watched, event);
}

void Qdc::TorGate::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	m_card->setFixedWidth(qBound(1, width() - 2 * CARD_MARGIN, CARD_WIDTH));
}

void Qdc::TorGate::paintEvent(QPaintEvent*)
{
	QColor veil = theme().frame;
	veil.setAlphaF(0.88f);
	QPainter(this).fillRect(rect(), veil);
}

void Qdc::TorGate::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (m_mark && event->type() == QEvent::PaletteChange) paintMark();
}
