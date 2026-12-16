/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "settingswidgets.h"

#include "glyphs.h"
#include "widgets.h"

#include <QButtonGroup>
#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace {

constexpr int CARD_PADDING = 12;
constexpr int PICTURE_HEIGHT = 44;

QFont scaled(QFont font, int delta, bool bold = false)
{
	font.setPointSize(qMax(1, font.pointSize() + delta));
	font.setBold(bold);
	return font;
}

}

Qdc::SettingsSection::SettingsSection(const QString& title, QWidget* parent, const QString& description)
	: QFrame(parent)
	, m_form(new QFormLayout)
	, m_body(new QVBoxLayout)
{
	setObjectName(QStringLiteral("settingsSection"));

	QLabel* heading = new QLabel(title, this);
	heading->setObjectName(QStringLiteral("settingsSectionTitle"));
	heading->setFont(scaled(heading->font(), 1, true));

	QVBoxLayout* titles = new QVBoxLayout;
	titles->setContentsMargins(0, 0, 0, 0);
	titles->setSpacing(8);
	titles->addWidget(heading);
	if (!description.isEmpty()) titles->addWidget(makeNote(description, this));
	titles->addStretch(1);

	m_header = new QHBoxLayout;
	m_header->setContentsMargins(0, 0, 0, 0);
	m_header->setSpacing(14);
	m_header->addLayout(titles, 1);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(18, 14, 18, 16);
	layout->setSpacing(8);
	layout->addLayout(m_header);

	m_form->setContentsMargins(0, 4, 0, 0);
	m_form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
	m_form->setLabelAlignment(Qt::AlignLeft);
	m_form->setHorizontalSpacing(16);
	layout->addLayout(m_form);

	m_body->setContentsMargins(0, 0, 0, 0);
	m_body->setSpacing(8);
	layout->addLayout(m_body);
}

namespace {

/* A section's picture, on a tile of its own. */
class PictureTile final : public QWidget {
public:
	PictureTile(Qdc::ChoicePicture picture, QWidget* parent)
		: QWidget(parent)
		, m_picture(std::move(picture))
	{
		setObjectName(QStringLiteral("sectionPicture"));
		setFixedSize(56, 48);
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const Qdc::Theme& t = Qdc::theme();
		const QRectF tile = QRectF(rect()).adjusted(1, 1, -1, -1);
		painter.setPen(Qt::NoPen);
		painter.setBrush(t.contentAlt);
		painter.drawRoundedRect(tile, t.radiusLarge, t.radiusLarge);
		painter.save();
		m_picture(painter, tile, t);
		painter.restore();
	}

private:
	Qdc::ChoicePicture m_picture;
};

}

void Qdc::SettingsSection::setPicture(ChoicePicture picture)
{
	m_header->addWidget(new PictureTile(std::move(picture), this), 0, Qt::AlignTop);
}

Qdc::ChoiceCard::ChoiceCard(int value, const QString& title, const QString& description,
                            ChoicePicture picture, QWidget* parent)
	: QAbstractButton(parent)
	, m_value(value)
	, m_description(description)
	, m_picture(std::move(picture))
{
	setText(title);
	setCheckable(true);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setObjectName(QStringLiteral("choiceCard"));
	setAccessibleName(title);
	setAccessibleDescription(description);
	setToolTip(description);
	/* Its height is for the width it gets: narrower, the words wrap onto more lines. */
	QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

QSize Qdc::ChoiceCard::sizeHint() const
{
	return QSize(190, heightForWidth(190));
}

QSize Qdc::ChoiceCard::minimumSizeHint() const
{
	return QSize(150, heightForWidth(150));
}

int Qdc::ChoiceCard::heightForWidth(int width) const
{
	const int inner = qMax(40, width - 2 * CARD_PADDING);
	const QFontMetrics title(scaled(font(), 0, true));
	const QFontMetrics small(scaled(font(), -1));
	const int lines = small.boundingRect(QRect(0, 0, inner, 1000), Qt::TextWordWrap, m_description).height();
	return CARD_PADDING + PICTURE_HEIGHT + 8 + title.height() + 4 + lines + small.descent() + CARD_PADDING;
}

void Qdc::ChoiceCard::enterEvent(QEnterEvent* event)
{
	m_hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void Qdc::ChoiceCard::leaveEvent(QEvent* event)
{
	m_hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void Qdc::ChoiceCard::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);

	const Theme& t = theme();
	const QRectF card = QRectF(rect()).adjusted(1, 1, -1, -1);
	const bool chosen = isChecked();

	painter.setPen(QPen(chosen ? t.accent : (m_hovered || hasFocus()) ? t.contentMuted : t.border,
	                    chosen ? 2 : 1));
	painter.setBrush(chosen ? t.selection : m_hovered ? t.contentAlt : t.content);
	painter.drawRoundedRect(card, t.radiusLarge, t.radiusLarge);

	const QRectF inner = card.adjusted(CARD_PADDING, CARD_PADDING, -CARD_PADDING, -CARD_PADDING);
	const QRectF picture(inner.left(), inner.top(), inner.width(), PICTURE_HEIGHT);
	if (m_picture)
	{
		painter.save();
		m_picture(painter, picture, t);
		painter.restore();
	}

	const QFont titleFont = scaled(font(), 0, true);
	const QFontMetricsF titleMetrics(titleFont);
	QRectF titleBox(inner.left(), picture.bottom() + 8, inner.width(), titleMetrics.height());
	painter.setFont(titleFont);
	painter.setPen(chosen ? t.selectionText : t.contentText);
	if (chosen)
	{
		const qreal size = titleMetrics.height() - 2;
		paint_glyph(painter, Glyph::Check, QRectF(titleBox.left(), titleBox.top() + 1, size, size), t.accent);
		titleBox.setLeft(titleBox.left() + size + 4);
	}
	painter.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter, text());

	painter.setFont(scaled(font(), -1));
	painter.setPen(chosen ? t.selectionText : t.contentMuted);
	painter.drawText(QRectF(inner.left(), titleBox.bottom() + 4, inner.width(),
	                        inner.bottom() - titleBox.bottom() - 4),
	                 Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, m_description);
}

