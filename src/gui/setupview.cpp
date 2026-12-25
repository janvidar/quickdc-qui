/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "setupview.h"

#include "settingspictures.h"
#include "settingswidgets.h"
#include "widgets.h"

#include <core/configbridge.h>

#include <QApplication>
#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {

namespace S = Qdc::Settings;

/* As wide as a settings page, for the same reason. */
constexpr int PAGE_WIDTH = 640;
constexpr int STEPS = 3;
/* What hubs commonly take; NMDC's own limit is lower still on some. */
constexpr int NICKNAME_LENGTH = 32;

/* The mode the configuration has, where somebody chose it: automatic is also where a new one starts. */
int chosenMode(const Qdc::ConfigBridge* config)
{
	const QString stored = config ? config->read(S::ConnectionMode) : QString();
	if (stored == QLatin1String("advanced")) return static_cast<int>(Qdc::NetworkMode::Advanced);
	if (stored == QLatin1String("passive")) return static_cast<int>(Qdc::NetworkMode::Passive);
	if (stored == QLatin1String("tor")) return static_cast<int>(Qdc::NetworkMode::Tor);
	return -1;
}

bool crashReports()
{
	return QApplication::instance() && QApplication::instance()->property("quickdcCrashReports").toBool();
}

}

Qdc::SetupView::SetupView(ConfigBridge* config, QWidget* parent)
	: QWidget(parent)
	, m_config(config)
	, m_ownTor(config && config->ownTorAvailable())
	, m_kept(chosenMode(config))
	, m_progress(new QLabel(this))
	, m_back(new QPushButton(tr("Back"), this))
	, m_next(new QPushButton(this))
{
	setObjectName(QStringLiteral("setupView"));

	QLabel* heading = new QLabel(tr("Welcome to QuickDC"), this);
	heading->setObjectName(QStringLiteral("settingsHeading"));
	QLabel* intro = makeNote(tr("Three choices before QuickDC connects to anything. Until you finish, "
		"nothing leaves this computer, and all of it can be changed under Settings after."), this);
	m_progress->setObjectName(QStringLiteral("setupProgress"));

	m_steps = {buildConnection(), buildConsent(), buildNickname()};

	m_back->setObjectName(QStringLiteral("setupBack"));
	m_next->setObjectName(QStringLiteral("setupNext"));
	m_next->setDefault(true);
	connect(m_back, &QPushButton::clicked, this, [this] { showStep(step() - 1); });
	connect(m_next, &QPushButton::clicked, this, [this] {
		if (step() + 1 < STEPS) showStep(step() + 1);
		else finish();
	});

	QHBoxLayout* buttons = new QHBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->addWidget(m_progress, 1);
	buttons->addWidget(m_back);
	buttons->addWidget(m_next);

	QWidget* column = new QWidget(this);
	column->setFixedWidth(PAGE_WIDTH);
	QVBoxLayout* layout = new QVBoxLayout(column);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(14);
	layout->addWidget(intro);
	for (QWidget* page : m_steps) layout->addWidget(page);
	layout->addLayout(buttons);

	QWidget* holder = new QWidget(this);
	QVBoxLayout* outer = new QVBoxLayout(holder);
	outer->setContentsMargins(28, 20, 28, 20);
	outer->addWidget(heading);
	outer->addWidget(column, 0, Qt::AlignLeft | Qt::AlignTop);
	outer->addStretch(1);
	fitToText(holder, column);

	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidget(holder);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);

	QVBoxLayout* self = new QVBoxLayout(this);
	self->setContentsMargins(0, 0, 0, 0);
	self->addWidget(scroll);

	showStep(0);
}

int Qdc::SetupView::step() const
{
	return m_step;
}

