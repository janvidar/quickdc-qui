/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "homeview.h"

#include "glyphs.h"
#include "hubbrowser.h"
#include "richtext.h"
#include "theme.h"

#include <core/completed.h>
#include <core/configbridge.h>
#include <core/dropbridge.h>
#include <core/transferbridge.h>

#include <QAbstractButton>
#include <QFileInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QTabWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

namespace {

/** How many finished downloads the summary lists. */
constexpr int RECENT_SHOWN = 6;

/** Matches the transfers view; the summary line is polled the same way. */
constexpr int POLL_INTERVAL_MS = 1000;

QString format_size(quint64 bytes)
{
	return QLocale().formattedDataSize(static_cast<qint64>(bytes));
}

/**
 * Size a list to the rows it holds, between a floor and a ceiling.
 *
 * A fixed height leaves a short list sitting in a mostly empty box, which reads as
 * something not yet filled in rather than as a list of two things.
 */
void fit_list(QListWidget* list, int maxRows)
{
	const int rows = qBound(1, list->count(), maxRows);

	/* -1 from an empty list, and the font is the fallback either way. */
	const int measured = list->sizeHintForRow(0);
	const int rowHeight = (measured > 0)
		? measured : QFontMetrics(list->font()).lineSpacing() + 2;

	list->setFixedHeight(rows * rowHeight + 2 * list->frameWidth() + 6);
}

/** A way onward from the Welcome page: a glyph on an accent tile, a title and a line saying what is there. */
class ShortcutCard final : public QAbstractButton {
public:
	ShortcutCard(Qdc::Glyph glyph, const QString& title, const QString& description, QWidget* parent)
		: QAbstractButton(parent)
		, m_glyph(glyph)
	{
		setText(title);
		setDescription(description);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_Hover);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	}

	void setDescription(const QString& description)
	{
		m_description = description;
		setToolTip(description);
		setAccessibleDescription(description);
		update();
	}

	QSize sizeHint() const override { return QSize(WIDTH, HEIGHT); }

protected:
	void paintEvent(QPaintEvent*) override
	{
		const Qdc::Theme& scheme = Qdc::theme();
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);

		const bool lit = (underMouse() && isEnabled()) || hasFocus();
		const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		painter.setPen(QPen(lit ? scheme.accent : scheme.border, lit ? 1.5 : 1.0));
		painter.setBrush(isDown() ? scheme.contentAlt : scheme.content);
		painter.drawRoundedRect(card, scheme.radiusLarge, scheme.radiusLarge);

		const QRectF tile(PAD, (height() - TILE) / 2.0, TILE, TILE);
		painter.setPen(Qt::NoPen);
		painter.setBrush(scheme.accent);
		painter.drawRoundedRect(tile, scheme.radiusMedium, scheme.radiusMedium);
		Qdc::paint_glyph(painter, m_glyph, tile.adjusted(11, 11, -11, -11), scheme.accentText);

		const qreal left = tile.right() + PAD;
		const qreal room = width() - left - PAD;

		QFont bold = font();
		bold.setBold(true);
		bold.setPointSizeF(font().pointSizeF() + 1);
		const QFontMetricsF titleMetrics(bold);

		QFont small = font();
		small.setPointSizeF(font().pointSizeF() - 0.5);
		const QFontMetricsF smallMetrics(small);

		const QRectF words(left, 0, room, height());
		const QRectF described = smallMetrics.boundingRect(QRectF(0, 0, room, height()),
			Qt::TextWordWrap, m_description);
		const qreal block = titleMetrics.height() + 2 + described.height();
		const qreal top = (height() - block) / 2.0;

		painter.setPen(scheme.contentText);
		painter.setFont(bold);
		painter.drawText(QRectF(left, top, room, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
			titleMetrics.elidedText(text(), Qt::ElideRight, room));

		painter.setPen(scheme.contentMuted);
		painter.setFont(small);
		painter.drawText(QRectF(left, top + titleMetrics.height() + 2, room, words.height()),
			Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_description);
	}

private:
	static constexpr int WIDTH = 300;
	static constexpr int HEIGHT = 84;
	static constexpr int TILE = 46;
	static constexpr int PAD = 16;

	Qdc::Glyph m_glyph;
	QString m_description;
};

/** Secondary, and named so that the stylesheet says which colour that is. */
QLabel* muted(QLabel* label)
{
	label->setObjectName(QStringLiteral("mutedText"));
	return label;
}

}