Qdc::ChoiceCards::ChoiceCards(QWidget* parent)
	: QWidget(parent)
	, m_group(new QButtonGroup(this))
{
	m_group->setExclusive(true);

	QHBoxLayout* row = new QHBoxLayout(this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(10);

	connect(m_group, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* button) {
		emit activated(static_cast<ChoiceCard*>(button)->value());
	});
}

Qdc::ChoiceCard* Qdc::ChoiceCards::addChoice(int value, const QString& title, const QString& description,
                                             ChoicePicture picture)
{
	ChoiceCard* card = new ChoiceCard(value, title, description, std::move(picture), this);
	m_group->addButton(card);
	m_cards << card;
	/* All as tall as the row, which is as tall as the one with the most lines needs. */
	static_cast<QHBoxLayout*>(layout())->addWidget(card, 1);
	return card;
}

/*
 * As tall as the cards' words need at the width the row was given, measured again when
 * it is resized or a card's font changes. The layouts above share out their height by
 * what the row needs at its hinted width, and a font that wraps a line sooner was
 * otherwise cut off at the bottom.
 */
bool Qdc::ChoiceCards::event(QEvent* event)
{
	const bool taken = QWidget::event(event);
	if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)
	{
		const int height = layout()->heightForWidth(width());
		if (height > 0 && height != minimumHeight()) setMinimumHeight(height);
		/* Grown while hidden, it has no resize to come, and the cards would stay as they were. */
		if (layout()->geometry() != rect()) layout()->setGeometry(rect());
	}
	return taken;
}

int Qdc::ChoiceCards::currentValue() const
{
	for (const ChoiceCard* card : m_cards)
		if (card->isChecked()) return card->value();
	return -1;
}

void Qdc::ChoiceCards::setCurrentValue(int value)
{
	if (ChoiceCard* chosen = card(value)) chosen->setChecked(true);
}

Qdc::ChoiceCard* Qdc::ChoiceCards::card(int value) const
{
	for (ChoiceCard* card : m_cards)
		if (card->value() == value) return card;
	return nullptr;
}

