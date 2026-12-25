/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "richtext.h"
#include "picture.h"

#include "markdown.h"

#include <core/filename.h>

#include <QFontDatabase>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QStringList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextFragment>

namespace {

/**
 * How long a remote-chosen name may be on screen; see displayText().
 *
 * Long enough that no name anybody chose for a person, a hub or a file reaches it, and
 * short enough that a name chosen to fill a row cannot: the point of a bound is that a
 * stranger does not get to decide how much of the window their name is worth.
 */
constexpr qsizetype DISPLAY_LIMIT = 128;

/** Schemes a link may use. Everything else is left as text. */
const QStringList& external_schemes()
{
	static const QStringList schemes = {
		QStringLiteral("http"), QStringLiteral("https")
	};

	return schemes;
}

/** Hub schemes, which QuickDC opens itself. */
const QStringList& hub_schemes()
{
	static const QStringList schemes = {
		QStringLiteral("adc"), QStringLiteral("adcs"), QStringLiteral("dchub")
	};

	return schemes;
}

/**
 * Escape a plain run so that it survives being parsed back.
 *
 * Only what could change meaning, and no more: every backslash is noise on a client that
 * does not know this extension, and a message full of them is worse for its reader than
 * one where an underscore is occasionally taken for emphasis. So the decision is made per
 * character, in context.
 */
QString escape_markdown(const QString& text)
{
	const int tildes = text.count(QLatin1Char('~'));

	QString out;
	out.reserve(text.size());

	for (int i = 0; i < text.size(); ++i)
	{
		const QChar c = text.at(i);
		const QChar before = i > 0 ? text.at(i - 1) : QChar();
		const QChar after = i + 1 < text.size() ? text.at(i + 1) : QChar();

		bool escape = false;

		switch (c.unicode())
		{
			case u'\\':
			case u'`':
			case u'*':
			case u'[':
			case u']':
				escape = true;
				break;

			case u'_':
				/*
				 * Underscore cannot emphasise inside a word, which is what lets
				 * snake_case through untouched where an asterisk would have to be
				 * escaped.
				 */
				escape = !(before.isLetterOrNumber() && after.isLetterOrNumber());
				break;

			case u'~':
				/* A lone tilde pairs with nothing, so "~/Music" needs no help. */
				escape = tildes > 1;
				break;

			case u'<':
				/* Only where it could open an autolink or look like a tag. */
				escape = after.isLetter() || after == QLatin1Char('/')
					|| after == QLatin1Char('!') || after == QLatin1Char('?');
				break;

			case u'&':
				/* Only where it could begin a character reference. */
				escape = after.isLetter() || after == QLatin1Char('#');
				break;

			default:
				break;
		}

		if (escape) out += QLatin1Char('\\');
		out += c;
	}

	return out;
}

/**
 * The longest run of backticks in 'text'.
 *
 * A code span has to be fenced by more backticks than it contains, or the first one
 * inside it ends the span.
 */
int longest_backtick_run(const QString& text)
{
	int longest = 0;
	int run = 0;

	for (const QChar c : text)
	{
		run = (c == QLatin1Char('`')) ? run + 1 : 0;
		longest = qMax(longest, run);
	}

	return longest;
}

/** Wrap 'text' as a code span, with a fence long enough to contain it. */
QString code_span(const QString& text)
{
	const QString fence(longest_backtick_run(text) + 1, QLatin1Char('`'));

	/*
	 * A space either side when the content begins or ends with a backtick, which is
	 * how CommonMark keeps the fence from merging with the content. The reader
	 * strips one space from each end.
	 */
	const bool pad = text.startsWith(QLatin1Char('`')) || text.endsWith(QLatin1Char('`'));
	const QString gap = pad ? QStringLiteral(" ") : QString();

	return fence + gap + text + gap + fence;
}

QString protect_markers(const QString& line);
QString wrap_emphasis(const QString& text, const QString& marker);

/** Newlines as they appear inside one paragraph of a QTextDocument. */
QString normalise_breaks(const QString& text)
{
	QString normalised = text;

	/* Shift+Return inserts a line separator rather than starting a new block. */
	normalised.replace(QChar::LineSeparator, QLatin1Char('\n'));
	normalised.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
	normalised.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	normalised.replace(QLatin1Char('\r'), QLatin1Char('\n'));

	return normalised;
}

/*
 * One list item, however many lines it holds. A soft break inside a block is one item
 * drawn on two lines, so the lines after the first are indented under the marker, which
 * keeps them in the item rather than making each an item of its own.
 */
void append_item(QStringList& out, int column, const QString& marker, const QString& line)
{
	const QStringList parts = line.split(QLatin1Char('\n'));
	const QString margin(column, QLatin1Char(' '));
	const QString hang(column + marker.size(), QLatin1Char(' '));

	out.append(margin + marker + protect_markers(parts.first()));
	for (qsizetype n = 1; n < parts.size(); n++)
		out.append(parts[n].isEmpty() ? QString() : hang + protect_markers(parts[n]));
}

Qdc::RichText::BlockKind kind_of(const QTextBlock& block)
{
	return Qdc::RichText::blockKind(block);
}


bool is_code(const QTextCharFormat& format)
{
	return format.property(Qdc::RichText::CodeProperty).toBool();
}

bool is_bold(const QTextCharFormat& format)
{
	return format.fontWeight() >= QFont::Bold;
}

/* ---- rendering ---- */

enum class Mode { Html, Plain };

QString emit_text(const QString& text, Mode mode)
{
	if (mode == Mode::Plain) return text;

	QString escaped = text.toHtmlEscaped();
	escaped.replace(QLatin1Char('\n'), QStringLiteral("<br>"));

	return escaped;
}

/**
 * Where a bare URL ends.
 *
 * Trailing punctuation is left out, because a sentence usually ends after a link and
 * "see https://example.org/rules." should not link the full stop.
 */
int url_end(const QString& text, int from)
{
	int end = from;
	while (end < text.size() && !text.at(end).isSpace()) ++end;

	/*
	 * The asterisk is here for the sake of a message that is not markdown, where it is
	 * how people have always emphasised a word by hand: an address written between two
	 * of them is an address between two markers, not one ending in a marker. In a
	 * formatted message emphasis has already been parsed away before this runs, so it
	 * costs nothing there.
	 */
	static const QString trailing = QStringLiteral(".,;:!?'\")]}*");
	while (end > from && trailing.contains(text.at(end - 1))) --end;

	return end;
}

/**
 * A scheme this client would open, starting at 'at', or -1.
 *
 * Two shapes, because not every URI names a host. http, https and the hub schemes are
 * followed by "://"; a magnet has no authority at all and is followed by nothing but
 * its colon. The bare colon is accepted only for magnet, deliberately: taking any word
 * followed by one would make a link of "note:" and of the time of day.
 */
int scheme_length(const QString& text, int at)
{
	int n = at;
	while (n < text.size())
	{
		const QChar c = text.at(n);
		if (c.isLetterOrNumber() || c == QLatin1Char('+') || c == QLatin1Char('.')
		    || c == QLatin1Char('-'))
		{
			++n;
			continue;
		}
		break;
	}

	if (n == at || !text.at(at).isLetter()) return -1;

	const QStringView rest = QStringView(text).mid(n);

	if (rest.startsWith(QStringLiteral("://"))) return n - at;

	if (rest.startsWith(QLatin1Char(':'))
	    && QStringView(text).mid(at, n - at)
	           .compare(QStringLiteral("magnet"), Qt::CaseInsensitive) == 0)
	{
		return n - at;
	}

	return -1;
}

QString wrap_link(const QString& label, const QUrl& url, Mode mode,
                  const Qdc::RichText::RenderColours& colours)
{
	if (mode == Mode::Plain) return label;

	/*
	 * The href is the one piece of a message that is not just displayed, so it is
	 * checked against a fixed set of schemes before it becomes an anchor at all. An
	 * address that does not qualify falls back to being shown as text.
	 */
	return QStringLiteral("<a href=\"%1\" style=\"color:%2\">%3</a>")
		.arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(),
		     colours.link.name(), label);
}

/**
 * Walk one line of markdown, emitting either HTML or bare text.
 *
 * One scanner rather than a chain of regular expressions: precedence between code,
 * links and emphasis has to be decided at each position, and a code span has to swallow
 * whatever is inside it without the other rules getting a look.
 */
/**
 * Draw an attachment as a chip: what the file is called, and how big it is.
 *
 * A hash is not something anybody can read, so the link's own text is never shown. The
 * name comes from the URI and the size beside it is what tells somebody whether they
 * want it - which is the whole decision, since nothing has been fetched yet.
 */
/**
 * Draw a picture that is here, scaled to the room it may have.
 *
 * Both dimensions are given explicitly rather than left to the layout, so the aspect
 * ratio survives and a large photograph cannot push a message off the screen. The image
 * sits inside its own anchor, so clicking it reaches the same place clicking a chip does
 * and can open the file at its full size.
 */