Qdc::HomeView::HomeView(ConfigBridge* config, Favourites* favourites,
                        RecentHubs* recent, HubDirectory* directory,
                        Completed* completed, TransferBridge* transfers,
                        QWidget* parent)
	: View(parent)
	, m_config(config)
	, m_completed(completed)
	, m_transfers(transfers)
	, m_greeting(new QLabel(this))
	, m_identity(new QLabel(this))
	, m_address(new QLineEdit(this))
	, m_connect(new QPushButton(tr("Connect"), this))
	, m_hubs(new HubBrowser(directory, favourites, recent, this))
	, m_transferSummary(new QLabel(this))
	, m_recentList(new QListWidget(this))
	, m_recentEmpty(new QLabel(this))
	, m_poll(new QTimer(this))
{
	/*
	 * One row of tabs for the whole page, which is why the hub browser's own strip is
	 * borrowed rather than nested inside a tab of its own: its three lists and the two
	 * pages here are five answers to "what now", and a row of tabs under a row of tabs
	 * is two things to read before either can be used.
	 *
	 * Welcome first, then the hubs somebody has been on, then the rest.
	 */
	QTabWidget* tabs = m_hubs->tabs();

	tabs->insertTab(0, makePage(buildGreeting()), tr("Welcome"));
	tabs->addTab(makePage(buildActivity()), tr("Activity"));
	tabs->setCurrentIndex(0);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_hubs);

	m_poll->setInterval(POLL_INTERVAL_MS);

	/* The timer asks the core for figures; drawing waits for them to arrive. */
	connect(m_poll, &QTimer::timeout, this, [this] {
		if (m_transfers) m_transfers->refresh();
	});

	/* A hub chosen in the browser is opened the same way a typed address is: this
	   view cannot do it, so it asks. */
	connect(m_hubs, &HubBrowser::hubRequested, this, &HomeView::hubRequested);

	if (m_completed)
	{
		connect(m_completed, &Completed::changed, this, &HomeView::refreshActivity);
	}

	if (m_transfers)
	{
		/*
		 * The counts are event driven so the summary is right the moment a transfer
		 * starts or ends; only the rates need the timer.
		 */
		connect(m_transfers, &TransferBridge::transferStarted,
		        this, &HomeView::refreshActivity);
		connect(m_transfers, &TransferBridge::transferFinished,
		        this, &HomeView::refreshActivity);
		connect(m_transfers, &TransferBridge::transferStopped,
		        this, &HomeView::refreshActivity);
		connect(m_transfers, &TransferBridge::transferError,
		        this, &HomeView::refreshActivity);

		/* And drawn again whenever fresh figures arrive from the core. */
		connect(m_transfers, &TransferBridge::snapshotChanged,
		        this, &HomeView::refreshActivity);
	}

	refresh();
}

QString Qdc::HomeView::title() const
{
	return tr("Home");
}

Qdc::Glyph Qdc::HomeView::glyph() const
{
	return Glyph::Home;
}

QWidget* Qdc::HomeView::makePage(QWidget* page)
{
	if (QLayout* content = page->layout())
		content->setContentsMargins(16, 16, 16, 16);

	QScrollArea* scroll = new QScrollArea(this);
	scroll->setWidget(page);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);

	return scroll;
}