namespace {

constexpr int NODE_WIDTH = 60;
constexpr int NODE_HEIGHT = 50;
constexpr int NODE_TOP = 10;
constexpr int DIAGRAM_HEIGHT = 128;

void drawComputer(QPainter& painter, const QPointF& c, const QColor& ink)
{
	painter.setPen(QPen(ink, 2));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(QRectF(c.x() - 14, c.y() - 12, 28, 18), 2.5, 2.5);
	painter.drawLine(QPointF(c.x(), c.y() + 6), QPointF(c.x(), c.y() + 11));
	painter.drawLine(QPointF(c.x() - 7, c.y() + 12), QPointF(c.x() + 7, c.y() + 12));
}

void drawRouter(QPainter& painter, const QPointF& c, const QColor& ink)
{
	painter.setPen(QPen(ink, 2));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(QRectF(c.x() - 15, c.y() + 1, 30, 11), 3, 3);
	painter.drawLine(QPointF(c.x() - 8, c.y() + 1), QPointF(c.x() - 11, c.y() - 11));
	painter.drawLine(QPointF(c.x() + 8, c.y() + 1), QPointF(c.x() + 11, c.y() - 11));
	painter.setPen(Qt::NoPen);
	painter.setBrush(ink);
	for (int n = 0; n < 3; ++n) painter.drawEllipse(QPointF(c.x() - 7 + n * 5, c.y() + 6.5), 1.4, 1.4);
}

void drawGlobe(QPainter& painter, const QPointF& c, const QColor& ink)
{
	painter.setPen(QPen(ink, 2));
	painter.setBrush(Qt::NoBrush);
	painter.drawEllipse(c, 13, 13);
	painter.setPen(QPen(ink, 1.5));
	painter.drawEllipse(c, 5.5, 13);
	painter.drawLine(QPointF(c.x() - 13, c.y()), QPointF(c.x() + 13, c.y()));
	painter.drawLine(QPointF(c.x() - 11, c.y() - 6.5), QPointF(c.x() + 11, c.y() - 6.5));
	painter.drawLine(QPointF(c.x() - 11, c.y() + 6.5), QPointF(c.x() + 11, c.y() + 6.5));
}

void arrowHead(QPainter& painter, const QPointF& tip, qreal direction, const QColor& ink)
{
	painter.setPen(Qt::NoPen);
	painter.setBrush(ink);
	painter.drawPolygon(QPolygonF{tip, QPointF(tip.x() - direction * 8, tip.y() - 4.5),
	                              QPointF(tip.x() - direction * 8, tip.y() + 4.5)});
}

void cross(QPainter& painter, const QPointF& c, const QColor& ink)
{
	painter.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap));
	painter.drawLine(c + QPointF(-5, -5), c + QPointF(5, 5));
	painter.drawLine(c + QPointF(-5, 5), c + QPointF(5, -5));
}

void lane(QPainter& painter, qreal from, qreal to, qreal y, const QColor& ink, bool dashed)
{
	QPen pen(ink, 2.2, dashed ? Qt::DashLine : Qt::SolidLine, Qt::FlatCap);
	if (dashed) pen.setDashPattern({3, 3});
	painter.setPen(pen);
	painter.drawLine(QPointF(from, y), QPointF(to, y));
}

}

Qdc::ConnectionDiagram::ConnectionDiagram(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("connectionDiagram"));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	refresh();
}

QSize Qdc::ConnectionDiagram::sizeHint() const
{
	return QSize(520, DIAGRAM_HEIGHT);
}

QSize Qdc::ConnectionDiagram::minimumSizeHint() const
{
	return QSize(380, DIAGRAM_HEIGHT);
}

void Qdc::ConnectionDiagram::setMode(NetworkMode mode, bool upnp)
{
	m_mode = mode;
	m_upnp = upnp;
	refresh();
}

void Qdc::ConnectionDiagram::setPort(quint16 port)
{
	m_port = port;
	refresh();
}

void Qdc::ConnectionDiagram::setVerdict(const ReachabilityVerdict& verdict)
{
	if (!verdict.ran) return;
	m_verdicts[verdict.ipv6 ? 1 : 0] = verdict;
	m_checking = false;
	refresh();
}

void Qdc::ConnectionDiagram::setChecking(bool checking)
{
	m_checking = checking;
	refresh();
}

Qdc::ConnectionDiagram::Inbound Qdc::ConnectionDiagram::inbound() const
{
	if (m_mode == NetworkMode::Passive || m_mode == NetworkMode::Tor) return Inbound::Refused;
	if (m_checking) return Inbound::Checking;

	bool blocked = false;
	for (const ReachabilityVerdict& verdict : m_verdicts)
	{
		if (!verdict.ran || verdict.addressOnly) continue;
		if (verdict.tcpReached == ReachabilityReach::Reached || verdict.mode == ReachabilityMode::Active)
			return Inbound::Open;
		if (verdict.tcpReached == ReachabilityReach::Blocked || verdict.mode == ReachabilityMode::Passive)
			blocked = true;
	}
	return blocked ? Inbound::Blocked : Inbound::Unchecked;
}

QString Qdc::ConnectionDiagram::routerLine() const
{
	const QString port = m_port ? QString::number(m_port) : tr("the port");
	if (m_mode == NetworkMode::Passive || m_mode == NetworkMode::Tor) return tr("Forwards nothing");
	if (m_mode == NetworkMode::Automatic) return tr("Asked to forward %1").arg(port);
	return m_upnp ? tr("Asked to forward %1").arg(port) : tr("Forward %1 here yourself").arg(port);
}