QString picture_for(const Qdc::RichText::Attachment& file, const QUrl& url,
                    const Qdc::RichText::LocalMedia& here,
                    const Qdc::RichText::RenderOptions& options)
{
	QSize shown = here.size;

	const int room = options.mediaWidth > 0 ? options.mediaWidth : here.size.width();

	if (shown.width() > room)
		shown = QSize(room, shown.height() * room / shown.width());

	if (options.mediaHeight > 0 && shown.height() > options.mediaHeight)
	{
		shown = QSize(shown.width() * options.mediaHeight / shown.height(),
		              options.mediaHeight);
	}

	/*
	 * The source is the path this client recorded for the hash, never anything the
	 * message carried. A sender chooses which file to point at, not where a file is.
	 */
	/*
	 * On lines of its own. Left in the flow of the sentence, a picture three hundred
	 * pixels tall makes a line box that tall as well, which drops the speaker's name to
	 * the foot of it and leaves the words stranded beside the image.
	 */
	return QStringLiteral(
		"<br><a href=\"%1\"><img src=\"%2\" width=\"%3\" height=\"%4\" "
		"alt=\"%5\"></a><br>")
		.arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(),
		     here.path.toHtmlEscaped())
		.arg(qMax(1, shown.width())).arg(qMax(1, shown.height()))
		.arg(file.name.toHtmlEscaped());
}

QString chip_for(const Qdc::RichText::Attachment& file, const QUrl& url, Mode mode,
                 const Qdc::RichText::RenderColours& colours)
{
	const QString size = file.size > 0
		? Qdc::RichText::describeSize(file.size) : QStringLiteral("size unknown");

	if (mode == Mode::Plain)
		return QStringLiteral("%1 (%2)").arg(file.name, size);

	/*
	 * An anchor, so a click reaches the feed the same way any other link does, and the
	 * only thing that has to know a magnet from a web address is whoever follows it.
	 */
	return QStringLiteral(
		"<a href=\"%1\" style=\"color:%2; text-decoration:none\">"
		"<span style=\"background-color:%3; color:%2\">"
		"&nbsp;\U0001F4C4&nbsp;%4&nbsp;&middot;&nbsp;%5&nbsp;</span></a>")
		.arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(),
		     colours.chip.name(), colours.chipBack.name(),
		     file.name.toHtmlEscaped(), size.toHtmlEscaped());
}

/**
 * Wrap a block's body in whatever the whole message is set in.
 *
 * Applied to the body and not to the prefix, so a muted hub notice still has its
 * timestamp in the timestamp's colour and a "/me" line still has its speaker in theirs.
 */
QString style_body(const QString& content, const Qdc::RichText::RenderOptions& options)
{
	QString out = content;

	if (options.body.isValid())
	{
		out = QStringLiteral("<span style=\"color:%1\">%2</span>")
			.arg(options.body.name(), out);
	}

	if (options.italic) out = QStringLiteral("<i>%1</i>").arg(out);

	return out;
}

/**
 * Put emphasis markers around a run, leaving any whitespace at its edges outside them.
 *
 * Markdown cannot emphasise a leading or trailing space - a marker beside whitespace is
 * not read as one - so "* hi *" would arrive as literal asterisks. Moving them inwards
 * keeps the run's own spacing and still says what was meant.
 */
QString wrap_emphasis(const QString& text, const QString& marker)
{
	int lead = 0;
	while (lead < text.size() && text.at(lead).isSpace()) ++lead;

	/* Nothing but whitespace: there is no word here to emphasise. */
	if (lead == text.size()) return text;

	int trail = 0;
	while (trail < text.size() - lead
	       && text.at(text.size() - 1 - trail).isSpace())
	{
		++trail;
	}

	const QString core = text.mid(lead, text.size() - lead - trail);

	return text.left(lead) + marker + core + marker + text.right(trail);
}

/**
 * Escape a line of prose that begins the way a block marker does.
 *
 * Somebody who types "- not a list" in a message that also carries formatting means the
 * dash. Without this the far end would read the line as a bullet, because by then the
 * only thing telling prose from markup is the marker itself.
 *
 * Which character is escaped is not always the first: "1. text" has to become "1\. text",
 * since a backslash before a digit escapes nothing and would be shown as itself.
 *
 * The shapes here are exactly the ones that open a block, and no wider - "**bold" begins
 * with a marker character but no reader would take it for a list, and escaping it would
 * break the emphasis it actually is.
 */
QString protect_markers(const QString& line)
{
	struct Shape {
		QRegularExpression pattern;

		/** Which capture holds the character to put a backslash in front of. */
		int group;
	};

	static const Shape shapes[] = {
		/* A bullet, a quote, a heading, a fence. */
		{ QRegularExpression(QStringLiteral("^ {0,3}([-*+])(\\s|$)")), 1 },
		{ QRegularExpression(QStringLiteral("^ {0,3}(>)")), 1 },
		{ QRegularExpression(QStringLiteral("^ {0,3}(#{1,6})(\\s|$)")), 1 },
		{ QRegularExpression(QStringLiteral("^ {0,3}(```|~~~)")), 1 },

		/* A numbered item, where the delimiter is what has to be escaped. */
		{ QRegularExpression(QStringLiteral("^ {0,3}[0-9]{1,9}([.)])(\\s|$)")), 1 },

		/* A thematic break, and a line that would underline the one above it. */
		{ QRegularExpression(
			QStringLiteral("^ {0,3}([-*_])[ \\t]*(?:\\1[ \\t]*){2,}$")), 1 },
		{ QRegularExpression(QStringLiteral("^ {0,3}(=+|-+)[ \\t]*$")), 1 },

		/* A row of pipes and dashes, which would turn the line above into a table. */
		{ QRegularExpression(
			QStringLiteral("^ {0,3}([|:\\-][|:\\- \\t]*)$")), 1 }
	};

	for (const Shape& shape : shapes)
	{
		const QRegularExpressionMatch found = shape.pattern.match(line);
		if (!found.hasMatch()) continue;

		const int at = found.capturedStart(shape.group);
		return line.left(at) + QLatin1Char('\\') + line.mid(at);
	}

	return line;
}

/* ---- rendering a parsed document ---- */

using Qdc::Markdown::Kind;
using Qdc::Markdown::Node;

/** How much further in each level of quoting or nesting sits, in pixels. */
constexpr int NEST_INDENT = 18;

/**
 * The space between one block and the next, in pixels.
 *
 * Pixels because that is the unit Qt's rich text honours here: a margin given in points
 * is accepted and then ignored, which is worse than being rejected.
 */
constexpr int BLOCK_GAP = 8;

/**
 * One line of the rendered message: a div's worth of content and where it sits.
 *
 * The message is a list of these rather than one string because the hanging indent
 * belongs to the first line alone - applied to every line it would drag the top of a
 * quote or a code block out under the timestamp.
 */
struct Line {
	QString content;

	/** Indent from nesting, on top of the message's own. */
	int indent = 0;

	/** Draw the code panel behind it. */
	bool code = false;

	/**
	 * Whether the speaker's name can sit on this line.
	 *
	 * Only a line of ordinary prose at the top level: a name in front of a quote's rule,
	 * a bullet or a monospace panel reads as part of it.
	 */
	bool prose = false;

	/**
	 * Whether the content is a block-level element rather than inline markup.
	 *
	 * A rule and a table are tags Qt lays out as blocks of their own. Wrapping one in
	 * inline markup - a quote's rule down the left edge, or a list's marker - makes Qt
	 * close the surrounding block out and lose the indent with it, which puts the element
	 * hard against the left edge. So decoration is left off these lines instead.
	 */
	bool blockLevel = false;

	/**
	 * Whether this line opens a block that is set apart from the one above it.
	 *
	 * A blank line in a message means a paragraph break, and a paragraph break has to be
	 * visible as one: without this, two paragraphs and two lines of the same paragraph
	 * look identical, and the sender's blank line has been thrown away.
	 */
	bool spaced = false;
};

/**
 * A bare URL in a run of text, linked.
 *
 * Not CommonMark - the specification wants angle brackets round a bare address - but chat
 * has always linked a URL somebody simply typed, and conformance is not worth taking that
 * away for. It happens to the text of a Text node, so nothing in the parser knows.
 */