QWidget* Qdc::HomeView::buildGreeting()
{
	QWidget* page = new QWidget(this);

	QFont large = m_greeting->font();
	large.setPointSize(large.pointSize() + 5);
	large.setBold(true);
	m_greeting->setFont(large);

	muted(m_identity);
	m_identity->setWordWrap(true);

	/*
	 * Both lines are this user's own nickname and description rather than a stranger's,
	 * but a QLabel left to itself guesses at whether what it was given is rich text, and
	 * a name with an angle bracket in it should read as it was typed.
	 */
	m_greeting->setTextFormat(Qt::PlainText);
	m_identity->setTextFormat(Qt::PlainText);

	m_address->setObjectName(QStringLiteral("hubAddress"));
	m_address->setPlaceholderText(tr("adcs://hub.example.org:1511"));
	m_address->setClearButtonEnabled(true);

	connect(m_address, &QLineEdit::returnPressed,
	        this, &HomeView::connectToTypedAddress);
	connect(m_connect, &QPushButton::clicked,
	        this, &HomeView::connectToTypedAddress);

	QHBoxLayout* addressRow = new QHBoxLayout;
	addressRow->setContentsMargins(0, 0, 0, 0);
	addressRow->addWidget(m_address, 1);
	addressRow->addWidget(m_connect);

	ShortcutCard* find = new ShortcutCard(Glyph::Hubs, tr("Find a hub"),
		tr("Browse the public hub lists and join one."), page);
	find->setObjectName(QStringLiteral("welcomeFindHub"));
	connect(find, &QAbstractButton::clicked, this, [this] { m_hubs->showTab(HubBrowser::PublicTab); });

	ShortcutCard* favourites = new ShortcutCard(Glyph::Star, tr("Favourites"),
		tr("The hubs you have starred, a click away."), page);
	favourites->setObjectName(QStringLiteral("welcomeFavourites"));
	connect(favourites, &QAbstractButton::clicked, this, [this] { m_hubs->showTab(HubBrowser::FavouritesTab); });

	ShortcutCard* settings = new ShortcutCard(Glyph::Settings, tr("Settings"),
		tr("Your nickname, connection, sharing and look."), page);
	settings->setObjectName(QStringLiteral("welcomeSettings"));
	connect(settings, &QAbstractButton::clicked, this, &HomeView::settingsRequested);
	m_settingsCard = settings;

	QHBoxLayout* cards = new QHBoxLayout;
	cards->setContentsMargins(0, 0, 0, 0);
	cards->setSpacing(12);
	for (QWidget* card : {static_cast<QWidget*>(find), static_cast<QWidget*>(favourites), static_cast<QWidget*>(settings)})
		cards->addWidget(card);
	cards->addStretch(1);

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->addWidget(m_greeting);
	layout->addWidget(m_identity);
	layout->addSpacing(18);
	layout->addLayout(cards);
	layout->addSpacing(22);
	layout->addWidget(new QLabel(tr("Or connect to a hub by its address:"), page));
	layout->addLayout(addressRow);
	layout->addWidget(muted(new QLabel(tr("adc:// and adcs:// hubs; the older dchub:// still works for now."), page)));
	layout->addStretch(1);

	return page;
}

QWidget* Qdc::HomeView::buildActivity()
{
	QWidget* page = new QWidget(this);

	/* Named, because a test looking for a list here would otherwise find one of the
	   browser's three first. */
	m_recentList->setObjectName(QStringLiteral("recentDownloads"));

	m_recentList->setSelectionMode(QAbstractItemView::NoSelection);

	muted(m_recentEmpty);
	m_recentEmpty->setWordWrap(true);
	m_recentEmpty->setText(tr("Nothing has finished downloading yet."));

	QVBoxLayout* layout = new QVBoxLayout(page);
	layout->addWidget(m_transferSummary);
	layout->addSpacing(4);
	layout->addWidget(m_recentEmpty);
	layout->addWidget(m_recentList);

	/*
	 * The slack at the foot rather than on the list, which fit_list() gives a fixed
	 * height so that a list of two things is two rows tall. Given the stretch it took
	 * the page's whole height while hidden and left the two lines floating apart.
	 */
	layout->addStretch(1);

	return page;
}

void Qdc::HomeView::refresh()
{
	refreshGreeting();
	refreshActivity();
}

Qdc::HubBrowser* Qdc::HomeView::hubs() const
{
	return m_hubs;
}

void Qdc::HomeView::refreshGreeting()
{
	if (!m_config)
	{
		m_greeting->setText(tr("QuickDC"));
		m_identity->setText(tr("The configuration is not available."));
		return;
	}

	namespace S = Qdc::Settings;

	/* Only a chosen one: the name the core falls back to is nobody's choice. */
	QString nickname = m_config->read(S::Nickname).trimmed();
	if (nickname == QString::fromUtf8(S::Nickname.fallback)) nickname.clear();

	m_greeting->setText(nickname.isEmpty()
		? tr("Welcome to QuickDC")
		: tr("Welcome back, %1").arg(nickname));

	const QString description = m_config->read(S::Description).trimmed();

	QStringList parts;
	if (!description.isEmpty()) parts << description;
	parts << reachabilityText();

	if (nickname.isEmpty())
	{
		parts.prepend(tr("Set a nickname under Settings before connecting"));
	}

	m_identity->setText(parts.join(QStringLiteral(" · ")));

	static_cast<ShortcutCard*>(m_settingsCard)->setDescription(nickname.isEmpty()
		? tr("Choose a nickname before you join a hub.")
		: tr("Your nickname, connection, sharing and look."));
}

