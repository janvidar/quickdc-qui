/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "chatfeed.h"

#include "chatmodel.h"
#include "picture.h"
#include "richtext.h"
#include "theme.h"

#include <QAbstractTextDocumentLayout>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QElapsedTimer>
#include <QMovie>
#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyle>
#include <QClipboard>
#include <QMenu>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QtMath>

namespace {

constexpr int MARGIN_X = 12;
constexpr int MARGIN_Y = 4;

/** How near the bottom still counts as following the tail, in pixels. */
constexpr int TAIL_SLACK = 24;

/** How often to look for animations nobody is watching, and how patient to be. */
constexpr int IDLE_CHECK_MS = 1000;
constexpr int IDLE_AFTER_MS = 2000;

/**
 * What a speaker's name is linked to.
 *
 * The name is written as an anchor purely so that the laid-out document can be
 * asked what is under the pointer - the row already carries the whole record, so
 * nothing has to be read back out of the address. It is not a link and must not
 * behave like one: RichText::isLinkable() refuses a URL with no host, which is
 * what keeps a click on a name from reaching the desktop and what stops any
 * message from producing one of these, since only a linkable address is ever
 * rendered as an anchor in the first place.
 */
const QString USER_SCHEME = QStringLiteral("qdc-user:");

/* What a folded row's chevron is linked to, and an opened one's: like USER_SCHEME, found and never followed out. */
const QString EXPAND_SCHEME = QStringLiteral("qdc-expand:");
const QString COLLAPSE_SCHEME = QStringLiteral("qdc-collapse:");

/**
 * A chevron, pointing down to open or up to fold, drawn rather than typed: few fonts
 * have U+2304 and U+2303, and one that lacks them draws a box.
 */
QImage chevron(bool down, const QColor& colour, const QFontMetricsF& metrics, qreal ratio)
{
	const QSizeF size(metrics.averageCharWidth() * 1.8, metrics.ascent());
	QImage image((size * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(ratio);
	image.fill(Qt::transparent);

	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(QPen(colour, qMax<qreal>(1.2, metrics.height() / 11.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

	const qreal half = size.height() * 0.18;
	const qreal middle = size.height() * 0.6;
	const qreal left = size.width() * 0.2;
	const qreal right = size.width() * 0.8;
	const qreal tip = down ? middle + half : middle - half;
	const qreal ends = down ? middle - half : middle + half;
	const QPointF points[] = {{left, ends}, {size.width() / 2, tip}, {right, ends}};
	painter.drawPolyline(points, 3);

	return image;
}

/**
 * A stable colour for a nickname.
 *
 * Hashed rather than assigned, so the same person is the same colour in every
 * conversation and across restarts. The hue is free, but the saturation and
 * lightness are pinned to a band that stays legible on both a light and a dark
 * background - which is why this does not simply take a random QColor.
 */
QColor nick_colour(const QString& nick, bool darkBackground)
{
	const uint hash = qHash(nick, 0x9e3779b9);
	const int hue = static_cast<int>(hash % 360);

	return darkBackground ? QColor::fromHsl(hue, 160, 168)
	                      : QColor::fromHsl(hue, 150, 92);
}

/** The markup colours, taken from the theme rather than mixed here. */
Qdc::RichText::RenderColours markup_colours()
{
	const Qdc::Theme& current = Qdc::theme();

	Qdc::RichText::RenderColours colours;
	colours.code = current.contentText;
	colours.codeBack = current.contentAlt;
	colours.quote = current.contentMuted;
	colours.quoteBar = current.border;
	colours.link = current.accent;

	colours.chip = current.contentText;
	colours.chipBack = current.contentAlt;

	return colours;
}

}

/**
 * One row's wrapped rich text, plus what it was wrapped to.
 *
 * A QTextDocument rather than a hand-rolled QTextLayout: the line has several
 * runs with different colours and weights, and a document is the cheapest way to
 * get wrapping, bidi and font fallback all behaving correctly.
 */
class Qdc::ChatDelegate::Layout {

public:
	Layout(const ChatMessage& message, int width, const QFont& font,
	       const QPalette& palette, bool darkBackground,
	       const std::function<RichText::LocalMedia(const QString&)>& media,
	       bool folded = false, int more = 0, bool foldable = false)
	{
		document.setDefaultFont(font);
		document.setDocumentMargin(0.0);

		QTextOption wrapping = document.defaultTextOption();
		wrapping.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
		document.setDefaultTextOption(wrapping);

		const QColor stamp = palette.color(QPalette::PlaceholderText);

		/*
		 * The date as well, for anything not from today. A conversation put back
		 * from disk can reach weeks into the past, and an hour and a minute on
		 * their own would file last Tuesday's line among this morning's.
		 */
		const QString time = message.received.date() == QDate::currentDate()
			? message.received.toString(QStringLiteral("HH:mm"))
			: message.received.toString(QStringLiteral("d MMM HH:mm"));

		/*
		 * Where the message text starts, measured rather than guessed: the
		 * timestamp is in the body font and the name is bold, so the two have to be
		 * measured with the fonts they are drawn in.
		 */
		QFont speakerFont = font;
		speakerFont.setBold(!message.action);
		speakerFont.setItalic(message.action);

		options.colours = markup_colours();

		/*
		 * The size a heading is scaled from. QFontInfo rather than the font itself, so a
		 * font that was given a pixel size still yields the points it resolves to.
		 */
		options.fontPointSize = QFontInfo(font).pointSizeF();

		options.prefix = QStringLiteral("<span style=\"color:%1\">%2</span> ")
			.arg(stamp.name(), time.toHtmlEscaped());

		qreal indent = QFontMetricsF(font).horizontalAdvance(time + QLatin1Char(' '));

		if (message.fromHub.isEmpty())
		{
			/*
			 * An operator speaks in the operator colour rather than in one of
			 * their own, which is the ink the user list gives them as well.
			 *
			 * Colour means who is speaking everywhere else in the feed, and this
			 * is the one place it means what they are instead: somebody who can
			 * kick, ban and redirect is worth recognising as one the moment they
			 * say something, and two operators being the same colour costs
			 * little when their names are written out beside it.
			 *
			 * Taken from the line rather than looked up, so a message keeps the
			 * standing its sender had when they sent it - the user list is what
			 * says who holds it now.
			 */
			const QColor ink = message.from.op
				? theme().presenceOperator
				: nick_colour(message.from.nick, darkBackground);

			/*
			 * One value for the name, because it is both drawn and measured: the
			 * hanging indent below is the width of exactly these glyphs, and measuring
			 * it from the nickname as it arrived would be measuring characters that
			 * were never drawn - so every line after the first would sit wrong by
			 * however much a stranger put in their name.
			 *
			 * The colour above and the address below stay on the name as it arrived.
			 * Neither is drawn: one is a hash that has to give the same person the same
			 * colour in every conversation, and the other is only ever asked what
			 * scheme it has.
			 */
			const QString speaker = RichText::displayText(message.from.nick);

			const QString nick = speaker.toHtmlEscaped();

			/*
			 * Linked so that the layout can be asked whether the pointer is on the
			 * name; see USER_SCHEME. The colour and the absence of an underline are
			 * said inline because an anchor is otherwise drawn as the palette's link,
			 * and this must look exactly as it did.
			 */
			const QString href = QString::fromLatin1(
				QUrl::toPercentEncoding(message.from.nick));

			const QString named = QStringLiteral(
				"<a href=\"%1%2\" style=\"color:%3; text-decoration:none\">%4</a>")
				.arg(USER_SCHEME, href, ink.name(), nick);

			/*
			 * A "/me" line puts the name inside the sentence rather than before it, so
			 * it is set in the same italic as the words that follow it.
			 */
			options.prefix += message.action
				? QStringLiteral("<span style=\"font-style:italic\">%1</span> ")
					.arg(named)
				: QStringLiteral("<b>%1</b> ").arg(named);

			indent += QFontMetricsF(speakerFont)
				.horizontalAdvance(speaker + QLatin1Char(' '));

			options.italic = message.action;
		}
		else
		{
			/*
			 * A line the hub generated rather than a person: no name in front of it,
			 * and on a band of its own so it does not read as somebody speaking. The
			 * band is painted by the delegate rather than written into the document,
			 * which can only put a colour behind the glyphs.
			 *
			 * Italic is left to mean what it means everywhere else - an action - now
			 * that the band is what tells a notice apart.
			 */
			options.body = theme().noticeText;
			options.italic = message.action;
			notice = true;
		}

		options.indent = static_cast<int>(qRound(indent));

		/* Somebody not to be bothered by: still said, but quieter than everyone else. */
		const QColor muted = theme().contentMuted;
		if (message.suppressed) options.body = muted;

		/*
		 * Folded to its first words and a link to the rest - and to however many more
		 * lines of theirs followed it. Plain text whatever the line was, since its
		 * formatting, pictures included, is what folding it is meant to keep out of the way.
		 */
		if (folded)
		{
			const QString count = more > 0 ? QObject::tr("%n more", "", more) : QString();

			/* As much of the first line as fits beside the chevron, so that it is one line. */
			const QString plain = message.richText ? RichText::toPlainText(message.text) : message.text;
			const QString first = RichText::displayText(plain.trimmed().section(QLatin1Char('\n'), 0, 0).simplified());
			const QFontMetricsF metrics(font);
			const qreal toggle = metrics.averageCharWidth() * 1.8 + metrics.horizontalAdvance(QStringLiteral("  %1  ").arg(count));
			const qreal room = width - options.indent - toggle;
			QString fits = metrics.elidedText(first, Qt::ElideRight, qMax<qreal>(room, metrics.averageCharWidth() * 8));
			if (fits == first && plain.trimmed().contains(QLatin1Char('\n'))) fits += QStringLiteral("\u2026");

			document.setHtml(QStringLiteral("<div style=\"margin-left:%1px; text-indent:-%1px;\">%2"
			                                "<span style=\"color:%3\">%4</span></div>")
				.arg(options.indent).arg(options.prefix, muted.name(), fits.toHtmlEscaped()));
			appendToggle(true, count, font, palette);
			document.setTextWidth(width);
			return;
		}

		/*
		 * A picture gets the text column, and no more height than a message can carry
		 * without pushing everything else off the screen.
		 */
		options.mediaWidth = qMax(0, width - options.indent);

		/*
		 * Resolved here, and the image handed to the document rather than named to it:
		 * a document left to fetch its own resources decides for itself what to open,
		 * and only files this client already has may be drawn.
		 */
		if (media)
		{
			options.media = [this, &media](const QString& tth) {
				const RichText::LocalMedia here = media(tth);
				if (here.isValid()) pictures.append(here);

				return here;
			};
		}

		/*
		 * Only a message that said it is markdown is read as markdown. Without the flag
		 * the text is literal, so somebody's asterisks stay asterisks.
		 */
		const QString html = message.richText
			? RichText::renderMarkdown(message.text, options)
			: RichText::renderPlain(message.text, options);

		for (const RichText::LocalMedia& picture : pictures)
		{
			/*
			 * An animation is driven rather than read: QMovie hands over one frame at a
			 * time, and each frame replaces the document's picture. Held here so it dies
			 * with the row's layout.
			 */
			QImageReader reader;
			readPicture(reader, picture.path);
			if (reader.supportsAnimation() && reader.imageCount() > 1)
			{
				QMovie* movie = new QMovie(picture.path, reader.format());
				movie->setCacheMode(QMovie::CacheAll);
				movie->setScaledSize(displaySize(picture));

				movies.append(movie);
				continue;
			}

			/*
			 * Read at the size it will be drawn at, so a photograph from a camera is
			 * not held in memory at full resolution for every row on screen.
			 */
			reader.setAutoTransform(true);
			reader.setScaledSize(displaySize(picture));

			const QImage image = reader.read();
			if (image.isNull()) continue;

			document.addResource(QTextDocument::ImageResource,
			                     QUrl(picture.path), image);
		}

		document.setHtml(html);
		if (foldable) appendToggle(false, QString(), font, palette);
		document.setTextWidth(width);
	}

	/**
	 * The chevron at the end of the row, and beside it 'label', linked to opening the row
	 * or to folding it again. Where it starts is kept, so that copying leaves it out.
	 */
	void appendToggle(bool down, const QString& label, const QFont& font, const QPalette& palette)
	{
		const QColor link = palette.color(QPalette::Link);
		const QString href = down ? EXPAND_SCHEME : COLLAPSE_SCHEME;
		const QString name = down ? QStringLiteral("qdc-chevron:down") : QStringLiteral("qdc-chevron:up");
		const QFontMetricsF metrics(font);
		const QImage image = chevron(down, link, metrics, qApp->devicePixelRatio());
		document.addResource(QTextDocument::ImageResource, QUrl(name), image);

		QTextCursor cursor(&document);
		cursor.movePosition(QTextCursor::End);
		toggleAt = cursor.position();
		cursor.insertText(QStringLiteral(" "), QTextCharFormat());

		QTextImageFormat picture;
		picture.setName(name);
		picture.setWidth(image.deviceIndependentSize().width());
		picture.setHeight(image.deviceIndependentSize().height());
		picture.setVerticalAlignment(QTextCharFormat::AlignBaseline);
		picture.setAnchor(true);
		picture.setAnchorHref(href);
		picture.setToolTip(down ? QObject::tr("Show all") : QObject::tr("Fold"));
		cursor.insertImage(picture);

		if (label.isEmpty()) return;

		QTextCharFormat text;
		text.setForeground(link);
		text.setAnchor(true);
		text.setAnchorHref(href);
		cursor.insertText(QStringLiteral(" ") + label, text);
	}

	~Layout()
	{
		qDeleteAll(movies);
	}

	/**
	 * How big a picture is drawn: the text column at most, and no taller than the cap.
	 *
	 * Both dimensions are worked out here rather than left to the layout, so a still and
	 * an animation of the same picture are the same size and the aspect ratio survives.
	 */
	QSize displaySize(const RichText::LocalMedia& picture) const
	{
		QSize shown = picture.size;
		const int room = options.mediaWidth;

		if (room > 0 && shown.width() > room)
			shown = QSize(room, shown.height() * room / shown.width());

		if (options.mediaHeight > 0 && shown.height() > options.mediaHeight)
		{
			shown = QSize(shown.width() * options.mediaHeight / shown.height(),
			              options.mediaHeight);
		}

		return QSize(qMax(1, shown.width()), qMax(1, shown.height()));
	}

	QTextDocument document;

	/** The pictures this row draws, kept so they can be loaded before the html is set. */
	QList<RichText::LocalMedia> pictures;

	/** One per animated picture, each feeding its frames into the document. */
	QList<QMovie*> movies;

	/** When this row was last drawn; see ChatDelegate's idle timer. */
	QElapsedTimer painted;

	/** Kept because displaySize() needs the room a picture may have. */
	RichText::RenderOptions options;

	/** A line the hub wrote, which paint() puts a band behind. */
	bool notice = false;

	/** Where the chevron to open or fold the row starts, or -1 if there is none. */
	int toggleAt = -1;
};

bool Qdc::operator==(const FeedPos& left, const FeedPos& right)
{
	return left.row == right.row && left.offset == right.offset;
}

bool Qdc::operator<(const FeedPos& left, const FeedPos& right)
{
	if (left.row != right.row) return left.row < right.row;
	return left.offset < right.offset;
}

Qdc::ChatDelegate::~ChatDelegate()
{
	qDeleteAll(m_cache);
}

Qdc::ChatDelegate::ChatDelegate(QObject* parent)
	: QStyledItemDelegate(parent)
	, m_idle(new QTimer(this))
{
	/*
	 * Every row is measured, so an animation exists for every one in the backlog whether
	 * or not it is on screen. Being painted is the only sign that a row is visible, so
	 * anything that has not been painted lately is stopped until it is again.
	 */
	m_idle->setInterval(IDLE_CHECK_MS);
	connect(m_idle, &QTimer::timeout, this, [this] {
		bool anyRunning = false;

		for (Layout* layout : m_cache)
		{
			const bool seen = layout->painted.isValid()
				&& layout->painted.elapsed() < IDLE_AFTER_MS;

			for (QMovie* movie : layout->movies)
			{
				if (seen && movie->state() != QMovie::Running) movie->start();
				else if (!seen && movie->state() == QMovie::Running) movie->setPaused(true);

				anyRunning = anyRunning || seen;
			}
		}

		if (!anyRunning) m_idle->stop();
	});
}

void Qdc::ChatDelegate::setMediaResolver(
	std::function<RichText::LocalMedia(const QString& tth)> media)
{
	m_media = std::move(media);
	invalidateLayout();
}

void Qdc::ChatDelegate::invalidateRow(int row)
{
	delete m_cache.take(row);
}

void Qdc::ChatDelegate::invalidateLayout()
{
	qDeleteAll(m_cache);
	m_cache.clear();
	m_cachedWidth = -1;
}

const Qdc::ChatDelegate::Layout& Qdc::ChatDelegate::layoutFor(
	const QModelIndex& index, int width, const QStyleOptionViewItem& option) const
{
	if (width != m_cachedWidth)
	{
		qDeleteAll(m_cache);
		m_cache.clear();
		m_cachedWidth = width;
	}

	if (Layout* cached = m_cache.value(index.row(), nullptr)) return *cached;

	const ChatMessage message =
		index.data(ChatModel::MessageRole).value<ChatMessage>();

	/*
	 * Which way round the palette is, decided from the window colour rather than
	 * a setting: the nick colours have to stay legible on whichever it is, and
	 * nothing else here knows the theme.
	 */
	const QColor background = option.palette.color(QPalette::Base);
	const bool dark = background.lightness() < 128;

	Layout* layout = new Layout(message, width, option.font, option.palette, dark, m_media,
	                            index.data(ChatModel::FoldedRole).toBool(),
	                            index.data(ChatModel::MoreRole).toInt(),
	                            index.data(ChatModel::FoldableRole).toBool());
	m_cache.insert(index.row(), layout);

	for (int n = 0; n < layout->movies.size(); ++n)
	{
		QMovie* movie = layout->movies.at(n);
		const QString path = layout->pictures.at(n).path;

		connect(movie, &QMovie::frameChanged, this, [this, layout, movie, path] {
			/*
			 * The frame becomes the document's picture. markContentsDirty() is what
			 * makes the document look at the resource again rather than draw the copy
			 * it laid out.
			 */
			layout->document.addResource(QTextDocument::ImageResource, QUrl(path),
			                             movie->currentPixmap().toImage());
			layout->document.markContentsDirty(0, layout->document.characterCount());

			/* Whichever row this layout belongs to; the cache is keyed by row. */
			for (auto one = m_cache.constBegin(); one != m_cache.constEnd(); ++one)
			{
				if (one.value() != layout) continue;

				emit rowNeedsRepaint(one.key());
				break;
			}
		});

		/*
		 * Looped, whatever the file says. A picture sent in conversation is meant to
		 * keep moving; one that stops after three turns looks broken.
		 */
		connect(movie, &QMovie::finished, movie, [movie] { movie->start(); });
	}

	return *layout;
}

void Qdc::ChatDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const
{
	QStyleOptionViewItem adjusted = option;
	initStyleOption(&adjusted, index);

	/* The style draws selection and hover; the text is ours. */
	adjusted.text.clear();

	QStyle* style = adjusted.widget ? adjusted.widget->style() : nullptr;
	if (style)
	{
		style->drawControl(QStyle::CE_ItemViewItem, &adjusted, painter,
		                   adjusted.widget);
	}

	const int width = option.rect.width() - 2 * MARGIN_X;
	if (width <= 0) return;

	const Layout& layout = layoutFor(index, width, option);

	/*
	 * The band behind a hub notice, drawn over the style's own background and under the
	 * text. Not while the row is selected: the selection the style just drew is the
	 * answer to where the pointer is, and a band over it would hide it.
	 */
	if (layout.notice && !(option.state & QStyle::State_Selected))
	{
		const Theme& current = theme();

		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(Qt::NoPen);
		painter->setBrush(current.notice);
		painter->drawRoundedRect(
			QRectF(option.rect.adjusted(MARGIN_X / 2, 1, -MARGIN_X / 2, -1)),
			current.radiusSmall, current.radiusSmall);
		painter->restore();
	}

	/* Painted means visible, which is what decides whether an animation runs. */
	Layout& seen = const_cast<Layout&>(layout);
	seen.painted.restart();

	for (QMovie* movie : seen.movies)
	{
		if (movie->state() != QMovie::Running) movie->start();
		if (!m_idle->isActive()) m_idle->start();
	}

	painter->save();
	painter->translate(option.rect.left() + MARGIN_X, option.rect.top() + MARGIN_Y);

	QAbstractTextDocumentLayout::PaintContext context;
	context.palette = option.palette;

	const int last = layout.document.characterCount() - 1;

	int from = 0;
	int to = 0;

	if (index.row() >= m_from.row && index.row() <= m_to.row)
	{
		from = (index.row() == m_from.row) ? qBound(0, m_from.offset, last) : 0;
		to = (index.row() == m_to.row) ? qBound(0, m_to.offset, last) : last;
	}

	if (to > from)
	{
		/*
		 * The background alone, with every ink left as it was. A selection in a text
		 * box sets the foreground too, but this feed says who is speaking and what
		 * kind of line it is in colour - a name, an operator, a link, a hub notice -
		 * and painting over all of it would take that away for the one message
		 * somebody happens to be copying.
		 */
		QAbstractTextDocumentLayout::Selection highlight;

		highlight.cursor = QTextCursor(&const_cast<Layout&>(layout).document);
		highlight.cursor.setPosition(from);
		highlight.cursor.setPosition(to, QTextCursor::KeepAnchor);
		highlight.format.setBackground(theme().selection);

		context.selections.append(highlight);
	}

	layout.document.documentLayout()->draw(painter, context);
	painter->restore();
}

QSize Qdc::ChatDelegate::sizeHint(const QStyleOptionViewItem& option,
                                  const QModelIndex& index) const
{
	const int width = option.rect.width() - 2 * MARGIN_X;

	/*
	 * QListView asks before it has a width to offer, on the very first layout.
	 * A single line's worth is enough to get the pass started; the real height
	 * follows once the viewport is sized and invalidateLayout() has run.
	 */
	if (width <= 0)
	{
		return QSize(0, QFontMetrics(option.font).height() + 2 * MARGIN_Y);
	}

	const Layout& layout = layoutFor(index, width, option);

	return QSize(option.rect.width(),
	             qCeil(layout.document.size().height()) + 2 * MARGIN_Y);
}

QString Qdc::ChatDelegate::anchorAt(const QModelIndex& index,
                                   const QStyleOptionViewItem& option,
                                   const QPoint& point) const
{
	const int width = option.rect.width() - 2 * MARGIN_X;
	if (width <= 0) return QString();

	const Layout& layout = layoutFor(index, width, option);

	/* Into the document's own coordinates, which start where paint() translated to. */
	const QPointF inside = QPointF(point) - QPointF(option.rect.left() + MARGIN_X,
	                                                option.rect.top() + MARGIN_Y);

	if (inside.x() < 0.0 || inside.y() < 0.0) return QString();

	return layout.document.documentLayout()->anchorAt(inside);
}

int Qdc::ChatDelegate::characterAt(const QModelIndex& index,
                                   const QStyleOptionViewItem& option,
                                   const QPoint& point) const
{
	const int width = option.rect.width() - 2 * MARGIN_X;
	if (width <= 0) return -1;

	const Layout& layout = layoutFor(index, width, option);

	/* Into the document's own coordinates, as anchorAt() does. */
	const QPointF inside = QPointF(point) - QPointF(option.rect.left() + MARGIN_X,
	                                                option.rect.top() + MARGIN_Y);

	/*
	 * Fuzzy, so a point beside the text answers with the end of the nearest line
	 * rather than with nothing. Unlike anchorAt() the coordinates are not rejected
	 * for being negative: a drag that has gone above this row wants its start.
	 */
	return layout.document.documentLayout()->hitTest(inside, Qt::FuzzyHit);
}

QString Qdc::ChatDelegate::plainText(const QModelIndex& index,
                                     const QStyleOptionViewItem& option) const
{
	const int width = option.rect.width() - 2 * MARGIN_X;
	if (width <= 0) return QString();

	const Layout& layout = layoutFor(index, width, option);
	const QString text = layout.document.toPlainText();
	return layout.toggleAt >= 0 ? text.left(layout.toggleAt) : text;
}

void Qdc::ChatDelegate::setSelection(const FeedPos& from, const FeedPos& to)
{
	m_from = from;
	m_to = to;
}

void Qdc::ChatFeed::setTopInset(int height)
{
	if (viewportMargins().top() == height) return;
	setViewportMargins(0, height, 0, 0);
}

Qdc::ChatFeed::ChatFeed(QWidget* parent)
	: QListView(parent)
	, m_delegate(new ChatDelegate(this))
{
	setItemDelegate(m_delegate);

	/* Heights differ per row, so the view must measure rather than assume. */
	setUniformItemSizes(false);

	/*
	 * A row at a time is not what somebody copying out of a chat wants - the whole
	 * point is to take part of a line, or a few lines, without their timestamps. So
	 * the view selects nothing and the text selection below is what a drag does; two
	 * kinds of selection over the same rows would fight for the same drag.
	 */
	setSelectionMode(QAbstractItemView::NoSelection);
	setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setFrameShape(QFrame::NoFrame);
	setWordWrap(true);
	setAccessibleName(tr("Messages"));

	/* So that a link can show a hand before it is pressed. */
	viewport()->setMouseTracking(true);

	connect(m_delegate, &ChatDelegate::rowNeedsRepaint, this, &ChatFeed::repaintRow);
}

int Qdc::ChatFeed::lengthOf(int row) const
{
	if (!model() || row < 0 || row >= model()->rowCount()) return 0;

	const QModelIndex index = model()->index(row, 0);

	QStyleOptionViewItem option;
	initViewItemOption(&option);
	option.rect = visualRect(index);

	return static_cast<int>(m_delegate->plainText(index, option).length());
}

Qdc::FeedPos Qdc::ChatFeed::positionAt(const QPoint& point) const
{
	if (!model() || model()->rowCount() == 0) return FeedPos();

	QModelIndex index = indexAt(point);

	/*
	 * Above or below every row, which is where a sweep spends much of its time. The
	 * nearest end is what was meant: dragging off the bottom selects to the last
	 * character rather than stopping at whichever row the pointer last crossed.
	 */
	if (!index.isValid())
	{
		const int rows = model()->rowCount();

		const QModelIndex first = model()->index(0, 0);
		if (point.y() < visualRect(first).top()) return FeedPos{0, 0};

		const int lastRow = rows - 1;
		return FeedPos{lastRow, lengthOf(lastRow)};
	}

	QStyleOptionViewItem option;
	initViewItemOption(&option);
	option.rect = visualRect(index);

	const int at = m_delegate->characterAt(index, option, point);
	if (at < 0) return FeedPos();

	return FeedPos{index.row(), at};
}

void Qdc::ChatFeed::applySelection()
{
	const bool backwards = m_cursor < m_anchor;

	const FeedPos from = backwards ? m_cursor : m_anchor;
	const FeedPos to = backwards ? m_anchor : m_cursor;

	m_delegate->setSelection(from, to);

	/*
	 * Every row it could touch, rather than working out which changed: a sweep is a
	 * handful of rows and the alternative is keeping the previous range to compare
	 * against, which is bookkeeping for nothing.
	 */
	viewport()->update();
}

bool Qdc::ChatFeed::hasSelectedText() const
{
	return !selectedText().isEmpty();
}

QString Qdc::ChatFeed::selectedText() const
{
	if (!m_anchor.isValid() || !m_cursor.isValid()) return QString();
	if (m_anchor == m_cursor) return QString();

	const bool backwards = m_cursor < m_anchor;

	const FeedPos from = backwards ? m_cursor : m_anchor;
	const FeedPos to = backwards ? m_anchor : m_cursor;

	QStringList lines;

	for (int row = from.row; row <= to.row && model() && row < model()->rowCount();
	     ++row)
	{
		const QModelIndex index = model()->index(row, 0);

		QStyleOptionViewItem option;
		initViewItemOption(&option);
		option.rect = visualRect(index);

		const QString text = m_delegate->plainText(index, option);

		const int start = (row == from.row) ? qBound(0, from.offset, int(text.length()))
		                                    : 0;

		const int end = (row == to.row) ? qBound(0, to.offset, int(text.length()))
		                                : static_cast<int>(text.length());

		if (end > start) lines.append(text.mid(start, end - start));
	}

	return lines.join(QLatin1Char('\n'));
}

void Qdc::ChatFeed::copySelection()
{
	const QString text = selectedText();
	if (text.isEmpty()) return;

	if (QClipboard* board = QGuiApplication::clipboard()) board->setText(text);
}

void Qdc::ChatFeed::selectAllText()
{
	if (!model() || model()->rowCount() == 0) return;

	const int lastRow = model()->rowCount() - 1;

	m_anchor = FeedPos{0, 0};
	m_cursor = FeedPos{lastRow, lengthOf(lastRow)};

	applySelection();
}

void Qdc::ChatFeed::clearSelection()
{
	m_anchor = FeedPos();
	m_cursor = FeedPos();

	m_delegate->setSelection(FeedPos(), FeedPos());
	viewport()->update();
}

void Qdc::ChatFeed::setModel(QAbstractItemModel* model)
{
	if (QAbstractItemModel* previous = QListView::model())
		previous->disconnect(this);

	QListView::setModel(model);
	if (!model) return;

	/*
	 * Sampled before the insertion, while the scrollbar still reflects where the
	 * view was, and acted on after - by which time the new rows have been laid
	 * out and there is something to scroll to.
	 */
	connect(model, &QAbstractItemModel::rowsAboutToBeInserted, this, [this] {
		m_wasAtBottom = isAtBottom();
	});

	connect(model, &QAbstractItemModel::rowsInserted,
	        this, &ChatFeed::onRowsInserted);

	/*
	 * Rows put in among others - a folded row opened - renumber those after them, and
	 * the delegate's layouts are kept by number; and a row whose line changed in place
	 * - one more folded into it - is laid out again.
	 */
	connect(model, &QAbstractItemModel::rowsInserted, this, [this, model](const QModelIndex&, int, int last) {
		if (last < model->rowCount() - 1)
		{
			m_delegate->invalidateLayout();
			scheduleDelayedItemsLayout();
			clearSelection();
		}
	});
	connect(model, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex& from, const QModelIndex& to) {
		for (int row = from.row(); row <= to.row(); ++row) m_delegate->invalidateRow(row);
		scheduleDelayedItemsLayout();
	});

	/*
	 * The delegate caches a laid out row against its row number, and trimming the
	 * backlog renumbers every row after the one that went - so without this the feed
	 * would go on measuring and painting each row with the layout of another.
	 */
	connect(model, &QAbstractItemModel::rowsRemoved, this, [this] {
		m_delegate->invalidateLayout();
		scheduleDelayedItemsLayout();

		/*
		 * A selection names its rows by number, and trimming the backlog renumbers
		 * every row after the one that went - so what was swept would silently become
		 * a sweep across different messages. Dropped rather than moved: the row it
		 * started on may be the one that has gone.
		 */
		clearSelection();
	});

	connect(model, &QAbstractItemModel::modelReset, this, [this] {
		m_delegate->invalidateLayout();
		scheduleDelayedItemsLayout();
		clearSelection();
	});
}

void Qdc::ChatFeed::setMediaResolver(
	std::function<RichText::LocalMedia(const QString& tth)> media)
{
	m_delegate->setMediaResolver(std::move(media));
	scheduleDelayedItemsLayout();
}

void Qdc::ChatFeed::repaintRow(int row)
{
	if (!model() || row < 0 || row >= model()->rowCount()) return;

	viewport()->update(visualRect(model()->index(row, 0)));
}

void Qdc::ChatFeed::refreshMedia()
{
	const bool wasAtBottom = isAtBottom();

	m_delegate->invalidateLayout();
	scheduleDelayedItemsLayout();

	/* A row that grows to fit a picture must not push the tail out of sight. */
	if (wasAtBottom)
	{
		QMetaObject::invokeMethod(this, &QListView::scrollToBottom,
		                          Qt::QueuedConnection);
	}
}

bool Qdc::ChatFeed::isAtBottom() const
{
	const QScrollBar* bar = verticalScrollBar();

	/*
	 * True while there is nothing to scroll, so an empty feed starts out
	 * following the tail rather than having to be scrolled to it once.
	 */
	if (!bar || bar->maximum() == 0) return true;

	return bar->value() >= bar->maximum() - TAIL_SLACK;
}

void Qdc::ChatFeed::onRowsInserted()
{
	if (!m_wasAtBottom) return;

	/*
	 * Deferred, because the rows have been inserted but the view has not yet
	 * measured them, so the scrollbar's maximum is still the old one.
	 */
	QMetaObject::invokeMethod(this, &QListView::scrollToBottom,
	                          Qt::QueuedConnection);
}

void Qdc::ChatFeed::resizeEvent(QResizeEvent* event)
{
	const bool wasAtBottom = isAtBottom();
	const bool widthChanged = event->oldSize().width() != event->size().width();

	QListView::resizeEvent(event);

	if (widthChanged)
	{
		/*
		 * Every row has to re-wrap, so the cached heights are all wrong and the
		 * view has to measure again.
		 */
		m_delegate->invalidateLayout();
		scheduleDelayedItemsLayout();
	}

	if (wasAtBottom)
	{
		QMetaObject::invokeMethod(this, &QListView::scrollToBottom,
		                          Qt::QueuedConnection);
	}
}

void Qdc::ChatFeed::changeEvent(QEvent* event)
{
	QListView::changeEvent(event);

	if (event->type() == QEvent::PaletteChange
	    || event->type() == QEvent::StyleChange
	    || event->type() == QEvent::FontChange)
	{
		m_delegate->invalidateLayout();
		scheduleDelayedItemsLayout();
	}
}

QString Qdc::ChatFeed::anchorAt(const QPoint& point) const
{
	const QModelIndex index = indexAt(point);
	if (!index.isValid()) return QString();

	QStyleOptionViewItem option;
	initViewItemOption(&option);
	option.rect = visualRect(index);

	return m_delegate->anchorAt(index, option, point);
}

void Qdc::ChatFeed::contextMenuEvent(QContextMenuEvent* event)
{
	const QPoint where = event->pos();

	if (!anchorAt(where).startsWith(USER_SCHEME))
	{
		/*
		 * Not over a name, so this is about the text. Offered as a menu as well as a
		 * shortcut because a selection nobody knows they can copy is no better than no
		 * selection at all.
		 */
		QMenu menu(this);

		QAction* copy = menu.addAction(tr("Copy"));
		copy->setShortcut(QKeySequence::Copy);
		copy->setEnabled(hasSelectedText());

		QAction* all = menu.addAction(tr("Select all"));
		all->setShortcut(QKeySequence::SelectAll);
		all->setEnabled(model() && model()->rowCount() > 0);

		event->accept();

		QAction* picked = menu.exec(viewport()->mapToGlobal(where));

		if (picked == copy) copySelection();
		else if (picked == all) selectAllText();

		return;
	}

	const QModelIndex index = indexAt(where);
	if (!index.isValid()) return;

	/*
	 * Taken from the row rather than read back out of the address: a message carries
	 * the whole record of whoever sent it, so nothing has to be looked up and a name
	 * belonging to somebody who has since left still names them.
	 */
	const ChatMessage message =
		index.data(ChatModel::MessageRole).value<ChatMessage>();

	if (message.from.nick.isEmpty() && message.from.id.isEmpty()) return;

	event->accept();
	emit userMenuRequested(message.from, viewport()->mapToGlobal(where));
}

void Qdc::ChatFeed::mouseMoveEvent(QMouseEvent* event)
{
	QListView::mouseMoveEvent(event);

	if (m_sweeping && (event->buttons() & Qt::LeftButton))
	{
		const FeedPos was = m_cursor;
		const FeedPos now = positionAt(event->position().toPoint());

		if (now.isValid() && !(now == was))
		{
			m_cursor = now;
			applySelection();
		}

		/* The pointer is sweeping text, so it stays a caret whatever it is over. */
		viewport()->setCursor(Qt::IBeamCursor);
		return;
	}

	/* Not while dragging out a selection, where the pointer is doing something else. */
	const QString anchor = event->buttons() == Qt::NoButton
		? anchorAt(event->position().toPoint()) : QString();

	/*
	 * Only over something a click will actually follow. A name is an anchor too, but
	 * it is one so that it can be found rather than opened, and a hand over it would
	 * promise something that does not happen.
	 */
	/*
	 * A caret over the words, because until there was any way to select them there was
	 * nothing to say they could be - and the pointer is where that is said.
	 */
	if (anchor.isEmpty() || anchor.startsWith(USER_SCHEME))
		viewport()->setCursor(Qt::IBeamCursor);
	else
		viewport()->setCursor(Qt::PointingHandCursor);
}

void Qdc::ChatFeed::mousePressEvent(QMouseEvent* event)
{
	m_pressedAnchor = event->button() == Qt::LeftButton
		? anchorAt(event->position().toPoint()) : QString();

	if (event->button() == Qt::LeftButton)
	{
		/*
		 * A press begins a sweep of no width, which shows nothing - so pressing
		 * anywhere is also how a selection is put away. A click on a link is
		 * therefore a sweep as well, and an empty one, which is why it still opens
		 * the link on release.
		 */
		m_anchor = positionAt(event->position().toPoint());
		m_cursor = m_anchor;
		m_sweeping = m_anchor.isValid();

		applySelection();
	}

	QListView::mousePressEvent(event);
}

void Qdc::ChatFeed::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() == Qt::LeftButton) m_sweeping = false;

	const QString anchor = m_pressedAnchor;
	m_pressedAnchor.clear();

	QListView::mouseReleaseEvent(event);

	if (anchor.isEmpty() || event->button() != Qt::LeftButton) return;

	/* Released somewhere else, so this was a drag and not a click on the link. */
	if (anchorAt(event->position().toPoint()) != anchor) return;

	if (anchor.startsWith(EXPAND_SCHEME))
	{
		const QModelIndex at = indexAt(event->position().toPoint());
		if (ChatModel* lines = qobject_cast<ChatModel*>(model()); lines && at.isValid()) lines->expand(at.row());
		return;
	}

	/* Folded again, the row it went back into is kept in sight: what was below it may have been all there was on screen. */
	if (anchor.startsWith(COLLAPSE_SCHEME))
	{
		const QModelIndex at = indexAt(event->position().toPoint());
		ChatModel* lines = qobject_cast<ChatModel*>(model());
		const int head = lines && at.isValid() ? lines->collapse(at.row()) : -1;
		if (head >= 0) scrollTo(lines->index(head), EnsureVisible);
		return;
	}

	const QUrl url(anchor, QUrl::StrictMode);

	/*
	 * Checked again on the way out even though nothing unlinkable was ever rendered as
	 * an anchor: this is the last point before a stranger's text reaches the desktop.
	 */
	if (!RichText::isLinkable(url)) return;

	emit linkActivated(url);
}

void Qdc::ChatFeed::keyPressEvent(QKeyEvent* event)
{
	/*
	 * Said here rather than left to the view, which has no notion of text and so no
	 * notion of copying any. Until this there was no way at all to get a line of chat
	 * onto the clipboard.
	 */
	if (event->matches(QKeySequence::Copy))
	{
		copySelection();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::SelectAll))
	{
		selectAllText();
		event->accept();
		return;
	}

	QListView::keyPressEvent(event);
}

void Qdc::ChatFeed::leaveEvent(QEvent* event)
{
	viewport()->unsetCursor();
	QListView::leaveEvent(event);
}