QString link_bare_urls(const QString& text, Mode mode,
                       const Qdc::RichText::RenderColours& colours)
{
	QString out;
	int i = 0;
	int plainFrom = 0;

	const auto flush = [&](int upto) {
		if (upto > plainFrom) out += emit_text(text.mid(plainFrom, upto - plainFrom), mode);
	};

	while (i < text.size())
	{
		if (scheme_length(text, i) <= 0) { ++i; continue; }

		const int end = url_end(text, i);
		const QUrl url(text.mid(i, end - i), QUrl::StrictMode);

		if (!Qdc::RichText::isLinkable(url)) { ++i; continue; }

		flush(i);

		/*
		 * A magnet names a file rather than a page, and its name is the only part of
		 * one a person can read - the rest is a hash. So it is drawn as the chip a
		 * magnet written as a link already gets, which says what the file is called
		 * and how big it is, rather than as forty characters of base32 wrapped over
		 * two lines. A bare one is never a picture: displaying media inline is
		 * something the sender asks for with the '!' only a written link can carry.
		 */
		const Qdc::RichText::Attachment file = Qdc::RichText::readMagnet(url);

		out += file.isValid()
			? chip_for(file, url, mode, colours)
			: wrap_link(emit_text(text.mid(i, end - i), mode), url, mode, colours);

		i = end;
		plainFrom = end;
	}

	flush(text.size());
	return out;
}

QString render_inlines(const QList<Node>& nodes, Mode mode,
                       const Qdc::RichText::RenderColours& colours,
                       const Qdc::RichText::RenderOptions* options);

/**
 * A link or an image, which in a chat message is usually a file.
 *
 * A magnet is the interesting case: it names a file by its hash, so it is drawn as
 * something to fetch rather than as an address. Everything else is a link if its scheme
 * is one this client will open, and its own text if it is not - see isLinkable().
 */
QString render_link(const Node& node, Mode mode,
                    const Qdc::RichText::RenderColours& colours,
                    const Qdc::RichText::RenderOptions* options)
{
	const QUrl url(node.destination, QUrl::StrictMode);
	const Qdc::RichText::Attachment file = Qdc::RichText::readMagnet(url);

	if (file.isValid())
	{
		/*
		 * Shown only when the sender asked for it and the file is actually here. Anything
		 * else is a chip: a picture nobody has fetched yet is something to click, not
		 * something to look at.
		 */
		const Qdc::RichText::LocalMedia here =
			(node.kind == Kind::Image && options && options->media)
				? options->media(file.tth)
				: Qdc::RichText::LocalMedia();

		if (mode == Mode::Html && node.kind == Kind::Image && here.isValid())
			return picture_for(file, url, here, *options);

		return chip_for(file, url, mode, colours);
	}

	/*
	 * An image that is not a magnet is never fetched - that would hand a stranger the
	 * address of everyone who read their message - so only its description is shown.
	 */
	if (node.kind == Kind::Image)
		return render_inlines(node.children, mode, colours, options);

	if (!Qdc::RichText::isLinkable(url))
	{
		/* Not a scheme we will open. Shown as what it was written as, rather than lost. */
		return emit_text(QStringLiteral("["), mode)
			+ render_inlines(node.children, mode, colours, options)
			+ emit_text(QStringLiteral("](") + node.destination + QStringLiteral(")"),
			            mode);
	}

	return wrap_link(render_inlines(node.children, mode, colours, options), url, mode,
	                 colours);
}

QString render_inlines(const QList<Node>& nodes, Mode mode,
                       const Qdc::RichText::RenderColours& colours,
                       const Qdc::RichText::RenderOptions* options)
{
	QString out;

	for (const Node& node : nodes)
	{
		switch (node.kind)
		{
			case Kind::Text:
				out += link_bare_urls(node.literal, mode, colours);
				break;

			case Kind::SoftBreak:
			case Kind::HardBreak:
				out += (mode == Mode::Plain) ? QStringLiteral("\n")
				                             : QStringLiteral("<br>");
				break;

			case Kind::Emphasis:
				out += (mode == Mode::Plain)
					? render_inlines(node.children, mode, colours, options)
					: QStringLiteral("<i>%1</i>")
						.arg(render_inlines(node.children, mode, colours, options));
				break;

			case Kind::Strong:
				out += (mode == Mode::Plain)
					? render_inlines(node.children, mode, colours, options)
					: QStringLiteral("<b>%1</b>")
						.arg(render_inlines(node.children, mode, colours, options));
				break;

			case Kind::Strike:
				out += (mode == Mode::Plain)
					? render_inlines(node.children, mode, colours, options)
					: QStringLiteral("<s>%1</s>")
						.arg(render_inlines(node.children, mode, colours, options));
				break;

			case Kind::Code:
				out += (mode == Mode::Plain)
					? node.literal
					: QStringLiteral("<span style=\"font-family:'%1';"
					                 " background-color:%2; color:%3\">%4</span>")
						.arg(Qdc::RichText::monospaceFamily(),
						     colours.codeBack.name(), colours.code.name(),
						     emit_text(node.literal, mode));
				break;

			case Kind::Link:
			case Kind::Image:
				out += render_link(node, mode, colours, options);
				break;

			default:
				out += render_inlines(node.children, mode, colours, options);
				break;
		}
	}

	return out;
}