void Qdc::HomeView::setReachability(DropBridge* drop)
{
	if (m_drop) disconnect(m_drop, nullptr, this, nullptr);
	m_drop = drop;
	if (m_drop)
	{
		connect(m_drop, &DropBridge::verdictChanged, this, &HomeView::refreshGreeting);
		connect(m_drop, &DropBridge::checkFailed, this, &HomeView::refreshGreeting);
	}
	refreshGreeting();
}

QString Qdc::HomeView::reachabilityText() const
{
	/* As the core decides what to claim: the intent, withdrawn where a check found the port blocked. */
	const ConnectionMode mode = m_config->connectionMode();
	if (!mode.activeMode) return tr("passive mode");
	if (mode.forceActive || !m_drop) return tr("active mode");

	bool reached = false;
	bool blocked = false;
	for (bool ipv6 : {false, true})
	{
		const ReachabilityVerdict verdict = m_drop->verdict(ipv6);
		if (!verdict.ran) continue;
		reached |= verdict.tcpReached == ReachabilityReach::Reached;
		blocked |= verdict.tcpReached == ReachabilityReach::Blocked;
	}

	if (reached) return tr("active mode");
	if (blocked) return tr("passive mode, as others cannot reach you");
	return tr("not yet known whether others can reach you");
}

void Qdc::HomeView::refreshActivity()
{
	quint64 down = 0;
	quint64 up = 0;
	int moving = 0;

	if (m_transfers)
	{
		const QVector<TransferInfo> active = m_transfers->activeTransfers();
		moving = static_cast<int>(active.size());

		for (const TransferInfo& transfer : active)
		{
			if (transfer.upload)
				up += transfer.bytesPerSecond;
			else
				down += transfer.bytesPerSecond;
		}
	}

	/* What is waiting, so that "in progress" and "queued" do not count the same
	   file twice; a file being fetched stays in the queue until it is complete. */
	const int queued = m_transfers
		? static_cast<int>(m_transfers->waitingEntries().size()) : 0;

	if (moving == 0 && queued == 0)
	{
		m_transferSummary->setText(tr("Nothing is being transferred."));
	}
	else
	{
		m_transferSummary->setText(
			tr("%1, %2   ↓ %3/s   ↑ %4/s", "transfers in progress, queued, download and upload rates")
				.arg(tr("%n transfer(s) in progress", nullptr, moving),
				     tr("%n queued", "transfers waiting their turn", queued),
				     format_size(down), format_size(up)));
	}

	m_recentList->clear();

	const QList<CompletedDownload> recent = m_completed
		? m_completed->entries() : QList<CompletedDownload>();

	for (int n = 0; n < qMin(RECENT_SHOWN, static_cast<int>(recent.size())); ++n)
	{
		const CompletedDownload& entry = recent.at(n);

		/*
		 * The leaf is the name a stranger's share gave the file, so the row is labelled
		 * with it disarmed. The tooltip is the whole path and is not: a user reads one in
		 * order to go and find the file with it, and a path cut short is no use for that.
		 */
		QListWidgetItem* item = new QListWidgetItem(
			QStringLiteral("%1  —  %2")
				.arg(RichText::displayText(QFileInfo(entry.filename).fileName()),
				     format_size(entry.size)),
			m_recentList);

		item->setToolTip(RichText::literalHtml(entry.filename));
	}

	fit_list(m_recentList, RECENT_SHOWN);

	const bool any = !recent.isEmpty();
	m_recentList->setVisible(any);
	m_recentEmpty->setVisible(!any);
}

void Qdc::HomeView::connectToTypedAddress()
{
	const QString url = m_address->text().trimmed();
	if (url.isEmpty()) return;

	/*
	 * Cleared on the way out: the address has been handed over, and leaving it
	 * behind makes a second press look as though the first did nothing.
	 */
	m_address->clear();

	emit hubRequested(url);
}

int Qdc::HomeView::favouriteCount() const
{
	return m_hubs->favouriteCount();
}

int Qdc::HomeView::recentHubCount() const
{
	return m_hubs->recentCount();
}

int Qdc::HomeView::completedCount() const
{
	return m_recentList->count();
}

void Qdc::HomeView::showEvent(QShowEvent* event)
{
	View::showEvent(event);

	if (m_transfers) m_transfers->refresh();

	refresh();
	m_poll->start();
}

void Qdc::HomeView::hideEvent(QHideEvent* event)
{
	View::hideEvent(event);
	m_poll->stop();
}