QWidget* Qdc::SetupView::buildConnection()
{
	QWidget* page = new QWidget(this);

	m_mode = new ChoiceCards(page);
	m_mode->setObjectName(QStringLiteral("setupMode"));
	m_mode->addChoice(static_cast<int>(NetworkMode::Automatic), tr("Automatic"),
	                  tr("Picks a port, forwards it and checks it for you"),
	                  connectionPicture(NetworkMode::Automatic));
	m_mode->addChoice(static_cast<int>(NetworkMode::Tor), tr("Tor"),
	                  tr("Only connects out, and only through Tor"),
	                  connectionPicture(NetworkMode::Tor));
	/* An installation set up by hand before there was a setup keeps that on offer, chosen. */
	if (m_kept == static_cast<int>(NetworkMode::Advanced))
		m_mode->addChoice(m_kept, tr("Advanced, as now"), tr("The port and forwarding you set up"),
		                  connectionPicture(NetworkMode::Advanced));
	else if (m_kept == static_cast<int>(NetworkMode::Passive))
		m_mode->addChoice(m_kept, tr("Passive, as now"), tr("Only connects out, as you set it up"),
		                  connectionPicture(NetworkMode::Passive));
	if (m_kept >= 0) m_mode->setCurrentValue(m_kept);
	connect(m_mode, &ChoiceCards::activated, this, &SetupView::refresh);

	m_modeHint = makeNote(QString(), page);
	m_modeHint->setObjectName(QStringLiteral("setupModeHint"));

	SettingsSection* how = new SettingsSection(tr("How you connect"), page);
	how->body()->addWidget(m_mode);
	how->body()->addWidget(m_modeHint);
	how->body()->addWidget(makeNote(tr("Advanced and passive connections, proxies and the rest are under "
		"Settings, Connection."), page));

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(how);
	return page;
}

QWidget* Qdc::SetupView::buildConsent()
{
	QWidget* page = new QWidget(this);
	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(14);

	m_updates = new QCheckBox(tr("Keep QuickDC up to date"), page);
	m_updates->setObjectName(QStringLiteral("setupUpdates"));
	m_updates->setChecked(m_config ? m_config->read(S::UpdatesEnabled) : true);
	SettingsSection* updates = new SettingsSection(tr("Updates"), page,
		tr("QuickDC looks for a new version a few minutes after it starts and once a day after "
		   "that, and fetches it quietly. It is put in place when you quit."));
	updates->form()->addRow(m_updates);
	layout->addWidget(updates);

	/* Only where the program was built able to report: see src/app/diagnostics.h. */
	if (crashReports())
	{
		m_reports = new QCheckBox(tr("Send crash reports and a daily count of use"), page);
		m_reports->setObjectName(QStringLiteral("setupReports"));
		m_reports->setChecked(m_config && m_config->read(S::DiagnosticsEnabled));
		SettingsSection* reports = new SettingsSection(tr("Crash reports"), page,
			tr("A report says which version crashed and where, and goes to the QuickDC developers. "
			   "Nothing you share, say or search for is sent on purpose, though a report holds what "
			   "the program had in memory."));
		reports->setPicture(sectionPicture(SectionArt::Shield));
		reports->form()->addRow(m_reports);
		m_reportsHint = makeNote(QString(), page);
		m_reportsHint->setObjectName(QStringLiteral("setupReportsHint"));
		reports->body()->addWidget(m_reportsHint);
		layout->addWidget(reports);
	}

	return page;
}

QWidget* Qdc::SetupView::buildNickname()
{
	QWidget* page = new QWidget(this);

	m_nickname = new QLineEdit(page);
	m_nickname->setObjectName(QStringLiteral("setupNickname"));
	m_nickname->setMaxLength(NICKNAME_LENGTH);
	m_nickname->setMinimumWidth(340);
	/* Only a chosen one: the name the core falls back to is nobody's choice. */
	const QString stored = m_config ? m_config->read(S::Nickname).trimmed() : QString();
	if (stored != QString::fromUtf8(S::Nickname.fallback)) m_nickname->setText(stored);
	connect(m_nickname, &QLineEdit::textChanged, this, &SetupView::refresh);
	connect(m_nickname, &QLineEdit::returnPressed, m_next, &QPushButton::click);

	m_nicknameHint = makeNote(QString(), page);
	m_nicknameHint->setObjectName(QStringLiteral("setupNicknameHint"));

	SettingsSection* who = new SettingsSection(tr("Your nickname"), page,
		tr("What everyone on a hub knows you by. Every hub you join sees it, so it need not be "
		   "your name."));
	who->setPicture(sectionPicture(SectionArt::Key));
	who->form()->addRow(tr("Nickname"), m_nickname);
	who->body()->addWidget(m_nicknameHint);

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(who);
	return page;
}

QString Qdc::SetupView::nicknameProblem(const QString& nickname)
{
	if (nickname.trimmed().isEmpty()) return tr("Choose one to go on.");
	for (const QChar c : nickname)
	{
		if (c.isSpace()) return tr("No spaces: some hubs turn a nickname with one away.");
		if (c == QLatin1Char('$') || c == QLatin1Char('|') || c == QLatin1Char('<') || c == QLatin1Char('>'))
			return tr("Not %1: some hubs turn a nickname with one away.").arg(c);
		if (!c.isPrint()) return tr("Only characters that can be seen.");
	}
	return QString();
}