/** A code block's body, with its spacing kept. */
QString render_code_block(const QString& literal, Mode mode)
{
	QString body = literal;
	while (body.endsWith(QLatin1Char('\n'))) body.chop(1);

	if (mode == Mode::Plain) return body;

	/*
	 * Spaces become non-breaking so that indentation inside the block survives. Relying
	 * on a white-space property would leave the layout at the mercy of what this Qt
	 * build's CSS subset happens to honour.
	 */
	QString escaped = body.toHtmlEscaped();
	escaped.replace(QLatin1Char(' '), QStringLiteral("&nbsp;"));
	escaped.replace(QLatin1Char('\t'), QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;"));
	escaped.replace(QLatin1Char('\n'), QStringLiteral("<br>"));

	return escaped;
}

/**
 * A heading, set bold and a step larger.
 *
 * Deliberately not <h1> to <h6>, though Qt scales those itself: they are block elements,
 * and a block nested inside the inline markup of a quote makes Qt close the block out and
 * lose the margin the line was indented by - which puts a heading inside a quote hard
 * against the left edge. A span cannot do that.
 *
 * The steps are small. A chat line is not a document, and a heading has to read as one
 * without turning a message into a poster.
 */
QString render_heading(int level, const QString& body, qreal pointSize)
{
	static const qreal scale[] = { 1.45, 1.3, 1.18, 1.08, 1.0, 1.0 };

	const int step = qBound(1, level, 6) - 1;

	if (pointSize <= 0.0 || scale[step] == 1.0)
		return QStringLiteral("<b>%1</b>").arg(body);

	return QStringLiteral("<b><span style=\"font-size:%1pt\">%2</span></b>")
		.arg(pointSize * scale[step], 0, 'f', 1).arg(body);
}

QString render_table(const Node& table, Mode mode,
                     const Qdc::RichText::RenderColours& colours,
                     const Qdc::RichText::RenderOptions* options)
{
	if (mode == Mode::Plain)
	{
		QStringList rows;

		for (const Node& row : table.children)
		{
			QStringList cells;
			for (const Node& cell : row.children)
				cells.append(render_inlines(cell.children, mode, colours, options));

			rows.append(cells.join(QStringLiteral(" | ")));
		}

		return rows.join(QLatin1Char('\n'));
	}

	QString out = QStringLiteral(
		"<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\""
		" style=\"border-color:%1\">").arg(colours.quoteBar.name());

	for (const Node& row : table.children)
	{
		out += QStringLiteral("<tr>");

		for (const Node& cell : row.children)
		{
			QString align;

			switch (cell.align)
			{
				case Qdc::Markdown::Align::Left: align = QStringLiteral("left"); break;
				case Qdc::Markdown::Align::Centre: align = QStringLiteral("center"); break;
				case Qdc::Markdown::Align::Right: align = QStringLiteral("right"); break;
				case Qdc::Markdown::Align::None: break;
			}

			const QString body = render_inlines(cell.children, mode, colours, options);

			out += QStringLiteral("<td align=\"%1\">%2</td>")
				.arg(align, cell.header ? QStringLiteral("<b>%1</b>").arg(body) : body);
		}

		out += QStringLiteral("</tr>");
	}

	return out + QStringLiteral("</table>");
}

/**
 * Render a container's blocks.
 *
 * 'spaceBlocks' says whether siblings here are set apart with vertical space. They are
 * everywhere except inside a tight list, which is what tightness means: its items were
 * written without blank lines between them and are meant to read as one run.
 */
void render_blocks(const QList<Node>& nodes, Mode mode, int depth, bool spaceBlocks,
                   const Qdc::RichText::RenderColours& colours,
                   const Qdc::RichText::RenderOptions* options, QList<Line>* out);

/** One list, its markers drawn as part of each item's first line. */
void render_list(const Node& list, Mode mode, int depth,
                 const Qdc::RichText::RenderColours& colours,
                 const Qdc::RichText::RenderOptions* options, QList<Line>* out)
{
	int ordinal = list.level > 0 ? list.level : 1;

	for (const Node& item : list.children)
	{
		QList<Line> inner;
		render_blocks(item.children, mode, depth + 1, !list.tight, colours, options,
		              &inner);

		/*
		 * The marker is drawn as part of the line rather than with a QTextList, because
		 * the whole message is one hanging indent and a list Qt owns would indent against
		 * the block instead of the text column.
		 */
		const QString marker = list.ordered
			? QStringLiteral("%1.").arg(ordinal)
			: (mode == Mode::Plain ? QStringLiteral("\u2022")
			                       : QStringLiteral("&#8226;"));

		if (inner.isEmpty()) inner.append(Line());

		/*
		 * The marker cannot go in front of a rule or a table for the same reason a
		 * quote's own rule cannot, so it takes a line to itself instead.
		 */
		if (inner.first().blockLevel)
		{
			Line marked;
			marked.indent = inner.first().indent;
			marked.spaced = inner.first().spaced;
			inner.first().spaced = false;
			inner.prepend(marked);
		}

		if (mode == Mode::Plain)
		{
			inner.first().content = marker + QLatin1Char(' ') + inner.first().content;
		}
		else
		{
			inner.first().content =
				marker + QStringLiteral("&nbsp;") + inner.first().content;
		}

		/* A loose list is one whose items were separated by blank lines; keep them. */
		if (!inner.isEmpty()) inner.first().spaced = !list.tight && ordinal > list.level;

		for (Line& line : inner)
		{
			line.prose = false;
			out->append(line);
		}

		++ordinal;
	}
}

/** One quote, with the rule down its left edge on every line of it. */
void render_quote(const Node& quote, Mode mode, int depth,
                  const Qdc::RichText::RenderColours& colours,
                  const Qdc::RichText::RenderOptions* options, QList<Line>* out)
{
	QList<Line> inner;
	render_blocks(quote.children, mode, depth + 1, true, colours, options, &inner);

	for (Line& line : inner)
	{
		if (mode == Mode::Html && !line.blockLevel)
		{
			/* One rule down the quote's own edge, and what is nested further in is so after it. */
			const int edge = (depth + 1) * NEST_INDENT;
			const QString further = QStringLiteral("&nbsp;")
				.repeated(4 * qMax(0, (line.indent - edge) / NEST_INDENT));
			line.indent = edge;

			/*
			 * The rule goes down the whole quote, so every line carries it - a bar on the
			 * opening line alone reads as a stray character.
			 */
			QStringList marked;

			for (const QString& part : line.content.split(QStringLiteral("<br>")))
			{
				marked.append(QStringLiteral(
					"<span style=\"color:%1\">&#9615;</span> "
					"<span style=\"color:%2\">%3</span>")
					.arg(colours.quoteBar.name(), colours.quote.name(), further + part));
			}

			line.content = marked.join(QStringLiteral("<br>"));
		}

		line.prose = false;
		out->append(line);
	}
}

void render_blocks(const QList<Node>& nodes, Mode mode, int depth, bool spaceBlocks,
                   const Qdc::RichText::RenderColours& colours,
                   const Qdc::RichText::RenderOptions* options, QList<Line>* out)
{
	for (const Node& node : nodes)
	{
		/* Where this block's lines begin, so the first of them can be set apart. */
		const int from = out->size();

		switch (node.kind)
		{
			case Kind::Paragraph:
			{
				Line line;
				line.indent = depth * NEST_INDENT;
				line.prose = depth == 0;
				line.content = render_inlines(node.children, mode, colours, options);
				out->append(line);
				break;
			}

			case Kind::Heading:
			{
				Line line;
				line.indent = depth * NEST_INDENT;
				const QString body = render_inlines(node.children, mode, colours, options);

				line.content = (mode == Mode::Plain)
					? body
					: render_heading(node.level, body,
					                 options ? options->fontPointSize : 0.0);

				out->append(line);
				break;
			}

			case Kind::ThematicBreak:
			{
				Line line;
				line.indent = depth * NEST_INDENT;

				/*
				 * A rule rather than "---": the markers were the sender's way of asking
				 * for a divider, and this is the divider.
				 */
				line.blockLevel = mode == Mode::Html;
				line.content = (mode == Mode::Plain)
					? QStringLiteral("───")
					: QStringLiteral("<hr>");

				out->append(line);
				break;
			}

			case Kind::CodeBlock:
			{
				Line line;
				line.indent = depth * NEST_INDENT;
				line.code = mode == Mode::Html;
				line.content = render_code_block(node.literal, mode);

				if (mode == Mode::Html)
				{
					/* A span to each line, since a quote puts its rule in front of every one. */
					QStringList set;
					for (const QString& part : line.content.split(QStringLiteral("<br>")))
						set.append(QStringLiteral(
							"<span style=\"font-family:'%1'; color:%2\">%3</span>")
							.arg(Qdc::RichText::monospaceFamily(), colours.code.name(), part));
					line.content = set.join(QStringLiteral("<br>"));
				}

				out->append(line);
				break;
			}

			case Kind::BlockQuote:
				render_quote(node, mode, depth, colours, options, out);
				break;

			case Kind::List:
				render_list(node, mode, depth, colours, options, out);
				break;

			case Kind::Table:
			{
				Line line;
				line.indent = depth * NEST_INDENT;
				line.blockLevel = mode == Mode::Html;
				line.content = render_table(node, mode, colours, options);
				out->append(line);
				break;
			}

			default:
			{
				Line line;
				line.indent = depth * NEST_INDENT;
				line.content = render_inlines(node.children, mode, colours, options);
				out->append(line);
				break;
			}
		}

		/*
		 * Anything but the first block in a container is set apart from what precedes it.
		 * For a list that means the space in front of the list: the space between its own
		 * items is its own business, and render_list() has already decided it.
		 */
		if (spaceBlocks && from > 0 && from < out->size()) (*out)[from].spaced = true;
	}
}

}

QString Qdc::RichText::monospaceFamily()
{
	static const QString family =
		QFontDatabase::systemFont(QFontDatabase::FixedFont).family();

	return family;
}

bool Qdc::RichText::isLinkable(const QUrl& url)
{
	if (!url.isValid()) return false;

	const QString scheme = url.scheme().toLower();

	/*
	 * A magnet names a file by its hash and has no host to check, so it is judged by
	 * whether the hash is there and of the right shape. One without a usable hash is
	 * not a link at all: there would be nothing to ask anybody for.
	 */
	if (scheme == QStringLiteral("magnet")) return readMagnet(url).isValid();

	if (url.host().isEmpty()) return false;

	return external_schemes().contains(scheme) || hub_schemes().contains(scheme);
}

Qdc::RichText::Attachment Qdc::RichText::readMagnet(const QUrl& url)
{
	Attachment file;

	if (url.scheme().toLower() != QStringLiteral("magnet")) return file;

	/*
	 * The query is read with the delimiters magnet uses. QUrl::query() would otherwise
	 * hand back the whole thing for us to split by hand.
	 */
	const QUrlQuery query(url.query(QUrl::FullyDecoded));

	for (const auto& [key, value] : query.queryItems(QUrl::FullyDecoded))
	{
		if (key.compare(QStringLiteral("xt"), Qt::CaseInsensitive) == 0)
		{
			static const QString prefix = QStringLiteral("urn:tree:tiger:");

			if (value.startsWith(prefix, Qt::CaseInsensitive))
				file.tth = value.mid(prefix.size()).trimmed().toUpper();
		}
		else if (key.compare(QStringLiteral("dn"), Qt::CaseInsensitive) == 0)
		{
			/*
			 * Taken as a name and never as a path: a sender does not get to say where
			 * anything lands, and "../" in a display name is somebody trying to.
			 */
			file.name = Qdc::safeFileName(value);
		}
		else if (key.compare(QStringLiteral("xl"), Qt::CaseInsensitive) == 0)
		{
			bool number = false;
			const quint64 size = value.toULongLong(&number);
			if (number) file.size = size;
		}
	}

	/*
	 * A tiger tree root is 39 base32 characters. Checked rather than assumed, because
	 * this value is about to be handed to a search and a transfer.
	 */
	static const QRegularExpression base32(QStringLiteral("^[A-Z2-7]{39}$"));
	if (!base32.match(file.tth).hasMatch()) file.tth.clear();

	if (file.name.isEmpty()) file.name = file.tth;

	return file;
}

QString Qdc::RichText::writeMagnet(const Attachment& file)
{
	if (!file.isValid()) return QString();

	QUrlQuery query;
	query.addQueryItem(QStringLiteral("xt"),
	                   QStringLiteral("urn:tree:tiger:") + file.tth);

	if (!file.name.isEmpty()) query.addQueryItem(QStringLiteral("dn"), file.name);
	if (file.size > 0)
		query.addQueryItem(QStringLiteral("xl"), QString::number(file.size));

	QUrl url;
	url.setScheme(QStringLiteral("magnet"));
	url.setQuery(query);

	return url.toString(QUrl::FullyEncoded);
}