QString Qdc::ConnectionDiagram::summary() const
{
	const QString port = m_port ? QString::number(m_port) : tr("your port");
	switch (inbound())
	{
	case Inbound::Open:
		return tr("You connect out to hubs and users, and they can connect in to port %1.").arg(port);
	case Inbound::Blocked:
		return tr("You connect out, but nothing from outside reached port %1: the router or a "
		          "firewall stops it, so transfers with passive users do not work.").arg(port);
	case Inbound::Checking:
		return tr("You connect out. Checking whether others can connect in to port %1...").arg(port);
	case Inbound::Refused:
		if (m_mode == NetworkMode::Tor)
			return tr("You connect out through Tor: hubs and users see a Tor relay's address, not yours. "
			          "Users who also use Tor connect in to your onion address; with other passive "
			          "users, transfers do not work.");
		return tr("You only connect out. Nobody can connect in, so transfers with other "
		          "passive users do not work.");
	case Inbound::Unchecked:
		break;
	}
	return tr("You connect out to hubs and users. Whether they can connect in to port %1 has "
	          "not been checked.").arg(port);
}

void Qdc::ConnectionDiagram::refresh()
{
	setAccessibleDescription(summary());
	update();
	emit changed();
}

void Qdc::ConnectionDiagram::changeEvent(QEvent* event)
{
	if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
	QWidget::changeEvent(event);
}

void Qdc::ConnectionDiagram::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const Theme& t = theme();

	const qreal width = rect().width();
	const qreal xs[3] = {width * 0.13, width * 0.5, width * 0.87};
	const qreal cy = NODE_TOP + NODE_HEIGHT / 2.0;
	const qreal outY = cy - 9;
	const qreal inY = cy + 9;
	const qreal half = NODE_WIDTH / 2.0;

	const Inbound in = inbound();
	const QColor inInk = in == Inbound::Open ? t.success : in == Inbound::Blocked ? t.danger : t.contentMuted;

	/* Out: always, from this computer through the router. */
	lane(painter, xs[0] + half, xs[2] - half - 2, outY, t.success, false);
	arrowHead(painter, QPointF(xs[2] - half - 2, outY), 1, t.success);

	/* In: as far as it gets. */
	switch (in)
	{
	case Inbound::Open:
		lane(painter, xs[2] - half, xs[0] + half + 2, inY, inInk, false);
		arrowHead(painter, QPointF(xs[0] + half + 2, inY), -1, inInk);
		break;
	case Inbound::Blocked:
		lane(painter, xs[2] - half, xs[1] + half + 10, inY, inInk, true);
		break;
	case Inbound::Refused:
		lane(painter, xs[2] - half, xs[0] + half + 10, inY, inInk, true);
		break;
	case Inbound::Unchecked:
	case Inbound::Checking:
		lane(painter, xs[2] - half, xs[0] + half + 2, inY, inInk, true);
		arrowHead(painter, QPointF(xs[0] + half + 2, inY), -1, inInk);
		break;
	}

	const QString nodeTitles[3] = {tr("This computer"), tr("Router"), tr("Internet")};
	QString publicAddress;
	for (const ReachabilityVerdict& verdict : m_verdicts)
		if (publicAddress.isEmpty() && verdict.ran) publicAddress = verdict.publicAddress;
	const QString nodeLines[3] = {
		m_mode == NetworkMode::Tor ? tr("Connects out through Tor")
		: m_mode == NetworkMode::Passive ? tr("Connects out only")
			: m_port ? tr("Port %1").arg(m_port) : tr("Not listening"),
		routerLine(),
		publicAddress.isEmpty() ? tr("Hubs and other users") : tr("Seen as %1").arg(publicAddress),
	};

	const QFont base = font();
	const QFont bold = scaled(base, 0, true);
	const QFont small = scaled(base, -1);
	const qreal column = width * 0.32;

	for (int n = 0; n < 3; ++n)
	{
		const QRectF node(xs[n] - half, NODE_TOP, NODE_WIDTH, NODE_HEIGHT);
		painter.setPen(QPen(t.border, 1));
		painter.setBrush(t.contentAlt);
		painter.drawRoundedRect(node, t.radiusLarge, t.radiusLarge);

		const QPointF c = node.center();
		if (n == 0) drawComputer(painter, c, t.contentText);
		else if (n == 1) drawRouter(painter, c, t.contentText);
		else drawGlobe(painter, c, t.accent);

		const QRectF label(xs[n] - column / 2, node.bottom() + 6, column, 20);
		painter.setFont(bold);
		painter.setPen(t.contentText);
		painter.drawText(label, Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip, nodeTitles[n]);

		painter.setFont(small);
		painter.setPen(t.contentMuted);
		const QRectF line(label.left(), label.bottom(), column, 20);
		painter.drawText(line, Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip,
		                 QFontMetricsF(small).elidedText(nodeLines[n], Qt::ElideMiddle, column));
	}

	if (in == Inbound::Blocked) cross(painter, QPointF(xs[1] + half + 6, inY), t.danger);
	if (in == Inbound::Refused) cross(painter, QPointF(xs[0] + half + 6, inY), t.contentMuted);

	/* What each lane is, in the gap between the router and the internet. */
	const QString inWord = in == Inbound::Open ? tr("others connect in")
		: in == Inbound::Blocked ? tr("blocked")
		: in == Inbound::Refused ? tr("not accepted")
		: in == Inbound::Checking ? tr("checking...")
		: tr("not checked");
	const QRectF gap(xs[1] + half + 4, 0, xs[2] - xs[1] - 2 * half - 8, 0);
	painter.setFont(small);
	const QFontMetricsF metrics(small);
	painter.setPen(t.contentMuted);
	painter.drawText(QRectF(gap.left(), outY - 4 - metrics.height(), gap.width(), metrics.height()),
	                 Qt::AlignHCenter | Qt::AlignBottom | Qt::TextDontClip, metrics.elidedText(tr("you connect out"), Qt::ElideRight, gap.width()));
	painter.setPen(in == Inbound::Open ? t.contentMuted : inInk == t.danger ? t.danger : t.contentMuted);
	painter.drawText(QRectF(gap.left(), inY + 4, gap.width(), metrics.height()),
	                 Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip, metrics.elidedText(inWord, Qt::ElideRight, gap.width()));
}