void Qdc::SetupView::showStep(int at)
{
	m_step = qBound(0, at, STEPS - 1);
	for (int n = 0; n < m_steps.size(); n++) m_steps[n]->setVisible(n == m_step);
	m_progress->setText(tr("Step %1 of %2").arg(step() + 1).arg(STEPS));
	m_back->setVisible(step() > 0);
	m_next->setText(step() + 1 < STEPS ? tr("Next") : tr("Start using QuickDC"));
	if (step() == STEPS - 1) m_nickname->setFocus();
	refresh();
}

void Qdc::SetupView::refresh()
{
	const NetworkMode mode = static_cast<NetworkMode>(m_mode->currentValue());
	const bool tor = m_mode->currentValue() == static_cast<int>(NetworkMode::Tor);
	const bool kept = m_mode->currentValue() == m_kept;
	/* Tor mode kept is kept with whichever Tor it was set up to use. */
	const bool ownTor = kept ? m_ownTor && m_config->read(S::BuiltInTor) : m_ownTor;
	const QString proxy = kept ? m_config->read(S::TorProxy) : QString::fromUtf8(S::TorProxy.fallback);

	if (m_mode->currentValue() < 0)
		m_modeHint->setText(tr("Choose one to go on."));
	else if (kept && !tor)
		m_modeHint->setText(tr("Connections stay as you set them up under Settings, Connection."));
	else if (mode == NetworkMode::Automatic)
		m_modeHint->setText(tr("The fastest, and the most users to share with. Hubs and other users see "
			"your IP address, as with any program that connects to them."));
	else if (ownTor)
		m_modeHint->setText(tr("Everything goes through Tor, which QuickDC runs itself: hubs and users "
			"see a Tor relay's address, not yours. Slower, and only ADC hubs. Your nickname and share "
			"still identify you."));
	else
		m_modeHint->setText(kept
			? tr("Everything goes through the Tor running at %1, as you set it up. Hubs and users see a "
			     "Tor relay's address, not yours. Your nickname and share still identify you.").arg(proxy)
			: tr("Everything goes through Tor, which has to be running on this computer, at %1: this "
			     "QuickDC has no Tor of its own. Hubs and users see a Tor relay's address, not yours. "
			     "Your nickname and share still identify you.").arg(proxy));

	if (m_config->connectionMode().forRun)
		m_modeHint->setText(m_modeHint->text() + QLatin1Char(' ')
			+ tr("QuickDC was started with a mode of its own, which this run keeps; what you choose here "
			     "counts from the next start."));

	if (m_reportsHint)
	{
		m_reportsHint->setText(tor && ownTor
			? tr("In Tor mode reports go through Tor: a crash's report at the next start, once Tor has connected.")
			: tor ? tr("In Tor mode reports go through Tor.") : QString());
		m_reportsHint->setVisible(!m_reportsHint->text().isEmpty());
	}

	const QString problem = nicknameProblem(m_nickname->text());
	m_nicknameHint->setText(problem.isEmpty()
		? tr("You can change it under Settings, Identity, and set another for a hub of your choosing.")
		: problem);

	switch (step())
	{
		case 0: m_next->setEnabled(m_mode->currentValue() >= 0); break;
		case 2: m_next->setEnabled(problem.isEmpty()); break;
		default: m_next->setEnabled(true); break;
	}
}

void Qdc::SetupView::finish()
{
	if (!m_config || m_mode->currentValue() < 0 || !nicknameProblem(m_nickname->text()).isEmpty()) return;

	const NetworkMode mode = static_cast<NetworkMode>(m_mode->currentValue());

	/* In order: the core takes them as they come, and is let go only by the last. */
	m_config->write(S::Nickname, m_nickname->text().trimmed());
	m_config->write(S::UpdatesEnabled, m_updates->isChecked());
	if (m_reports)
	{
		m_config->write(S::DiagnosticsAsked, true);
		m_config->write(S::DiagnosticsEnabled, m_reports->isChecked());
	}
	/* The mode already in force stays as it was set up, its Tor and forwarding with it. */
	if (static_cast<int>(mode) != m_kept)
	{
		if (mode == NetworkMode::Tor) m_config->write(S::BuiltInTor, m_ownTor);
		m_config->setConnectionMode(mode, false, false);
	}
	m_config->write(S::SetupDone, true);
	m_config->save(ConfigStore::Application);

	emit finished();
}