QString Qdc::RichText::describeSize(quint64 bytes)
{
	static const QStringList units = {
		QStringLiteral("bytes"), QStringLiteral("KiB"), QStringLiteral("MiB"),
		QStringLiteral("GiB"), QStringLiteral("TiB")
	};

	double size = static_cast<double>(bytes);
	int unit = 0;

	while (size >= 1024.0 && unit + 1 < units.size())
	{
		size /= 1024.0;
		++unit;
	}

	/* Whole bytes, and one decimal above that: "700 bytes", "1.0 MiB". */
	return unit == 0
		? QStringLiteral("%1 %2").arg(bytes).arg(units.at(unit))
		: QStringLiteral("%1 %2").arg(size, 0, 'f', 1).arg(units.at(unit));
}

bool Qdc::RichText::isHubUrl(const QUrl& url)
{
	if (!url.isValid()) return false;
	return hub_schemes().contains(url.scheme().toLower());
}

bool Qdc::RichText::hasMarkup(const QTextDocument& document)
{
	for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
	{
		if (kind_of(block) != Paragraph) return true;

		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QTextFragment fragment = it.fragment();
			if (!fragment.isValid()) continue;

			const QTextCharFormat format = fragment.charFormat();

			if (is_bold(format) || format.fontItalic() || format.fontStrikeOut() || is_code(format)
			    || format.isAnchor())
			{
				return true;
			}
		}
	}

	return false;
}

Qdc::RichText::BlockKind Qdc::RichText::blockKind(const QTextBlock& block)
{
	const QVariant kind = block.blockFormat().property(BlockKindProperty);
	const BlockKind marked = kind.isValid() ? static_cast<BlockKind>(kind.toInt()) : Paragraph;

	/* Qt has no quote or code block of its own, so for those the mark is all there is. */
	if (marked == Quote || marked == CodeBlock) return marked;

	/*
	 * A list item is whatever Qt draws as one. The mark is not consulted: Qt takes a
	 * block out of its list on Backspace and carries the mark into every block Return
	 * makes, so a mark without a list is a bullet nobody can see. A list the mark knows
	 * nothing about is what a paste from a browser arrives as.
	 */
	if (const QTextList* list = block.textList())
	{
		switch (list->format().style())
		{
			case QTextListFormat::ListDecimal:
			case QTextListFormat::ListLowerAlpha:
			case QTextListFormat::ListUpperAlpha:
			case QTextListFormat::ListLowerRoman:
			case QTextListFormat::ListUpperRoman:
				return Number;

			default:
				return Bullet;
		}
	}

	return Paragraph;
}

namespace {

/* The markdown of the blocks from 'block' to 'end', which are all quoted or none of them. */
QStringList markdown_lines(QTextBlock block, const QTextBlock& end)
{
	using namespace Qdc::RichText;

	QStringList out;

	BlockKind previous = Paragraph;

	/* The lists open at this point, outermost first; see relinkLists(), which reads them alike. */
	struct Level {
		int depth;
		BlockKind kind;
		int ordinal;

		/** Where its markers go, and where what is inside its latest item goes. */
		int column;
		int content;
	};
	QList<Level> levels;

	/* The lines of the code block being read: a block of the document each, and one fence for all. */
	QStringList code;
	const auto endCode = [&out, &code] {
		if (code.isEmpty()) return;

		int run = 0;
		for (const QString& text : code) run = qMax(run, longest_backtick_run(text));

		const QString fence(qMax(3, run + 1), QLatin1Char('`'));
		out.append(fence);
		out.append(code);
		out.append(fence);
		code.clear();
	};

	for (; block.isValid() && block != end; block = block.next())
	{
		const BlockKind kind = kind_of(block) == Quote ? Paragraph : kind_of(block);
		const bool item = kind == Bullet || kind == Number;

		if (kind != CodeBlock) endCode();
		if (!item) levels.clear();

		/*
		 * A line of prose straight after a list item is, to markdown, more of that item.
		 * The blank line is what ends it, as the box shows it ended; an empty block there
		 * already is one.
		 */
		const bool openEnded = previous == Bullet || previous == Number;
		if (openEnded && kind == Paragraph && block.length() > 1
		    && !out.isEmpty() && !out.last().isEmpty())
			out.append(QString());

		QString line;

		/* Struck text is wrapped as one however many formats it has: "~~a~~~~b~~" is not two of it. */
		QString struck;
		const auto endStrike = [&line, &struck] {
			if (!struck.isEmpty()) line += wrap_emphasis(struck, QStringLiteral("~~"));
			struck.clear();
		};

		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QTextFragment fragment = it.fragment();
			if (!fragment.isValid()) continue;

			const QTextCharFormat format = fragment.charFormat();

			/* A picture the box shows as itself; see insertAttachment(). */
			if (format.isImageFormat())
			{
				endStrike();
				const QString href = format.anchorHref();
				const Attachment file = readMagnet(QUrl(href, QUrl::StrictMode));
				if (file.isValid())
					line += QStringLiteral("![%1](%2)").arg(escape_markdown(file.name), href);
				continue;
			}

			const QString text = normalise_breaks(fragment.text());

			if (text.isEmpty()) continue;

			/*
			 * A code block is literal throughout, so nothing inside it is marked up
			 * and nothing is escaped - the fence is what protects it.
			 */
			if (kind == CodeBlock)
			{
				line += text;
				continue;
			}

			QString run = is_code(format) ? code_span(text)
			                              : escape_markdown(text);

			if (!is_code(format))
			{
				if (format.fontItalic()) run = wrap_emphasis(run, QStringLiteral("*"));
				if (is_bold(format)) run = wrap_emphasis(run, QStringLiteral("**"));
			}

			/*
			 * Only a scheme the far end would be willing to open is worth writing as a
			 * link; anything else is left as its own text rather than sent as a target
			 * nobody can follow.
			 */
			if (format.isAnchor()
			    && Qdc::RichText::isLinkable(QUrl(format.anchorHref(), QUrl::StrictMode)))
			{
				/* '!' asks for it to be shown rather than offered; see MediaProperty. */
				run = format.property(MediaProperty).toBool()
					? QStringLiteral("![%1](%2)").arg(run, format.anchorHref())
					: QStringLiteral("[%1](%2)").arg(run, format.anchorHref());
			}

			if (format.fontStrikeOut())
			{
				struck += run;
				continue;
			}
			endStrike();
			line += run;
		}
		endStrike();

		switch (kind)
		{
			case Bullet:
			case Number:
			{
				const int depth = listDepth(block);
				while (!levels.isEmpty() && levels.last().depth > depth) levels.removeLast();

				const bool opens = levels.isEmpty() || levels.last().depth < depth;

				/*
				 * An empty item cannot open a list under a line of text: "-" there makes
				 * the line above a heading. There is nothing in it to lose.
				 */
				if (opens && line.trimmed().isEmpty() && !out.isEmpty()
				    && !out.last().trimmed().isEmpty()
				    && (!levels.isEmpty() || previous == Paragraph))
					continue;

				if (opens)
				{
					const int column = levels.isEmpty() ? 0 : levels.last().content;
					levels.append({depth, kind, 0, column, column});
				}

				Level& level = levels.last();
				if (level.kind != kind)
				{
					level.kind = kind;
					level.ordinal = 0;
				}

				const QString marker = kind == Bullet
					? QStringLiteral("- ") : QStringLiteral("%1. ").arg(++level.ordinal);
				level.content = level.column + static_cast<int>(marker.size());
				append_item(out, level.column, marker, line);
				break;
			}

			case CodeBlock:
				code.append(line.split(QLatin1Char('\n')));
				break;

			case Paragraph:
			default:
				out.append(protect_markers(line));
				break;
		}

		previous = kind;
	}
	endCode();

	return out;
}

}

QString Qdc::RichText::toMarkdown(const QTextDocument& document)
{
	QStringList out;

	for (QTextBlock block = document.begin(); block.isValid();)
	{
		const bool quoted = isQuoted(block);
		QTextBlock end = block;
		while (end.isValid() && isQuoted(end) == quoted) end = end.next();

		/* A line of prose straight under a quote is read as more of it, so a blank one ends it. */
		if (!quoted && !out.isEmpty() && kind_of(block) == Paragraph && block.length() > 1)
			out.append(QString());

		for (const QString& line : markdown_lines(block, end))
			out.append(quoted ? QStringLiteral("> ") + line : line);

		block = end;
	}

	/*
	 * Trailing blank lines carry no meaning and only make the wire payload longer, so
	 * they go. Interior ones are kept - somebody may have meant them.
	 */
	while (!out.isEmpty() && out.last().trimmed().isEmpty()) out.removeLast();

	return out.join(QLatin1Char('\n'));
}