Qdc::ChoicePicture Qdc::connectionPicture(NetworkMode mode)
{
	return [mode](QPainter& painter, const QRectF& box, const Theme& t) {
		const QPointF c = box.center();
		const QPointF computer(c.x() - 44, c.y() + 2);
		const QPointF globe(c.x() + 44, c.y() + 2);
		const qreal from = computer.x() + 20;
		const qreal to = globe.x() - 18;

		drawComputer(painter, computer, t.contentText);
		drawGlobe(painter, globe, t.accent);

		lane(painter, from, to - 2, c.y() - 3, t.success, false);
		arrowHead(painter, QPointF(to, c.y() - 3), 1, t.success);

		if (mode == NetworkMode::Passive || mode == NetworkMode::Tor)
		{
			lane(painter, to, from + 12, c.y() + 7, t.contentMuted, true);
			cross(painter, QPointF(from + 6, c.y() + 7), t.contentMuted);
			if (mode == NetworkMode::Passive) return;

			/* Layers, one inside the other: an onion. */
			const QPointF mark(c.x(), box.top() + 6);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(t.accent, 1.4));
			for (const qreal r : {7.0, 4.6, 2.2}) painter.drawEllipse(mark, r * 0.8, r);
			return;
		}

		lane(painter, to, from + 2, c.y() + 7, t.success, false);
		arrowHead(painter, QPointF(from, c.y() + 7), -1, t.success);

		const QPointF mark(c.x(), box.top() + 6);
		if (mode == NetworkMode::Automatic)
		{
			/* A spark: it is done for you. */
			painter.setPen(Qt::NoPen);
			painter.setBrush(t.star);
			QPainterPath spark;
			spark.moveTo(mark + QPointF(0, -6));
			spark.quadTo(mark, mark + QPointF(6, 0));
			spark.quadTo(mark, mark + QPointF(0, 6));
			spark.quadTo(mark, mark + QPointF(-6, 0));
			spark.quadTo(mark, mark + QPointF(0, -6));
			painter.drawPath(spark);
		}
		else
		{
			/* Two sliders: you set it. */
			painter.setPen(QPen(t.contentMuted, 1.5, Qt::SolidLine, Qt::RoundCap));
			painter.drawLine(mark + QPointF(-9, -3), mark + QPointF(9, -3));
			painter.drawLine(mark + QPointF(-9, 3), mark + QPointF(9, 3));
			painter.setPen(Qt::NoPen);
			painter.setBrush(t.accent);
			painter.drawEllipse(mark + QPointF(-3, -3), 2.6, 2.6);
			painter.drawEllipse(mark + QPointF(4, 3), 2.6, 2.6);
		}
	};
}