namespace {

namespace Markdown = Qdc::Markdown;

using Qdc::RichText::BlockKind;
using Qdc::RichText::Passage;
using Qdc::RichText::Run;

bool is_item(BlockKind kind)
{
	return kind == Qdc::RichText::Bullet || kind == Qdc::RichText::Number;
}

/* A format as the part of it a message can carry. */
Run read_run(const QTextFragment& fragment, const QString& text)
{
	const QTextCharFormat had = fragment.charFormat();

	Run run;
	run.bold = is_bold(had);
	run.italic = had.fontItalic();
	run.strike = had.fontStrikeOut();

	/* A monospace run out of a page or a terminal is taken for code, which is what is meant by it. */
	run.code = is_code(had) || had.fontFixedPitch();

	const QUrl href(had.anchorHref(), QUrl::StrictMode);
	const bool file = Qdc::RichText::readMagnet(href).isValid();

	/* Of pictures, only one that names a file by its hash: any other is somebody's address,
	   and fetching it would tell them who looked. */
	if (had.isImageFormat())
	{
		if (!file) return Run();
		run.href = had.anchorHref();
		run.media = true;
		return run;
	}

	run.text = text;
	if (had.isAnchor() && Qdc::RichText::isLinkable(href))
	{
		run.href = href.toString();
		run.media = file && had.property(Qdc::RichText::MediaProperty).toBool();
	}
	return run;
}

QTextCharFormat run_format(const Run& run)
{
	QTextCharFormat format;
	if (run.bold) format.setFontWeight(QFont::Bold);
	if (run.italic) format.setFontItalic(true);
	if (run.strike) format.setFontStrikeOut(true);
	if (run.code) format = Qdc::RichText::inlineCode(format, true);

	if (!run.href.isEmpty() && Qdc::RichText::isLinkable(QUrl(run.href, QUrl::StrictMode)))
	{
		format.setAnchor(true);
		format.setAnchorHref(run.href);
		format.setFontUnderline(true);
	}
	return format;
}

void insert_run(QTextCursor& cursor, const Run& run, const Qdc::RichText::ComposeOptions& options)
{
	const BlockKind kind = Qdc::RichText::blockKind(cursor.block());

	if (run.media)
	{
		Qdc::RichText::Attachment file =
			Qdc::RichText::readMagnet(QUrl(run.href, QUrl::StrictMode));
		file.inlineMedia = true;
		Qdc::RichText::insertAttachment(cursor, file, options, QTextCharFormat());
		return;
	}

	/* A line of its own is a block, so that it can be quoted or listed alone; only an item holds several. */
	QString text = run.text;
	if (!is_item(kind)) text.replace(QChar::LineSeparator, QLatin1Char('\n'));

	cursor.insertText(text, kind == Qdc::RichText::CodeBlock ? Qdc::RichText::codeBlockText()
	                                                         : run_format(run));
}

/* The composer's document, built from a parsed message one node at a time. */
class Composing {
public:
	Composing(QTextCursor& cursor, const Qdc::RichText::ComposeOptions& options)
		: m_cursor(cursor), m_options(options) { }

	void blocks(const QList<Markdown::Node>& nodes, const QTextBlockFormat& base)
	{
		bool first = true;

		for (const Markdown::Node& node : nodes)
		{
			/* A blank line between two blocks is an empty block in the box. */
			if (!first) block(base);
			first = false;

			switch (node.kind)
			{
				case Markdown::Kind::Paragraph:
					block(base);
					inlines(node.children, QTextCharFormat(), base);
					break;

				case Markdown::Kind::Heading:
				{
					QTextCharFormat strong;
					strong.setFontWeight(QFont::Bold);
					block(base);
					inlines(node.children, strong, base);
					break;
				}

				case Markdown::Kind::CodeBlock:
				{
					QTextBlockFormat code = base;
					code.setProperty(Qdc::RichText::BlockKindProperty, Qdc::RichText::CodeBlock);
					code.setLeftMargin(12);

					QString literal = node.literal;
					if (literal.endsWith(QLatin1Char('\n'))) literal.chop(1);

					for (const QString& line : literal.split(QLatin1Char('\n')))
					{
						block(code);
						m_cursor.setBlockCharFormat(Qdc::RichText::codeBlockText());
						m_cursor.insertText(line, Qdc::RichText::codeBlockText());
					}
					break;
				}

				case Markdown::Kind::BlockQuote:
				{
					QTextBlockFormat quote = base;
					quote.setProperty(Qdc::RichText::BlockKindProperty, Qdc::RichText::Quote);
					quote.setProperty(Qdc::RichText::QuotedProperty, true);
					quote.setLeftMargin(12);
					blocks(node.children, quote);
					break;
				}

				case Markdown::Kind::List:
					items(node, 1, base);
					break;

				case Markdown::Kind::ThematicBreak:
					block(base);
					m_cursor.insertText(QStringLiteral("———"));
					break;

				case Markdown::Kind::Table:
					for (const Markdown::Node& row : node.children)
					{
						block(base);
						bool firstCell = true;
						for (const Markdown::Node& cell : row.children)
						{
							if (!firstCell) m_cursor.insertText(QStringLiteral(" | "));
							firstCell = false;
							inlines(cell.children, QTextCharFormat(), base);
						}
					}
					break;

				default:
					blocks(node.children, base);
					break;
			}
		}
	}

private:
	/* A new block, or the one the cursor is in when nothing has been written yet. */
	void block(const QTextBlockFormat& format)
	{
		if (!m_started)
		{
			m_cursor.setBlockFormat(format);
			m_started = true;
		}
		else
		{
			m_cursor.insertBlock(format, QTextCharFormat());
		}
	}

	void items(const Markdown::Node& list, int depth, const QTextBlockFormat& base)
	{
		QTextList* into = nullptr;

		for (const Markdown::Node& item : list.children)
		{
			block(base);

			QTextBlockFormat mark;
			mark.setProperty(Qdc::RichText::BlockKindProperty,
			                 list.ordered ? Qdc::RichText::Number : Qdc::RichText::Bullet);
			m_cursor.mergeBlockFormat(mark);

			if (!into)
			{
				QTextListFormat style;
				style.setStyle(list.ordered ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
				style.setIndent(depth);
				into = m_cursor.createList(style);
			}
			else
			{
				into->add(m_cursor.block());
			}

			/* An item's paragraphs are lines of the one item, so they stay under its marker. */
			bool firstPart = true;
			for (const Markdown::Node& part : item.children)
			{
				if (part.kind == Markdown::Kind::List)
				{
					items(part, depth + 1, base);
					continue;
				}

				if (!firstPart) m_cursor.insertText(QString(QChar::LineSeparator));
				firstPart = false;

				m_inItem = true;
				if (part.kind == Markdown::Kind::CodeBlock)
					m_cursor.insertText(part.literal.trimmed().replace(QLatin1Char('\n'), QChar::LineSeparator),
					                    Qdc::RichText::inlineCode(QTextCharFormat(), true));
				else
					inlines(part.children, QTextCharFormat(), base);
				m_inItem = false;
			}
		}
	}

	void inlines(const QList<Markdown::Node>& nodes, const QTextCharFormat& format,
	             const QTextBlockFormat& base)
	{
		for (const Markdown::Node& node : nodes)
		{
			switch (node.kind)
			{
				case Markdown::Kind::Text:
					m_cursor.insertText(node.literal, format);
					break;

				case Markdown::Kind::SoftBreak:
				case Markdown::Kind::HardBreak:
					/* A line of its own, which is what Return makes; in an item, a line of the item. */
					if (m_inItem) m_cursor.insertText(QString(QChar::LineSeparator), format);
					else block(m_cursor.blockFormat());
					break;

				case Markdown::Kind::Emphasis:
				{
					QTextCharFormat italic = format;
					italic.setFontItalic(true);
					inlines(node.children, italic, base);
					break;
				}

				case Markdown::Kind::Strong:
				{
					QTextCharFormat bold = format;
					bold.setFontWeight(QFont::Bold);
					inlines(node.children, bold, base);
					break;
				}

				case Markdown::Kind::Strike:
				{
					QTextCharFormat struck = format;
					struck.setFontStrikeOut(true);
					inlines(node.children, struck, base);
					break;
				}

				case Markdown::Kind::Code:
					m_cursor.insertText(node.literal, Qdc::RichText::inlineCode(format, true));
					break;

				case Markdown::Kind::Link:
				case Markdown::Kind::Image:
				{
					const QUrl url(node.destination, QUrl::StrictMode);
					Qdc::RichText::Attachment file = Qdc::RichText::readMagnet(url);

					if (file.isValid())
					{
						file.inlineMedia = node.kind == Markdown::Kind::Image;
						Qdc::RichText::insertAttachment(m_cursor, file, m_options, format);
					}
					else if (node.kind == Markdown::Kind::Link && Qdc::RichText::isLinkable(url))
					{
						QTextCharFormat link = format;
						link.setAnchor(true);
						link.setAnchorHref(url.toString());
						link.setFontUnderline(true);
						inlines(node.children, link, base);
					}
					else
					{
						/* A link nobody would follow, or a picture that is not a file: its words. */
						inlines(node.children, format, base);
					}
					break;
				}

				default:
					inlines(node.children, format, base);
					break;
			}
		}
	}

	QTextCursor& m_cursor;
	const Qdc::RichText::ComposeOptions& m_options;
	bool m_started = false;
	bool m_inItem = false;
};

}

void Qdc::RichText::insertAttachment(QTextCursor& cursor, const Attachment& file,
                                     const ComposeOptions& options, const QTextCharFormat& around)
{
	if (!file.isValid()) return;

	const QString href = writeMagnet(file);

	const LocalMedia here = (file.inlineMedia && options.media) ? options.media(file.tth)
	                                                            : LocalMedia();
	if (here.isValid() && cursor.document())
	{
		QSize shown = here.size;
		if (options.pictureWidth > 0 && shown.width() > options.pictureWidth)
			shown = QSize(options.pictureWidth, shown.height() * options.pictureWidth / shown.width());
		if (options.pictureHeight > 0 && shown.height() > options.pictureHeight)
			shown = QSize(shown.width() * options.pictureHeight / shown.height(), options.pictureHeight);
		shown = shown.expandedTo(QSize(1, 1));

		/* Read at the size it is drawn at, as the feed does. */
		QImageReader reader;
		Qdc::readPicture(reader, here.path);
		reader.setAutoTransform(true);
		reader.setScaledSize(shown);
		const QImage image = reader.read();

		if (!image.isNull())
		{
			/* Named by its hash: the path is ours, and only the hash is the message's. */
			const QUrl name(QStringLiteral("qdc-picture:") + file.tth);
			cursor.document()->addResource(QTextDocument::ImageResource, name, image);

			QTextImageFormat picture;
			picture.setName(name.toString());
			picture.setWidth(shown.width());
			picture.setHeight(shown.height());
			picture.setAnchor(true);
			picture.setAnchorHref(href);
			picture.setProperty(MediaProperty, true);
			picture.setToolTip(file.name);

			cursor.insertImage(picture);
			return;
		}
	}

	QTextCharFormat link = around;
	link.setAnchor(true);
	link.setAnchorHref(href);
	link.setFontUnderline(true);
	if (file.inlineMedia) link.setProperty(MediaProperty, true);

	cursor.insertText(file.name, link);
}

void Qdc::RichText::insertMarkdown(QTextCursor& cursor, const QString& markdown,
                                   const ComposeOptions& options)
{
	cursor.beginEditBlock();
	Composing(cursor, options).blocks(Markdown::parse(markdown).children, cursor.blockFormat());
	cursor.endEditBlock();
}

int Qdc::RichText::listDepth(const QTextBlock& block)
{
	if (!is_item(blockKind(block))) return 0;
	return qMax(1, block.textList()->format().indent() + block.blockFormat().indent());
}

bool Qdc::RichText::isQuoted(const QTextBlock& block)
{
	const BlockKind kind = blockKind(block);
	return kind == Quote
		|| (kind != Paragraph && block.blockFormat().property(QuotedProperty).toBool());
}

QTextCharFormat Qdc::RichText::codeBlockText()
{
	QTextCharFormat format;
	format.setFontFixedPitch(true);
	format.setFontFamilies({monospaceFamily()});
	return format;
}

QTextCharFormat Qdc::RichText::inlineCode(const QTextCharFormat& format, bool on)
{
	QTextCharFormat out = format;
	if (on)
	{
		out.setProperty(CodeProperty, true);
		out.setFontFixedPitch(true);
		out.setFontFamilies({monospaceFamily()});
	}
	else
	{
		out.clearProperty(CodeProperty);
		out.clearProperty(QTextFormat::FontFixedPitch);
		out.clearProperty(QTextFormat::FontFamilies);
	}
	return out;
}

void Qdc::RichText::setBlockKind(const QTextBlock& block, BlockKind kind, int depth, bool quoted)
{
	if (kind == Quote) quoted = true;
	if (kind == Paragraph && quoted) kind = Quote;

	const bool wasCode = blockKind(block) == CodeBlock;

	QTextCursor cursor(block);
	cursor.beginEditBlock();

	if (QTextList* list = block.textList()) list->remove(block);

	QTextBlockFormat format;
	if (kind != Paragraph) format.setProperty(BlockKindProperty, kind);

	/* Indented so a quote or a code block reads as set apart while it is typed. */
	if (quoted || kind == CodeBlock) format.setLeftMargin(12);
	if (quoted) format.setProperty(QuotedProperty, true);
	cursor.setBlockFormat(format);

	if (is_item(kind))
	{
		QTextListFormat style;
		style.setStyle(kind == Number ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
		style.setIndent(qMax(1, depth));
		cursor.createList(style);
	}

	/* Code is literal, so what formatting it had goes: none of it would be sent. */
	if (wasCode != (kind == CodeBlock))
	{
		const QTextCharFormat text = kind == CodeBlock ? codeBlockText() : QTextCharFormat();
		cursor.setBlockCharFormat(text);

		QList<QPair<int, int>> spans;
		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
			if (!it.fragment().charFormat().isImageFormat())
				spans.append({it.fragment().position(), it.fragment().length()});

		for (const auto& [at, length] : spans)
		{
			cursor.setPosition(at);
			cursor.setPosition(at + length, QTextCursor::KeepAnchor);
			cursor.setCharFormat(text);
		}
	}

	cursor.endEditBlock();
}

void Qdc::RichText::relinkLists(QTextDocument& document)
{
	struct Level {
		int depth;
		BlockKind kind;
		QTextList* list;
	};
	QList<Level> levels;
	bool quotedBefore = false;

	QTextCursor edit(&document);
	edit.beginEditBlock();

	for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
	{
		const BlockKind kind = blockKind(block);
		if (!is_item(kind))
		{
			levels.clear();
			continue;
		}

		const bool quoted = isQuoted(block);
		if (quoted != quotedBefore) levels.clear();
		quotedBefore = quoted;

		const int depth = listDepth(block);
		while (!levels.isEmpty() && levels.last().depth > depth) levels.removeLast();

		if (!levels.isEmpty() && levels.last().depth == depth && levels.last().kind == kind)
		{
			if (block.textList() != levels.last().list) levels.last().list->add(block);
			continue;
		}

		if (!levels.isEmpty() && levels.last().depth == depth) levels.removeLast();

		/* No deeper than one step under the item above it, which is as deep as it is sent. */
		const int drawn = static_cast<int>(levels.size()) + 1;
		if (depth != drawn || block.textList()->item(0) != block) setBlockKind(block, kind, drawn, quoted);
		levels.append({depth, kind, block.textList()});
	}

	edit.endEditBlock();
}

QList<Qdc::RichText::Passage> Qdc::RichText::readPassages(const QTextDocument& document, int from, int to)
{
	QList<Passage> passages;

	for (QTextBlock block = document.findBlock(from); block.isValid() && block.position() <= to;
	     block = block.next())
	{
		Passage passage;
		passage.kind = blockKind(block);
		passage.depth = listDepth(block);
		passage.quoted = isQuoted(block);

		/* What a <pre> is read as. */
		if (passage.kind == Paragraph && block.blockFormat().nonBreakableLines()) passage.kind = CodeBlock;

		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QTextFragment fragment = it.fragment();
			const int start = qMax(from, fragment.position());
			const int end = qMin(to, fragment.position() + fragment.length());
			if (start >= end) continue;

			const Run run = read_run(fragment, fragment.text().mid(start - fragment.position(), end - start));
			if (!run.text.isEmpty() || run.media) passage.runs.append(run);
		}
		passages.append(passage);
	}

	if (passages.size() == 1)
	{
		const QTextBlock block = document.findBlock(from);
		if (from > block.position() || to < block.position() + block.length() - 1)
		{
			passages.first().kind = Paragraph;
			passages.first().quoted = false;
		}
	}

	return passages;
}

const char Qdc::RichText::PASSAGES_MIME[] = "application/x-quickdc-message";

QByteArray Qdc::RichText::packPassages(const QList<Passage>& passages)
{
	QJsonArray all;
	for (const Passage& passage : passages)
	{
		QJsonArray runs;
		for (const Run& run : passage.runs)
			runs.append(QJsonObject{
				{QStringLiteral("text"), run.text}, {QStringLiteral("bold"), run.bold},
				{QStringLiteral("italic"), run.italic}, {QStringLiteral("strike"), run.strike},
				{QStringLiteral("code"), run.code},
				{QStringLiteral("href"), run.href}, {QStringLiteral("media"), run.media}});

		all.append(QJsonObject{{QStringLiteral("kind"), passage.kind},
		                       {QStringLiteral("depth"), passage.depth},
		                       {QStringLiteral("quoted"), passage.quoted},
		                       {QStringLiteral("runs"), runs}});
	}
	return QJsonDocument(all).toJson(QJsonDocument::Compact);
}

QList<Qdc::RichText::Passage> Qdc::RichText::unpackPassages(const QByteArray& packed)
{
	QList<Passage> passages;
	const QJsonArray all = QJsonDocument::fromJson(packed).array();
	for (const QJsonValue& entry : all)
	{
		const int kind = entry[QStringLiteral("kind")].toInt();

		Passage passage;
		if (kind >= Paragraph && kind <= Number) passage.kind = static_cast<BlockKind>(kind);
		passage.depth = qBound(0, entry[QStringLiteral("depth")].toInt(), 100);
		passage.quoted = entry[QStringLiteral("quoted")].toBool();

		const QJsonArray runs = entry[QStringLiteral("runs")].toArray();
		for (const QJsonValue& run : runs)
			passage.runs.append({run[QStringLiteral("text")].toString(),
			                     run[QStringLiteral("bold")].toBool(),
			                     run[QStringLiteral("italic")].toBool(),
			                     run[QStringLiteral("strike")].toBool(),
			                     run[QStringLiteral("code")].toBool(),
			                     run[QStringLiteral("href")].toString(),
			                     run[QStringLiteral("media")].toBool()});
		passages.append(passage);
	}
	return passages;
}

void Qdc::RichText::insertPassages(QTextCursor& cursor, const QList<Passage>& passages,
                                   const ComposeOptions& options)
{
	if (passages.isEmpty() || !cursor.document()) return;

	cursor.beginEditBlock();
	cursor.removeSelectedText();

	/* Prose alone goes on as whatever it is pasted into; beside a list or a quote, prose is prose. */
	bool structured = false;
	bool quotes = false;
	for (const Passage& passage : passages)
	{
		structured = structured || passage.kind != Paragraph;
		quotes = quotes || passage.quoted;
	}

	/* A list pasted into a quote is in the quote, unless it says for itself what is quoted. */
	const bool within = !quotes && isQuoted(cursor.block());

	const Passage& opening = passages.first();
	const BlockKind here = blockKind(cursor.block());
	const bool empty = cursor.block().length() <= 1;

	/* Items pasted into a list go in at the depth of the item they are pasted into. */
	const int deeper = is_item(here) && is_item(opening.kind)
		? listDepth(cursor.block()) - opening.depth : 0;
	const auto become = [&cursor, deeper, within](const Passage& passage) {
		setBlockKind(cursor.block(), passage.kind, passage.depth + deeper, passage.quoted || within);
	};

	if (structured && empty)
	{
		become(opening);
	}
	else if (structured && opening.kind != Paragraph && opening.kind != here)
	{
		/* On a line of its own, and what followed the cursor on one after it. */
		if (!cursor.atBlockEnd())
		{
			cursor.insertBlock();
			cursor.movePosition(QTextCursor::PreviousBlock);
			cursor.movePosition(QTextCursor::EndOfBlock);
		}
		if (!cursor.atBlockStart()) cursor.insertBlock();
		become(opening);
	}

	bool first = true;
	for (const Passage& passage : passages)
	{
		if (!first)
		{
			cursor.insertBlock();
			if (structured) become(passage);
		}
		first = false;

		for (const Run& run : passage.runs) insert_run(cursor, run, options);
	}

	relinkLists(*cursor.document());
	cursor.endEditBlock();
}

QString Qdc::RichText::toPlainText(const QString& markdown)
{
	QList<Line> lines;

	/*
	 * A list keeps its markers here, where a quote does not: without them the items run
	 * together as unrelated lines, and this is what a screen reader is given.
	 */
	render_blocks(Markdown::parse(markdown).children, Mode::Plain, 0, true,
	              RenderColours(), nullptr, &lines);

	QStringList out;
	for (const Line& line : lines) out.append(line.content);

	return out.join(QLatin1Char('\n'));
}

QString Qdc::RichText::displayText(const QString& text)
{
	QString out;
	out.reserve(text.size());

	for (const QChar c : text)
	{
		const char16_t u = c.unicode();

		/* C0 and C1. The ones that were whitespace stay as whitespace. */
		if (u < 0x20 || (u >= 0x7f && u <= 0x9f))
		{
			if (u == u'\t' || u == u'\n' || u == u'\v' || u == u'\f' || u == u'\r')
				out += QLatin1Char(' ');

			continue;
		}

		/*
		 * Not control characters by category, but Qt breaks a line on both of them, so a
		 * name carrying one would be two lines tall in a list of one-line rows. Treated
		 * as the line breaks they are.
		 */
		if (u == 0x2028 || u == 0x2029)
		{
			out += QLatin1Char(' ');
			continue;
		}

		/* The embeddings and overrides, and the isolates that replaced them. */
		if ((u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069))
		{
			out += QChar(QChar::ReplacementCharacter);
			continue;
		}

		/*
		 * Invisible and unspellable: the two direction marks, the zero-width space, the
		 * word joiner, a byte order mark that arrived in the middle of something, and a
		 * soft hyphen. ZWJ and ZWNJ are deliberately not in this list - see the header.
		 */
		if (u == 0x200e || u == 0x200f || u == 0x200b || u == 0x2060 || u == 0xfeff
		    || u == 0x00ad)
		{
			continue;
		}

		out += c;
	}

	if (out.size() <= DISPLAY_LIMIT) return out;

	/*
	 * Room for the ellipsis inside the bound rather than beyond it, so that the promise a
	 * caller sizes a column against is the length of what it gets.
	 */
	qsizetype cut = DISPLAY_LIMIT - 1;

	/*
	 * A character outside the BMP is two units here, and a cut between them would leave
	 * an unpaired surrogate - which is not a character at all, and does not survive being
	 * converted to anything else. The pair goes whole or not at all.
	 */
	if (cut > 0 && out.at(cut - 1).isHighSurrogate()) --cut;

	out.truncate(cut);

	return out + QChar(0x2026);
}

QString Qdc::RichText::literalHtml(const QString& text)
{
	if (text.isEmpty()) return QString();

	QString body = text.toHtmlEscaped();

	/* Ours, and the only tags in the result: see the header for why they are needed. */
	body.replace(QLatin1Char('\n'), QStringLiteral("<br>"));

	return QStringLiteral("<html><p style=\"white-space:pre\">%1</p></html>").arg(body);
}

QString Qdc::RichText::renderMarkdown(const QString& markdown,
                                      const RenderOptions& options)
{
	QList<Line> lines;
	render_blocks(Markdown::parse(markdown).children, Mode::Html, 0, true,
	              options.colours, &options, &lines);

	/*
	 * The speaker belongs on the first line of prose. When a message opens with a code
	 * block or a quote there is no such line, so the prefix gets one of its own rather
	 * than being dragged into a monospace panel.
	 */
	if (lines.isEmpty() || !lines.first().prose) lines.prepend(Line());

	QString html;

	for (int n = 0; n < lines.size(); ++n)
	{
		const Line& line = lines.at(n);

		QString style = QStringLiteral("margin-left:%1px;")
			.arg(options.indent + line.indent);

		if (line.spaced) style += QStringLiteral(" margin-top:%1px;").arg(BLOCK_GAP);

		/*
		 * Only the first line pulls its opening words back out to the left. Applied to
		 * every one, a first-line indent would drag the top of a quote or a code block
		 * out under the timestamp.
		 */
		if (n == 0)
			style += QStringLiteral(" text-indent:-%1px;").arg(options.indent);

		if (line.code)
		{
			style += QStringLiteral(" background-color:%1;")
				.arg(options.colours.codeBack.name());
		}

		QString content = style_body(line.content, options);
		if (n == 0) content = options.prefix + content;

		html += QStringLiteral("<div style=\"%1\">%2</div>").arg(style, content);
	}

	return html;
}

QString Qdc::RichText::renderPlain(const QString& text, const RenderOptions& options)
{
	/*
	 * An address somebody simply typed is linked here as it is in a formatted message.
	 * Nothing else about the text is interpreted - an asterisk stays an asterisk - but
	 * an address is not markup, it is the one thing in a line of chat that is worth
	 * clicking, and most hubs cannot carry the flag that would make a message formatted
	 * in the first place. The escaping is link_bare_urls()' own, run over each run of
	 * text between the addresses, so a stranger's angle brackets are as harmless here
	 * as they were before.
	 */
	const QString body = link_bare_urls(normalise_breaks(text), Mode::Html,
	                                    options.colours);

	return QStringLiteral("<div style=\"margin-left:%1px; text-indent:-%1px;\">%2%3</div>")
		.arg(options.indent)
		.arg(options.prefix, style_body(body, options));
}
