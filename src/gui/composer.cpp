/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "composer.h"
#include "theme.h"

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QCompleter>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QMimeData>
#include <QScopedValueRollback>
#include <QTextFragment>
#include <QUrl>
#include <QIcon>
#include <QPainter>
#include <QBuffer>
#include <QImage>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QStringListModel>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextList>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <utility>

namespace {

/** What starts a mention. */
constexpr QChar MENTION = u'@';

/** How many characters after the '@' before completions are offered. */
constexpr int MENTION_MINIMUM = 1;

/** The text box grows with its content, up to this many lines. */
constexpr int MAX_LINES = 6;

/**
 * The fewest lines a box that fills its space will shrink to.
 *
 * Its floor rather than its height: what it actually gets is whatever the layout has,
 * and this is only what it refuses to go below when the window is small.
 */
constexpr int FILL_LINES = 4;

/**
 * A small, fixed set of emoji.
 *
 * Fixed rather than the whole of Unicode: a full picker needs a searchable
 * database and per-platform font coverage checks, and what a chat window actually
 * needs is the handful people use. These are all long-standing code points with
 * wide font support.
 */
const QStringList& emoji_set()
{
	static const QStringList set = {
		QStringLiteral("🙂"), QStringLiteral("😃"), QStringLiteral("😄"),
		QStringLiteral("😁"), QStringLiteral("😆"), QStringLiteral("😉"),
		QStringLiteral("😊"), QStringLiteral("😍"), QStringLiteral("😘"),
		QStringLiteral("😜"), QStringLiteral("🤔"), QStringLiteral("😐"),
		QStringLiteral("😑"), QStringLiteral("😕"), QStringLiteral("🙁"),
		QStringLiteral("😞"), QStringLiteral("😢"), QStringLiteral("😭"),
		QStringLiteral("😤"), QStringLiteral("😠"), QStringLiteral("😡"),
		QStringLiteral("😳"), QStringLiteral("😱"), QStringLiteral("😴"),
		QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👌"),
		QStringLiteral("👏"), QStringLiteral("🙏"), QStringLiteral("💪"),
		QStringLiteral("🎉"), QStringLiteral("🔥"), QStringLiteral("💯"),
		QStringLiteral("❤️"), QStringLiteral("💔"), QStringLiteral("⭐"),
		QStringLiteral("✅"), QStringLiteral("❌"), QStringLiteral("⚠️"),
		QStringLiteral("❓"), QStringLiteral("❗"), QStringLiteral("💡"),
		QStringLiteral("🍺"), QStringLiteral("☕"), QStringLiteral("🍕"),
		QStringLiteral("🎵"), QStringLiteral("🎬"), QStringLiteral("📁")
	};

	return set;
}

/**
 * Whether a label is a picture rather than a letter.
 *
 * Emoji live outside the basic multilingual plane, so a surrogate is the tell.
 */
bool is_picture(const QString& label)
{
	for (const QChar one : label)
		if (one.isHighSurrogate()) return true;

	return false;
}

/**
 * Hand a glyph to a button as its icon, drawn at the size its font would have used.
 *
 * A colour emoji is a picture and comes from its own font, so it ignores the pen a style
 * would grey it with: a disabled button keeps a bright glyph and looks exactly like one
 * that works. An icon is faded by the style instead, so the control says what it is.
 */
void set_glyph_icon(QToolButton* button, const QString& glyph)
{
	const int side = QFontMetrics(button->font()).height();
	const qreal ratio = button->devicePixelRatioF();

	QPixmap drawn(QSize(side, side) * ratio);
	drawn.setDevicePixelRatio(ratio);
	drawn.fill(Qt::transparent);

	QPainter painter(&drawn);
	painter.setFont(button->font());
	painter.drawText(QRect(0, 0, side, side), Qt::AlignCenter, glyph);
	painter.end();

	button->setIcon(QIcon(drawn));
	button->setIconSize(QSize(side, side));
	button->setText(QString());
}

/** How many emoji per row in the picker. */
constexpr int EMOJI_COLUMNS = 8;

/** What Control is called where it sends a post. */
#ifdef Q_OS_MACOS
const QString COMMAND = QStringLiteral("⌘");
#else
const QString COMMAND = QStringLiteral("Ctrl +");
#endif

/** How far Tab moves a line of code, in spaces: what a tab is drawn as in the feed. */
constexpr int CODE_INDENT = 4;

/**
 * Inline code on the panel a code block has, as the feed draws it.
 *
 * Laid over the text rather than put in its format, so that it follows the theme and is
 * no part of what is copied, sent or undone.
 */
class CodeShade final : public QSyntaxHighlighter {
public:
	CodeShade(QTextDocument* document, const QWidget* box)
		: QSyntaxHighlighter(document), m_box(box) { }

protected:
	void highlightBlock(const QString&) override
	{
		if (Qdc::RichText::blockKind(currentBlock()) == Qdc::RichText::CodeBlock) return;

		QTextCharFormat shade;
		shade.setBackground(m_box->palette().color(QPalette::AlternateBase));

		const int start = currentBlock().position();
		for (QTextBlock::iterator it = currentBlock().begin(); !it.atEnd(); ++it)
		{
			const QTextFragment run = it.fragment();
			if (run.charFormat().property(Qdc::RichText::CodeProperty).toBool())
				setFormat(run.position() - start, run.length(), shade);
		}
	}

private:
	const QWidget* m_box;
};

/**
 * The blocks a selection covers, or the one the cursor is in.
 *
 * One it only touches, by the line break at either end, is not among them: a line
 * selected from the end of the line above is one line.
 */
QList<QTextBlock> selected_blocks(const QTextCursor& cursor)
{
	const int from = cursor.selectionStart();
	const int to = cursor.selectionEnd();

	QList<QTextBlock> blocks;
	for (QTextBlock block = cursor.document()->findBlock(from);
	     block.isValid() && block.position() <= to; block = block.next())
		blocks.append(block);

	if (blocks.size() > 1 && blocks.last().position() == to) blocks.removeLast();
	if (blocks.size() > 1 && blocks.first().length() > 1
	    && blocks.first().position() + blocks.first().length() - 1 == from)
		blocks.removeFirst();

	return blocks;
}

/** The selected text, a piece for each format in it: where it starts, how long it is, and the format. */
struct Span {
	int position;
	int length;
	QTextCharFormat format;
};

QList<Span> selected_spans(const QTextCursor& cursor)
{
	const int from = cursor.selectionStart();
	const int to = cursor.selectionEnd();

	QList<Span> spans;
	for (const QTextBlock& block : selected_blocks(cursor))
	{
		/* A code block is literal, so no formatting in it would be sent. */
		if (Qdc::RichText::blockKind(block) == Qdc::RichText::CodeBlock) continue;

		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QTextFragment run = it.fragment();
			const int start = qMax(from, run.position());
			const int end = qMin(to, run.position() + run.length());
			if (start < end && !run.charFormat().isImageFormat())
				spans.append({start, end - start, run.charFormat()});
		}
	}
	return spans;
}

/** The whole of the link at 'cursor', selected; or 'cursor' as it is when it is in none. */
QTextCursor link_at(const QTextCursor& cursor)
{
	const int at = cursor.position();
	int from = -1;
	int to = -1;
	QString href;

	const QTextBlock block = cursor.block();
	for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
	{
		const QTextFragment run = it.fragment();
		const QString target = run.charFormat().anchorHref();

		if (target.isEmpty() || target != href || to != run.position())
		{
			/* The run before this one ended a link; it is the one if the cursor is in it. */
			if (from >= 0 && at >= from && at <= to) break;
			from = target.isEmpty() ? -1 : run.position();
			href = target;
		}
		to = run.position() + run.length();
	}

	QTextCursor link = cursor;
	if (from >= 0 && at >= from && at <= to)
	{
		link.setPosition(from);
		link.setPosition(to, QTextCursor::KeepAnchor);
	}
	return link;
}

bool is_bold(const QTextCharFormat& format) { return format.fontWeight() >= QFont::Bold; }
bool is_italic(const QTextCharFormat& format) { return format.fontItalic(); }
bool is_struck(const QTextCharFormat& format) { return format.fontStrikeOut(); }
bool is_code(const QTextCharFormat& format)
{
	return format.property(Qdc::RichText::CodeProperty).toBool();
}

}

Qdc::ComposerEdit::ComposerEdit(QWidget* parent)
	: QTextEdit(parent)
	, m_completer(new QCompleter(this))
	, m_nicknames(new QStringListModel(this))
{
	/*
	 * Rich: the buttons apply real formatting and the document is what gets serialized
	 * on the way out. What may be pasted in is narrowed separately - see
	 * insertFromMimeData().
	 */
	setAcceptRichText(true);
	setTabChangesFocus(true);
	m_shade = new CodeShade(document(), this);
	setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	m_completer->setModel(m_nicknames);
	m_completer->setCaseSensitivity(Qt::CaseInsensitive);
	m_completer->setCompletionMode(QCompleter::PopupCompletion);
	m_completer->setWidget(this);

	connect(m_completer, QOverload<const QString&>::of(&QCompleter::activated),
	        this, &ComposerEdit::completeMention);

	/* Grow with the content, so a long message is visible as it is written. */
	connect(this, &QTextEdit::textChanged, this, [this] { updateGeometry(); });
}

void Qdc::ComposerEdit::setNicknames(const QStringList& nicknames)
{
	m_nicknames->setStringList(nicknames);
}

void Qdc::ComposerEdit::setRichTextEnabled(bool enabled)
{
	m_richTextEnabled = enabled;

	/*
	 * Said to QTextEdit as well as remembered: it decides for itself what a paste or a
	 * key may format, whatever the buttons here are doing.
	 */
	setAcceptRichText(enabled);
}

void Qdc::ComposerEdit::setReturnSends(bool sends)
{
	m_returnSends = sends;
}

void Qdc::ComposerEdit::setMediaResolver(std::function<RichText::LocalMedia(const QString& tth)> media)
{
	m_media = std::move(media);
}

Qdc::RichText::ComposeOptions Qdc::ComposerEdit::composeOptions() const
{
	RichText::ComposeOptions options;
	options.media = m_media;

	/* The width of the box, less the room a quote's indent takes, and never a sliver. */
	const int room = viewport()->width() - 2 * static_cast<int>(document()->documentMargin()) - 24;
	options.pictureWidth = qBound(120, room, 480);
	options.pictureHeight = 240;

	return options;
}

void Qdc::ComposerEdit::setFillAvailable(bool available)
{
	if (m_fillAvailable == available) return;

	m_fillAvailable = available;

	/*
	 * Fixed is what makes the box in a conversation stop at the height its content asks
	 * for; expanding is what lets the one a post is written in take the room it is given.
	 * The hints below answer to the same flag, and the three have to move together - a
	 * policy that expands over a minimum hint that tracks the content would grow and
	 * never shrink.
	 */
	setSizePolicy(QSizePolicy::Expanding,
	              available ? QSizePolicy::Expanding : QSizePolicy::Fixed);

	updateGeometry();
}

QSize Qdc::ComposerEdit::sizeHint() const
{
	const QFontMetrics metrics(font());
	const int line = metrics.lineSpacing();

	/*
	 * Measured from the laid out document rather than counted from the newlines,
	 * so a single wrapped line takes the room it actually needs.
	 */
	const int wanted = qCeil(document()->size().height() / line);

	/*
	 * Uncapped where the box fills what it is given: the cap is what keeps a message
	 * from pushing a conversation off its own screen, and a post has no conversation
	 * behind it to protect. The layout decides the height either way; this only says
	 * what would be preferred.
	 */
	const int lines = m_fillAvailable
		? qMax(FILL_LINES, wanted) : qBound(1, wanted, MAX_LINES);

	const int chrome = 2 * frameWidth()
		+ 2 * qCeil(document()->documentMargin())
		+ contentsMargins().top() + contentsMargins().bottom();

	return QSize(QTextEdit::sizeHint().width(), lines * line + chrome);
}

QSize Qdc::ComposerEdit::minimumSizeHint() const
{
	/*
	 * A floor rather than the content, where the box fills what it is given. Returning
	 * the content height would make the box a ratchet: every line typed would raise the
	 * minimum, and nothing - not a smaller window, not deleting the text again - could
	 * ever bring it back down.
	 */
	if (m_fillAvailable)
	{
		const QFontMetrics metrics(font());

		const int chrome = 2 * frameWidth()
			+ 2 * qCeil(document()->documentMargin())
			+ contentsMargins().top() + contentsMargins().bottom();

		return QSize(QTextEdit::minimumSizeHint().width(),
		             FILL_LINES * metrics.lineSpacing() + chrome);
	}

	return sizeHint();
}

void Qdc::ComposerEdit::insertFromMimeData(const QMimeData* source)
{
	if (!source) return;

	/*
	 * A hub that cannot carry formatting cannot carry a picture or an attachment
	 * either - both are sent as markdown - so on one of those a paste is only ever
	 * its words. Refused here as well as in canInsertFromMimeData(), which governs
	 * a drop but is not consulted for a paste.
	 */
	if (!m_richTextEnabled)
	{
		/*
		 * A fragment copied out of a page usually offers its text as well as its
		 * markup, but not always; the markup is read for its words rather than
		 * dropped when it does not.
		 */
		if (source->hasText())
		{
			insertPlainText(source->text());
		}
		else if (source->hasHtml())
		{
			QTextDocument parsed;
			parsed.setHtml(source->html());
			insertPlainText(parsed.toPlainText());
		}

		return;
	}

	if (linkSelection(source)) return;

	/* Out of this box or another like it: as it was, lists and quotes and all. */
	const QString own = QString::fromLatin1(RichText::PASSAGES_MIME);
	if (source->hasFormat(own)
	    && RichText::blockKind(document()->findBlock(textCursor().selectionStart())) != RichText::CodeBlock)
	{
		QTextCursor out = textCursor();
		RichText::insertPassages(out, RichText::unpackPassages(source->data(own)), composeOptions());
		setTextCursor(out);
		return;
	}

	/*
	 * A picture on the clipboard - a screenshot, or an image copied from a page - is
	 * offered as a file, the same as one chosen from disk. The bytes are taken as they
	 * are wherever the clipboard has a form we recognise, so a screenshot is not
	 * re-encoded on its way through; only when it has nothing but a bare image is one
	 * written out, and then as PNG, which loses nothing.
	 */
	static const QList<QPair<const char*, const char*>> forms = {
		{"image/png", "png"}, {"image/jpeg", "jpg"}, {"image/gif", "gif"},
		{"image/webp", "webp"}, {"image/tiff", "tiff"}
	};

	for (const auto& [format, suffix] : forms)
	{
		if (!source->hasFormat(QString::fromLatin1(format))) continue;

		const QByteArray bytes = source->data(QString::fromLatin1(format));
		if (bytes.isEmpty()) continue;

		emit imagePasted(bytes, QString::fromLatin1(suffix));
		return;
	}

	/*
	 * Files, whether dropped in or pasted. What arrives is a name, and a name is not
	 * what a message can carry - so the files themselves are offered, exactly as if they
	 * had been chosen from the button. An address that is not a file stays text.
	 */
	if (source->hasUrls())
	{
		QStringList files;

		for (const QUrl& url : source->urls())
		{
			if (!url.isLocalFile()) continue;

			const QString path = url.toLocalFile();
			if (QFileInfo(path).isFile()) files.append(path);
		}

		if (!files.isEmpty())
		{
			emit filesDropped(files);
			return;
		}
	}

	if (source->hasImage())
	{
		const QImage image = qvariant_cast<QImage>(source->imageData());

		if (!image.isNull())
		{
			QByteArray bytes;
			QBuffer sink(&bytes);
			sink.open(QIODevice::WriteOnly);

			if (image.save(&sink, "PNG"))
			{
				emit imagePasted(bytes, QStringLiteral("png"));
				return;
			}
		}
	}

	/*
	 * Rebuilt run by run rather than filtered in place: a pasted fragment can carry
	 * headings, tables, colours, sizes and images, and there is no subtractive way to
	 * be sure none of it survived. Keeping only what is asked for is the only version
	 * of this that stays correct as Qt's HTML support grows.
	 */
	QTextCursor out = textCursor();

	/* Code is literal, whatever it is pasted from. */
	if (source->hasText()
	    && RichText::blockKind(document()->findBlock(out.selectionStart())) == RichText::CodeBlock)
	{
		QString text = source->text();
		text.replace(QChar::LineSeparator, QLatin1Char('\n'));
		out.insertText(text, RichText::codeBlockText());
	}
	else if (source->hasHtml())
	{
		QTextDocument parsed;
		parsed.setHtml(source->html());
		RichText::insertPassages(out, RichText::readPassages(parsed, 0, parsed.characterCount() - 1),
		                         composeOptions());
	}
	else if (source->hasText())
	{
		insertPlainText(source->text());
		return;
	}

	setTextCursor(out);
}

bool Qdc::ComposerEdit::linkSelection(const QMimeData* source)
{
	const QTextCursor cursor = textCursor();
	if (!cursor.hasSelection() || !source->hasText()) return false;

	const QString address = source->text().trimmed();
	const auto isAddress = [](const QString& text) {
		for (const QChar one : text) if (one.isSpace()) return false;
		return RichText::isLinkable(QUrl(text, QUrl::StrictMode));
	};

	/* Over an address, another one is meant to take its place. */
	const QString text = cursor.selectedText();
	if (!isAddress(address) || isAddress(text.trimmed()) || text.trimmed().isEmpty()
	    || text.contains(QChar::ParagraphSeparator)
	    || text.contains(QChar::ObjectReplacementCharacter)) return false;

	const QList<Span> spans = selected_spans(cursor);
	if (spans.isEmpty()) return false;

	/* Nor is a file made into something else. */
	for (const Span& span : spans)
		if (RichText::readMagnet(QUrl(span.format.anchorHref(), QUrl::StrictMode)).isValid()) return false;

	setLink(cursor, address);
	return true;
}

void Qdc::ComposerEdit::setLink(QTextCursor range, const QString& href)
{
	const auto link = [&href](QTextCharFormat& format) {
		format.setAnchor(!href.isEmpty());
		if (href.isEmpty())
		{
			format.clearProperty(QTextFormat::AnchorHref);
			format.clearProperty(QTextFormat::TextUnderlineStyle);
			format.clearProperty(QTextFormat::FontUnderline);
			return;
		}
		format.setAnchorHref(href);
		format.setFontUnderline(true);
	};

	const int end = range.selectionEnd();
	range.beginEditBlock();
	if (range.hasSelection())
	{
		for (Span& span : selected_spans(range))
		{
			link(span.format);
			range.setPosition(span.position);
			range.setPosition(span.position + span.length, QTextCursor::KeepAnchor);
			range.setCharFormat(span.format);
		}
		range.setPosition(end);
	}
	else if (!href.isEmpty())
	{
		QTextCharFormat format;
		link(format);
		range.insertText(href, format);
	}
	range.endEditBlock();
	setTextCursor(range);

	/* Or what is typed next would be more of the link. */
	QTextCharFormat after = currentCharFormat();
	after.clearProperty(QTextFormat::IsAnchor);
	after.clearProperty(QTextFormat::AnchorHref);
	after.clearProperty(QTextFormat::TextUnderlineStyle);
	after.clearProperty(QTextFormat::FontUnderline);
	setCurrentCharFormat(after);
}

QMimeData* Qdc::ComposerEdit::createMimeDataFromSelection() const
{
	QMimeData* data = QTextEdit::createMimeDataFromSelection();
	const QTextCursor cursor = textCursor();
	if (!data || !m_richTextEnabled || !cursor.hasSelection()) return data;

	/* Copied over: Qt's own answers for the formats it knows and hides any other. */
	QMimeData* whole = new QMimeData;
	whole->setHtml(data->html());
	whole->setText(data->text());
	delete data;

	whole->setData(QString::fromLatin1(RichText::PASSAGES_MIME),
	               RichText::packPassages(RichText::readPassages(
		               *document(), cursor.selectionStart(), cursor.selectionEnd())));
	return whole;
}

bool Qdc::ComposerEdit::canInsertFromMimeData(const QMimeData* source) const
{
	if (!source) return false;

	/*
	 * Said here as well, or a drag carrying only a file is refused before it lands:
	 * QTextEdit judges a drop by whether it could insert text from it. Only where
	 * there is somewhere for the file to go - on a hub that cannot carry one the
	 * drag is refused at the border, which is feedback where there would otherwise
	 * be a drop that quietly did nothing.
	 */
	if (m_richTextEnabled)
	{
		if (source->hasImage()) return true;

		if (source->hasUrls())
		{
			for (const QUrl& url : source->urls())
				if (url.isLocalFile()) return true;
		}
	}

	return QTextEdit::canInsertFromMimeData(source);
}

QString Qdc::ComposerEdit::mentionPrefix() const
{
	const QTextCursor cursor = textCursor();
	if (cursor.hasSelection()) return QString();

	const QString block = cursor.block().text();
	const int position = cursor.positionInBlock();

	for (int n = position - 1; n >= 0; --n)
	{
		const QChar at = block.at(n);

		if (at == MENTION)
		{
			/*
			 * Only at a word boundary, so "user@host" does not open the popup on
			 * the host part.
			 */
			if (n > 0 && !block.at(n - 1).isSpace()) return QString();

			return block.mid(n + 1, position - n - 1);
		}

		/* A mention is one word; anything that breaks it ends the search. */
		if (at.isSpace()) return QString();
	}

	return QString();
}

void Qdc::ComposerEdit::completeMention(const QString& nickname)
{
	QTextCursor cursor = textCursor();
	const QString prefix = mentionPrefix();

	/* Select back over what was typed, including the '@' itself. */
	cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor,
	                    prefix.length() + 1);
	cursor.insertText(MENTION + nickname + QLatin1Char(' '));

	setTextCursor(cursor);
}

void Qdc::ComposerEdit::makeParagraph(QTextCursor cursor)
{
	const bool code = RichText::blockKind(cursor.block()) == RichText::CodeBlock;

	/* A list or code in a quote is left first, and the quote after that. */
	const bool quoted = RichText::isQuoted(cursor.block())
		&& RichText::blockKind(cursor.block()) != RichText::Quote;

	cursor.beginEditBlock();
	RichText::setBlockKind(cursor.block(), RichText::Paragraph, 1, quoted);
	RichText::relinkLists(*document());
	cursor.endEditBlock();
	setTextCursor(cursor);

	if (code && cursor.block().length() <= 1) setCurrentCharFormat(QTextCharFormat());

	emit cursorPositionChanged();
}

bool Qdc::ComposerEdit::indent(int by)
{
	const QList<QTextBlock> blocks = selected_blocks(textCursor());

	for (const QTextBlock& block : blocks)
		if (RichText::listDepth(block) > 0) return indentItems(by);

	for (const QTextBlock& block : blocks)
		if (RichText::blockKind(block) == RichText::CodeBlock) return indentCode(by);

	return false;
}

bool Qdc::ComposerEdit::indentItems(int by)
{
	QList<QTextBlock> items;
	for (const QTextBlock& block : selected_blocks(textCursor()))
		if (RichText::listDepth(block) > 0) items.append(block);

	/* What is under the last one goes with it. */
	const int last = RichText::listDepth(items.last());
	for (QTextBlock block = items.last().next(); RichText::listDepth(block) > last; block = block.next())
		items.append(block);

	if (by > 0)
	{
		/* An item goes under the one above it, so the first of a list has nowhere to go. */
		const QTextBlock above = items.first().previous();
		if (!above.isValid() || RichText::listDepth(above) < RichText::listDepth(items.first())) return true;
	}
	else
	{
		bool nested = false;
		for (const QTextBlock& item : items) nested = nested || RichText::listDepth(item) > 1;
		if (!nested) return false;
	}

	QTextCursor cursor(document());
	cursor.beginEditBlock();
	for (const QTextBlock& item : items)
		RichText::setBlockKind(item, RichText::blockKind(item), RichText::listDepth(item) + by,
		                       RichText::isQuoted(item));
	RichText::relinkLists(*document());
	cursor.endEditBlock();

	emit cursorPositionChanged();
	return true;
}

bool Qdc::ComposerEdit::indentCode(int by)
{
	QTextCursor cursor = textCursor();
	const QList<QTextBlock> lines = selected_blocks(cursor);

	if (by > 0 && lines.size() == 1)
	{
		const int column = cursor.selectionStart() - lines.first().position();
		cursor.insertText(QString(CODE_INDENT - column % CODE_INDENT, QLatin1Char(' ')),
		                  RichText::codeBlockText());
		setTextCursor(cursor);
		return true;
	}

	bool moved = false;
	QTextCursor edit(document());
	edit.beginEditBlock();
	for (const QTextBlock& line : lines)
	{
		if (RichText::blockKind(line) != RichText::CodeBlock) continue;

		edit.setPosition(line.position());
		if (by > 0)
		{
			if (line.length() <= 1) continue;
			edit.insertText(QString(CODE_INDENT, QLatin1Char(' ')), RichText::codeBlockText());
			moved = true;
			continue;
		}

		const QString text = line.text();
		int spaces = 0;
		while (spaces < CODE_INDENT && spaces < text.size() && text.at(spaces) == QLatin1Char(' ')) spaces++;
		if (spaces == 0 && text.startsWith(QLatin1Char('\t'))) spaces = 1;
		if (spaces == 0) continue;

		edit.setPosition(line.position() + spaces, QTextCursor::KeepAnchor);
		edit.removeSelectedText();
		moved = true;
	}
	edit.endEditBlock();
	return moved || by > 0;
}

bool Qdc::ComposerEdit::event(QEvent* event)
{
	if (event->type() == QEvent::ShortcutOverride && m_richTextEnabled)
	{
		QKeyEvent* key = static_cast<QKeyEvent*>(event);

		/* On Linux Qt has these for the end of the line; here they are the composer's. */
		const int pressed = key->keyCombination().toCombined();
		if (pressed == (Qt::CTRL | Qt::Key_E).toCombined() || pressed == (Qt::CTRL | Qt::Key_K).toCombined())
		{
			key->ignore();
			return true;
		}

		if (key->matches(QKeySequence::Bold) || key->matches(QKeySequence::Italic))
		{
			key->accept();
			return true;
		}
	}

	/*
	 * Here because QWidget moves the focus on Tab before a key press is delivered. It
	 * still does where Tab has nothing to indent, and Shift+Tab nothing to bring back.
	 */
	if (event->type() == QEvent::KeyPress && m_richTextEnabled && !isReadOnly()
	    && !m_completer->popup()->isVisible())
	{
		QKeyEvent* key = static_cast<QKeyEvent*>(event);
		const bool back = key->key() == Qt::Key_Backtab
			|| (key->key() == Qt::Key_Tab && key->modifiers() == Qt::ShiftModifier);
		const bool forward = key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier;

		if ((back || forward) && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
		    && indent(back ? -1 : 1))
		{
			key->accept();
			return true;
		}
	}

	return QTextEdit::event(event);
}

void Qdc::ComposerEdit::changeEvent(QEvent* event)
{
	QTextEdit::changeEvent(event);
	if (event->type() == QEvent::PaletteChange && m_shade) m_shade->rehighlight();
}

void Qdc::ComposerEdit::paintEvent(QPaintEvent* event)
{
	/*
	 * Quotes and code blocks drawn as the feed draws them - a quote with a bar down
	 * its edge, a code block on a panel - so where one ends is where it can be seen to
	 * end. Qt has neither, and an indent alone looks like nothing in particular.
	 */
	const Theme& current = theme();
	const QAbstractTextDocumentLayout* layout = document()->documentLayout();
	const QPointF offset(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
	const qreal edge = document()->documentMargin();
	const QRectF shown = viewport()->rect();

	QList<QRectF> quotes;
	QList<QRectF> code;

	for (QTextBlock block = document()->begin(); block.isValid(); block = block.next())
	{
		const bool quoted = RichText::isQuoted(block);
		const bool literal = RichText::blockKind(block) == RichText::CodeBlock;
		if (!quoted && !literal) continue;

		const QRectF rect = layout->blockBoundingRect(block).translated(offset);
		if (!rect.intersects(shown)) continue;

		if (quoted) quotes.append(rect);
		if (literal) code.append(rect);
	}

	if (!code.isEmpty())
	{
		QPainter painter(viewport());
		for (const QRectF& rect : code)
			painter.fillRect(QRectF(edge + offset.x(), rect.top(),
			                        shown.width() - 2 * edge, rect.height()),
			                 palette().color(QPalette::AlternateBase));
	}

	QTextEdit::paintEvent(event);

	if (!quotes.isEmpty())
	{
		QPainter painter(viewport());
		for (const QRectF& rect : quotes)
			painter.fillRect(QRectF(edge + offset.x() + 2, rect.top(), 3, rect.height()),
			                 current.border);
	}
}

bool Qdc::ComposerEdit::formatTyped()
{
	QTextCursor cursor = textCursor();
	const QTextBlock block = cursor.block();
	const RichText::BlockKind here = RichText::blockKind(block);
	if (here != RichText::Paragraph && here != RichText::Quote) return false;

	const QString typed = block.text().left(cursor.positionInBlock());

	RichText::BlockKind kind;
	if (typed == QLatin1String("- ") || typed == QLatin1String("* ")) kind = RichText::Bullet;
	else if (typed == QLatin1String("1. ") || typed == QLatin1String("1) ")) kind = RichText::Number;
	else if (typed == QLatin1String("```")) kind = RichText::CodeBlock;
	else if (typed == QLatin1String("> ") && here == RichText::Paragraph) kind = RichText::Quote;
	else return false;

	cursor.beginEditBlock();
	cursor.setPosition(block.position(), QTextCursor::KeepAnchor);
	cursor.removeSelectedText();
	RichText::setBlockKind(cursor.block(), kind, 1, RichText::isQuoted(cursor.block()));
	RichText::relinkLists(*document());
	cursor.endEditBlock();
	setTextCursor(cursor);

	if (kind == RichText::CodeBlock && cursor.block().length() <= 1)
		setCurrentCharFormat(RichText::codeBlockText());

	m_formattedAt = cursor.position();
	emit cursorPositionChanged();
	return true;
}

void Qdc::ComposerEdit::keyPressEvent(QKeyEvent* event)
{
	/* Backspace straight after a marker was taken for formatting gives the marker back. */
	const int formattedAt = std::exchange(m_formattedAt, -1);
	if (event->key() == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier
	    && formattedAt >= 0 && formattedAt == textCursor().position() && !textCursor().hasSelection())
	{
		undo();
		return;
	}

	QAbstractItemView* popup = m_completer->popup();

	/*
	 * While the popup is up it owns the keys that drive it. Enter in particular:
	 * it accepts the completion rather than sending the message, which is why
	 * this runs before the send handling below.
	 */
	if (popup && popup->isVisible())
	{
		switch (event->key())
		{
			case Qt::Key_Return:
			case Qt::Key_Enter:
			case Qt::Key_Tab:
			case Qt::Key_Escape:
			case Qt::Key_Up:
			case Qt::Key_Down:
				event->ignore();
				return;

			default:
				break;
		}
	}

	/*
	 * The buttons' own keys. Underline is taken and dropped: QTextEdit would draw it, and
	 * a message has no way to carry it.
	 */
	const bool bold = event->matches(QKeySequence::Bold);
	const bool italic = event->matches(QKeySequence::Italic);
	if (bold || italic || event->matches(QKeySequence::Underline))
	{
		if (bold) emit boldRequested();
		if (italic) emit italicRequested();
		event->accept();
		return;
	}

	const bool isReturn = (event->key() == Qt::Key_Return
	                       || event->key() == Qt::Key_Enter);

	/*
	 * Return sends a message and makes a paragraph in a post.
	 *
	 * A message is one thing said in a conversation and Return is how it is said, with
	 * Shift for the rare second line. A post is a document written at length - the
	 * extension's own example has a blank line in it - and typing one where every line
	 * break needs a modifier, over a key that fires it off half written, is the wrong
	 * way round. There the key that sends is the button, and Control or Command with
	 * Return for anybody who would rather not reach for it.
	 */
	const bool sendKey = m_returnSends
		? !(event->modifiers() & Qt::ShiftModifier)
		: (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier));

	if (isReturn && sendKey)
	{
		emit sendRequested();
		return;
	}

	const QTextCursor here = textCursor();
	const RichText::BlockKind kind = RichText::blockKind(here.block());
	const bool setApart = kind == RichText::Quote || kind == RichText::Bullet
		|| kind == RichText::Number;

	const bool empty = here.block().length() <= 1 && !here.hasSelection();

	/* An empty item under another item goes out a level first. */
	if ((isReturn && empty)
	    || (event->key() == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier
	        && here.atBlockStart() && !here.hasSelection()))
	{
		if (RichText::listDepth(here.block()) > 1 && indentItems(-1)) return;
	}

	/*
	 * Code has empty lines in it, so it takes two at its foot to leave it. Neither is
	 * left behind in it.
	 */
	const QTextBlock above = here.block().previous();
	if (isReturn && empty && kind == RichText::CodeBlock && above.isValid() && above.length() <= 1
	    && RichText::blockKind(above) == RichText::CodeBlock
	    && RichText::blockKind(here.block().next()) != RichText::CodeBlock)
	{
		QTextCursor cursor = here;
		cursor.beginEditBlock();
		cursor.deletePreviousChar();
		makeParagraph(cursor);
		cursor.endEditBlock();
		return;
	}

	/*
	 * Return on an empty item or an empty line of a quote is how a list or a quote is
	 * left, as in every other editor; otherwise the only way out is the button, and
	 * everything typed below goes on being part of what is above it.
	 */
	if (isReturn && setApart && empty)
	{
		makeParagraph(here);
		return;
	}

	/*
	 * And Backspace at the start of one puts that block back to prose, rather than
	 * joining it to the block above: the marker is the thing in front of the cursor.
	 */
	if (event->key() == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier
	    && here.atBlockStart() && !here.hasSelection()
	    && (setApart || (kind == RichText::CodeBlock
	                     && RichText::blockKind(above) != RichText::CodeBlock)))
	{
		makeParagraph(here);
		return;
	}

	/*
	 * Every new line is a block of its own, Shift+Return's too. QTextEdit makes that one
	 * a break within the block, and then lines that look apart are quoted and listed
	 * together.
	 */
	if (isReturn)
	{
		QTextCharFormat format = currentCharFormat();
		if (format.isAnchor() || format.isImageFormat()) format = QTextCharFormat();

		QTextCursor cursor = here;
		cursor.insertBlock(document()->findBlock(cursor.selectionStart()).blockFormat(), format);
		setTextCursor(cursor);
		return;
	}

	QTextEdit::keyPressEvent(event);

	if (m_richTextEnabled && (event->text() == QLatin1String(" ") || event->text() == QLatin1String("`"))
	    && formatTyped())
		return;

	const QString prefix = mentionPrefix();

	if (prefix.length() < MENTION_MINIMUM)
	{
		if (popup) popup->hide();
		return;
	}

	m_completer->setCompletionPrefix(prefix);

	if (m_completer->completionCount() == 0)
	{
		if (popup) popup->hide();
		return;
	}

	m_completer->complete();
}

Qdc::Composer::Composer(QWidget* parent)
	: QWidget(parent)
	, m_edit(new ComposerEdit(this))
	, m_emoji(new QToolButton(this))
	, m_send(new QToolButton(this))
	, m_bold(makeFormatButton(tr("B"), tr("Bold"), true, false, false))
	, m_italic(makeFormatButton(tr("I"), tr("Italic"), false, true, false))
	, m_strike(makeFormatButton(QStringLiteral("S"), tr("Strikethrough"), false, false, false))
	, m_code(makeFormatButton(tr("< >"), tr("Code"), false, false, true))
	, m_quote(makeFormatButton(tr("❝"), tr("Quote"), false, false, false))
	, m_codeBlock(makeFormatButton(tr("≣"), tr("Code block"), false, false, true))
	, m_attach(makeFormatButton(tr("📎"), tr("Attach a file"), false, false, false))
	, m_image(makeFormatButton(tr("🖼"), tr("Send a picture"), false, false, false))
	, m_bullets(makeFormatButton(tr("•"), tr("Bulleted list"), false, false, false))
	, m_numbers(makeFormatButton(tr("1."), tr("Numbered list"), false, false, false))
	, m_link(makeFormatButton(tr("🔗"), tr("Link"), false, false, false))
{
	m_edit->setPlaceholderText(tr("Write a message"));

	QHBoxLayout* bar = new QHBoxLayout;
	bar->setContentsMargins(0, 0, 0, 0);
	bar->setSpacing(2);

	/*
	 * Attaching belongs with the formatting: a file is offered as a markdown link, so it
	 * can only be sent where a message may say it is markdown at all.
	 */
	m_formatButtons = {m_bold, m_italic, m_strike, m_code, m_quote, m_codeBlock,
	                   m_bullets, m_numbers, m_link, m_attach, m_image};

	/*
	 * Checkable, because each one reports whether its formatting is in force where the
	 * cursor sits. refreshFormatState() keeps them honest as it moves.
	 */
	for (QToolButton* button : m_formatButtons) button->setCheckable(true);
	m_link->setCheckable(false);
	m_attach->setCheckable(false);
	m_image->setCheckable(false);

	connect(m_bold, &QToolButton::clicked, this, &Composer::toggleBold);
	connect(m_italic, &QToolButton::clicked, this, &Composer::toggleItalic);
	connect(m_strike, &QToolButton::clicked, this, &Composer::toggleStrike);
	connect(m_code, &QToolButton::clicked, this, &Composer::toggleCode);
	connect(m_edit, &ComposerEdit::boldRequested, m_bold, &QToolButton::click);
	connect(m_edit, &ComposerEdit::italicRequested, m_italic, &QToolButton::click);

	/*
	 * Shortcuts, not keys looked for in the box: Qt then finds Shift+7 also on a keyboard
	 * where that is typed as another character.
	 */
	m_keys = {
		{m_bold, QKeySequence(QKeySequence::Bold)},
		{m_italic, QKeySequence(QKeySequence::Italic)},
		{m_strike, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_X)},
		{m_code, QKeySequence(Qt::CTRL | Qt::Key_E)},
		{m_codeBlock, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E)},
		{m_link, QKeySequence(Qt::CTRL | Qt::Key_K)},
		{m_numbers, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_7)},
		{m_bullets, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_8)},
		{m_quote, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_9)}
	};
	for (QToolButton* button : m_formatButtons)
	{
		button->setToolTip(formatTip(button));
		if (!m_keys.contains(button)) continue;

		/* The box has these two itself; see ComposerEdit::keyPressEvent(). */
		if (button == m_bold || button == m_italic) continue;

		QShortcut* shortcut = new QShortcut(m_keys.value(button), m_edit);
		shortcut->setContext(Qt::WidgetShortcut);
		connect(shortcut, &QShortcut::activated, button, &QToolButton::click);
	}
	connect(m_quote, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::Quote);
	});
	connect(m_codeBlock, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::CodeBlock);
	});
	connect(m_bullets, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::Bullet);
	});
	connect(m_numbers, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::Number);
	});
	connect(m_link, &QToolButton::clicked, this, &Composer::insertLink);
	connect(m_attach, &QToolButton::clicked, this, [this] {
		m_wantsMedia = false;
		emit attachRequested();
	});

	connect(m_image, &QToolButton::clicked, this, [this] {
		m_wantsMedia = true;
		emit attachRequested();
	});

	/*
	 * A picture can only be sent where a message may say it is markdown, so on a hub
	 * that cannot carry the flag a pasted one is dropped rather than half-handled.
	 */
	connect(m_edit, &ComposerEdit::imagePasted, this,
	        [this](const QByteArray& data, const QString& suffix) {
		if (m_richTextEnabled) emit imagePasted(data, suffix);
	});

	connect(m_edit, &ComposerEdit::filesDropped, this,
	        [this](const QStringList& paths) {
		if (m_richTextEnabled) emit filesDropped(paths);
	});

	connect(m_edit, &QTextEdit::textChanged, this, [this] {
		const QString written = m_edit->toPlainText();
		if (written == m_written) return;

		m_written = written;
		if (!m_filling) emit edited(isEmpty());
	});

	connect(m_edit, &QTextEdit::cursorPositionChanged,
	        this, &Composer::refreshFormatState);
	connect(m_edit, &QTextEdit::currentCharFormatChanged,
	        this, &Composer::refreshFormatState);
	connect(m_edit, &QTextEdit::selectionChanged,
	        this, &Composer::refreshFormatState);

	m_emoji->setText(QStringLiteral("🙂"));
	m_emoji->setAccessibleName(tr("Emoji"));
	set_glyph_icon(m_emoji, QStringLiteral("🙂"));
	m_emoji->setAutoRaise(true);
	m_emoji->setToolTip(tr("Insert an emoji"));
	m_emoji->setCursor(Qt::PointingHandCursor);
	connect(m_emoji, &QToolButton::clicked, this, &Composer::showEmojiPicker);

	for (QToolButton* button : m_formatButtons) bar->addWidget(button);
	bar->addWidget(m_emoji);
	bar->addStretch(1);

	m_send->setObjectName(QStringLiteral("primaryButton"));
	m_send->setText(tr("Send"));
	m_send->setToolTip(tr("Send the message (Return; Shift+Return for a new line)"));
	m_send->setCursor(Qt::PointingHandCursor);
	m_send->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	connect(m_send, &QToolButton::clicked, this, &Composer::send);

	connect(m_edit, &ComposerEdit::sendRequested, this, &Composer::send);

	QHBoxLayout* row = new QHBoxLayout;
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(6);
	row->addWidget(m_edit, 1);
	row->addWidget(m_send, 0, Qt::AlignBottom);

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 4, 8, 8);
	layout->setSpacing(4);
	layout->addLayout(bar);
	layout->addLayout(row);

	refreshFormatState();
}

QToolButton* Qdc::Composer::makeFormatButton(const QString& label,
                                             const QString& tooltip,
                                             bool bold, bool italic,
                                             bool monospace)
{
	QToolButton* button = new QToolButton(this);
	button->setText(label);
	button->setToolTip(tooltip);
	button->setAccessibleName(tooltip);
	button->setAutoRaise(true);
	button->setCursor(Qt::PointingHandCursor);

	/*
	 * The label is styled the way the button acts - a bold B, an italic I - which
	 * is why these are text buttons rather than glyphs. Cheaper than four more
	 * paths, and it says what it does in any language.
	 */
	QFont face = button->font();
	face.setStrikeOut(label == QLatin1String("S"));
	face.setBold(bold);
	face.setItalic(italic);
	if (monospace) face.setFamily(RichText::monospaceFamily());
	button->setFont(face);

	if (is_picture(label)) set_glyph_icon(button, label);

	return button;
}

QString Qdc::Composer::formatTip(const QToolButton* button) const
{
	const QString name = button->accessibleName();
	const QKeySequence key = m_keys.value(button);
	if (key.isEmpty()) return name;

	return QStringLiteral("%1 (%2)").arg(name, key.toString(QKeySequence::NativeText));
}

void Qdc::Composer::setNicknames(const QStringList& nicknames)
{
	m_edit->setNicknames(nicknames);
}

void Qdc::Composer::setMediaResolver(std::function<RichText::LocalMedia(const QString& tth)> media)
{
	m_edit->setMediaResolver(std::move(media));
}

void Qdc::Composer::setPlaceholderText(const QString& text)
{
	m_edit->setPlaceholderText(text);
}

void Qdc::Composer::setSendable(bool sendable, const QString& reason)
{
	m_edit->setEnabled(sendable);
	m_send->setEnabled(sendable);
	m_emoji->setEnabled(sendable);

	for (QToolButton* button : m_formatButtons)
		button->setEnabled(sendable && m_richTextEnabled);

	m_edit->setPlaceholderText(sendable ? tr("Write a message") : reason);
}

void Qdc::Composer::setFill(Fill fill)
{
	const bool available = fill == Fill::Available;

	m_edit->setFillAvailable(available);

	/*
	 * The two go together: a box that fills a pane is one somebody writes a document in,
	 * and Return there belongs to the document. Sending it is the button, or Control and
	 * Command with Return.
	 */
	m_edit->setReturnSends(!available);

	m_send->setToolTip(available ? tr("Post this (%1 Return)",
	                                  "the modifier that sends when Return does not")
	                                  .arg(COMMAND)
	                             : tr("Send the message (Return; Shift+Return for a new line)"));

	/*
	 * And this widget with it, since a box told to take the height it is given is inside
	 * one that would otherwise still ask for only as much as its content needs.
	 */
	setSizePolicy(sizePolicy().horizontalPolicy(),
	              available ? QSizePolicy::Expanding : QSizePolicy::Preferred);

	/*
	 * The send button stays at the foot of the box either way. Aligned to the bottom it
	 * sits beside the last line of a message, which is where it belongs in a
	 * conversation and where it still belongs under a post.
	 */
	updateGeometry();
}

void Qdc::Composer::setRichTextEnabled(bool enabled)
{
	const QScopedValueRollback<bool> filling(m_filling, true);

	m_richTextEnabled = enabled;
	m_edit->setRichTextEnabled(enabled);

	for (QToolButton* button : m_formatButtons)
	{
		button->setEnabled(enabled && isSendable());

		/* accessibleName() is what the button does, set when it was made. */
		button->setToolTip(enabled ? formatTip(button)
		                           : tr("This hub cannot carry formatting"));
	}

	/*
	 * Formatting that cannot be sent must not sit in the box looking as though it will
	 * be. The markers are not left in its place either: that would send punctuation
	 * nobody typed.
	 */
	if (!enabled) flattenDocument();

	refreshFormatState();
}

bool Qdc::Composer::isRichTextEnabled() const
{
	return m_richTextEnabled;
}

bool Qdc::Composer::isSendable() const
{
	return m_send->isEnabled();
}

void Qdc::Composer::clear()
{
	const QScopedValueRollback<bool> filling(m_filling, true);

	m_edit->clear();

	/* clear() leaves the format at the cursor behind, so the next thing written would
	   open in whatever the last one ended in. */
	m_edit->setCurrentCharFormat(QTextCharFormat());
	refreshFormatState();
}

bool Qdc::Composer::isEmpty() const
{
	return m_edit->document()->isEmpty();
}

void Qdc::Composer::setDraft(const QString& message, bool richText)
{
	const QScopedValueRollback<bool> filling(m_filling, true);

	m_edit->clear();

	QTextCursor cursor(m_edit->document());
	if (richText)
		RichText::insertMarkdown(cursor, message, m_edit->composeOptions());
	else
		cursor.insertText(message);

	cursor.movePosition(QTextCursor::End);
	m_edit->setTextCursor(cursor);
	refreshFormatState();
}

void Qdc::Composer::setClearOnSend(bool clearing)
{
	m_clearOnSend = clearing;
}

void Qdc::Composer::setQuoted(const QString& body, bool richText)
{
	const QScopedValueRollback<bool> filling(m_filling, true);

	m_edit->clear();

	if (body.trimmed().isEmpty())
	{
		m_edit->setCurrentCharFormat(QTextCharFormat());
		refreshFormatState();
		return;
	}

	/*
	 * The quoted post goes in as what it is rather than as the characters it is written
	 * with. Put in as text, a body that was markdown arrives as literal asterisks and
	 * angle brackets: the reply then goes out as plain text where the quote is not a
	 * quote and the emphasis is not emphasis, and the moment anything in it is formatted
	 * the whole lot is escaped on the way back out - which is markdown for "these are
	 * not markers", and exactly the opposite of what was meant.
	 *
	 * So a body that said it was markdown is built into the box from its markdown -
	 * attachments as attachments and pictures as pictures - and one that did not is
	 * inserted as the literal text it is.
	 */
	QTextCursor cursor(m_edit->document());

	if (richText)
		RichText::insertMarkdown(cursor, body, m_edit->composeOptions());
	else
		cursor.insertText(body);

	/* And every block of it quoted, which is what makes it leave as a quote. */
	for (QTextBlock block = m_edit->document()->begin(); block.isValid(); block = block.next())
		RichText::setBlockKind(block, RichText::blockKind(block), RichText::listDepth(block), true);
	RichText::relinkLists(*m_edit->document());

	/*
	 * A paragraph of their own underneath, outside the quote, with the cursor in it -
	 * which is where somebody answering starts writing.
	 */
	cursor.movePosition(QTextCursor::End);
	cursor.insertBlock();

	QTextBlockFormat plain;
	cursor.setBlockFormat(plain);
	cursor.setCharFormat(QTextCharFormat());

	m_edit->setTextCursor(cursor);
	refreshFormatState();
}

void Qdc::Composer::setText(const QString& text)
{
	const QScopedValueRollback<bool> filling(m_filling, true);

	m_edit->setPlainText(text);

	/*
	 * At the end, which is where somebody who was given something to write under starts
	 * writing. Set explicitly because setPlainText() leaves the cursor at the top of the
	 * document, over the text rather than after it.
	 */
	QTextCursor cursor = m_edit->textCursor();
	cursor.movePosition(QTextCursor::End);
	m_edit->setTextCursor(cursor);

	refreshFormatState();
}

void Qdc::Composer::focusInput()
{
	m_edit->setFocus(Qt::OtherFocusReason);
}

bool Qdc::Composer::inForce(const std::function<bool(const QTextCharFormat&)>& has) const
{
	const QTextCursor cursor = m_edit->textCursor();
	if (!cursor.hasSelection()) return has(m_edit->currentCharFormat());

	const QList<Span> spans = selected_spans(cursor);
	for (const Span& span : spans)
		if (!has(span.format)) return false;

	return !spans.isEmpty();
}

void Qdc::Composer::reformat(const std::function<void(QTextCharFormat&)>& change)
{
	const QTextCursor cursor = m_edit->textCursor();

	if (cursor.hasSelection())
	{
		QTextCursor edit(m_edit->document());
		edit.beginEditBlock();
		for (Span& span : selected_spans(cursor))
		{
			change(span.format);
			edit.setPosition(span.position);
			edit.setPosition(span.position + span.length, QTextCursor::KeepAnchor);
			edit.setCharFormat(span.format);
		}
		edit.endEditBlock();
	}
	else if (RichText::blockKind(cursor.block()) != RichText::CodeBlock)
	{
		QTextCharFormat format = m_edit->currentCharFormat();
		change(format);
		m_edit->setCurrentCharFormat(format);
	}

	m_edit->setFocus(Qt::OtherFocusReason);
	refreshFormatState();
}

void Qdc::Composer::toggleBold()
{
	const bool on = !inForce(is_bold);
	reformat([on](QTextCharFormat& format) {
		format.setFontWeight(on ? QFont::Bold : QFont::Normal);
	});
}

void Qdc::Composer::toggleItalic()
{
	const bool on = !inForce(is_italic);
	reformat([on](QTextCharFormat& format) { format.setFontItalic(on); });
}

void Qdc::Composer::toggleStrike()
{
	const bool on = !inForce(is_struck);
	reformat([on](QTextCharFormat& format) { format.setFontStrikeOut(on); });
}

void Qdc::Composer::toggleCode()
{
	const bool on = !inForce(is_code);
	reformat([on](QTextCharFormat& format) { format = RichText::inlineCode(format, on); });
}

void Qdc::Composer::toggleBlockKind(RichText::BlockKind kind)
{
	const QTextCursor cursor = m_edit->textCursor();

	/* Pressing the button again puts the blocks back to prose, so one control applies and lifts. */
	const bool lifting = allOfKind(kind);
	const RichText::BlockKind to = lifting ? RichText::Paragraph : kind;
	const bool wasCode = RichText::blockKind(cursor.block()) == RichText::CodeBlock;

	QTextCursor edit(m_edit->document());
	edit.beginEditBlock();
	for (const QTextBlock& block : selected_blocks(cursor))
	{
		/* A quote is around what is in it: a list quoted is a list still, and one in a quote stays quoted. */
		const RichText::BlockKind had = RichText::blockKind(block);
		const int depth = qMax(1, RichText::listDepth(block));
		if (kind == RichText::Quote)
			RichText::setBlockKind(block, had == RichText::Quote ? RichText::Paragraph : had, depth, !lifting);
		else
			RichText::setBlockKind(block, to, depth, RichText::isQuoted(block));
	}
	RichText::relinkLists(*m_edit->document());
	edit.endEditBlock();

	/* An empty block has no text to take the format from. */
	const bool isCode = RichText::blockKind(cursor.block()) == RichText::CodeBlock;
	if (!cursor.hasSelection() && wasCode != isCode)
		m_edit->setCurrentCharFormat(isCode ? RichText::codeBlockText()
		                                                       : QTextCharFormat());

	m_edit->setFocus(Qt::OtherFocusReason);
	refreshFormatState();
}

bool Qdc::Composer::allOfKind(RichText::BlockKind kind) const
{
	for (const QTextBlock& block : selected_blocks(m_edit->textCursor()))
		if (kind == RichText::Quote ? !RichText::isQuoted(block)
		                            : RichText::blockKind(block) != kind) return false;

	return true;
}

void Qdc::Composer::insertLink()
{
	QTextCursor cursor = m_edit->textCursor();
	if (RichText::blockKind(cursor.block()) == RichText::CodeBlock) return;

	/* The link the cursor is in, all of it; or else what is selected, or the word it is in. */
	QString linked;
	if (!cursor.hasSelection())
	{
		const QTextCursor link = link_at(cursor);
		cursor = link;
		if (!link.hasSelection()) cursor.select(QTextCursor::WordUnderCursor);
	}
	for (const Span& span : selected_spans(cursor))
		if (linked.isEmpty()) linked = span.format.anchorHref();

	/* A file is linked to by its hash, which nobody edits. */
	if (RichText::readMagnet(QUrl(linked, QUrl::StrictMode)).isValid()) return;

	bool accepted = false;
	const QString typed = QInputDialog::getText(this, tr("Link"),
		linked.isEmpty() ? tr("Address:") : tr("Address (leave empty to remove the link):"),
		QLineEdit::Normal, linked, &accepted).trimmed();

	if (!accepted || (typed.isEmpty() && linked.isEmpty())) return;

	QUrl url(typed, QUrl::StrictMode);

	/* "example.org" is the web address it looks like. */
	if (url.scheme().isEmpty() && typed.contains(QLatin1Char('.')))
		url = QUrl(QStringLiteral("https://") + typed, QUrl::StrictMode);

	/*
	 * The same set the feed is willing to open, checked here so that a link nobody
	 * could follow is refused while it can still be corrected rather than arriving as
	 * dead text at the far end.
	 */
	if (!typed.isEmpty() && !RichText::isLinkable(url))
	{
		QMessageBox::information(this, tr("Link"),
			tr("'%1' is not an address QuickDC will open. Web addresses and hub "
			   "addresses work: http, https, adc, adcs and dchub.")
				.arg(typed));
		return;
	}

	m_edit->setLink(cursor, typed.isEmpty() ? QString() : url.toString());
	m_edit->setFocus(Qt::OtherFocusReason);
}

void Qdc::Composer::flattenDocument()
{
	QTextDocument* document = m_edit->document();

	QTextCursor cursor(document);
	cursor.beginEditBlock();

	cursor.select(QTextCursor::Document);
	cursor.setCharFormat(QTextCharFormat());

	for (QTextBlock block = document->begin(); block.isValid(); block = block.next())
	{
		/* Out of the list first, so no QTextList is left holding a block that is no
		   longer an item of it. */
		if (QTextList* list = block.textList()) list->remove(block);

		QTextCursor at(block);
		at.setBlockFormat(QTextBlockFormat());
	}

	cursor.endEditBlock();

	m_edit->setCurrentCharFormat(QTextCharFormat());
}

bool Qdc::Composer::wantsMedia() const
{
	return m_wantsMedia;
}

bool Qdc::Composer::acceptsMedia() const
{
	return m_richTextEnabled;
}

void Qdc::Composer::insertAttachment(const RichText::Attachment& file)
{
	if (!file.isValid()) return;

	QTextCursor cursor = m_edit->textCursor();

	/* A picture that is here is shown as itself; anything else is its own name, so the
	   link reads as the file rather than as whatever was selected when the button was
	   pressed. */
	cursor.clearSelection();
	RichText::insertAttachment(cursor, file, m_edit->composeOptions(), QTextCharFormat());

	QTextCharFormat plain;
	plain.setAnchor(false);
	plain.setAnchorHref(QString());
	plain.setFontUnderline(false);

	cursor.insertText(QStringLiteral(" "), plain);

	m_edit->setTextCursor(cursor);
	m_edit->setCurrentCharFormat(plain);
	m_edit->setFocus(Qt::OtherFocusReason);
}

void Qdc::Composer::refreshFormatState()
{
	const std::pair<QToolButton*, bool> states[] = {
		{m_bold, inForce(is_bold)},
		{m_italic, inForce(is_italic)},
		{m_strike, inForce(is_struck)},
		{m_code, inForce(is_code)},
		{m_quote, allOfKind(RichText::Quote)},
		{m_codeBlock, allOfKind(RichText::CodeBlock)},
		{m_bullets, allOfKind(RichText::Bullet)},
		{m_numbers, allOfKind(RichText::Number)}
	};

	for (const auto& [button, on] : states)
	{
		const QSignalBlocker blocker(button);
		button->setChecked(on);
	}
}

void Qdc::Composer::showEmojiPicker()
{
	/*
	 * A menu holding a grid, rather than a dialog: it dismisses itself on a click
	 * elsewhere and does not take focus away from the text box permanently.
	 */
	QMenu menu(this);

	QWidget* grid = new QWidget(&menu);
	QGridLayout* layout = new QGridLayout(grid);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(0);

	const QStringList& set = emoji_set();

	QList<QToolButton*> buttons;

	for (int n = 0; n < set.size(); ++n)
	{
		QToolButton* button = new QToolButton(grid);
		button->setText(set.at(n));
		button->setAutoRaise(true);
		button->setCursor(Qt::PointingHandCursor);
		button->setAccessibleName(set.at(n));

		QFont face = button->font();
		face.setPointSize(face.pointSize() + 4);
		button->setFont(face);

		const QString emoji = set.at(n);
		connect(button, &QToolButton::clicked, &menu, [this, &menu, emoji] {
			m_edit->insertPlainText(emoji);
			menu.close();
			m_edit->setFocus(Qt::OtherFocusReason);
		});

		buttons.append(button);
		layout->addWidget(button, n / EMOJI_COLUMNS, n % EMOJI_COLUMNS);
	}

	/*
	 * Square cells, all the size of the largest thing the style asks for. Asked rather
	 * than chosen: an emoji is drawn from a colour font whose glyphs are wider than the
	 * interface font's, and the padding around them comes from the stylesheet - so a
	 * size picked here would be a guess at two things this does not own, and a cell too
	 * small by a pixel makes the button elide the emoji away to an ellipsis.
	 */
	int cell = 0;
	for (const QToolButton* button : buttons)
	{
		const QSize wanted = button->sizeHint();
		cell = qMax(cell, qMax(wanted.width(), wanted.height()));
	}

	for (QToolButton* button : buttons) button->setFixedSize(cell, cell);

	QWidgetAction* action = new QWidgetAction(&menu);
	action->setDefaultWidget(grid);
	menu.addAction(action);

	menu.exec(m_emoji->mapToGlobal(QPoint(0, m_emoji->height())));
}

void Qdc::Composer::send()
{
	const QString plain = m_edit->toPlainText().trimmed();
	if (plain.isEmpty()) return;

	const bool richText = m_richTextEnabled && RichText::hasMarkup(*m_edit->document());

	/*
	 * Unformatted text is sent exactly as it was typed, which is the whole reason the
	 * flag exists: somebody who types *asterisks* has them arrive as asterisks, because
	 * nothing told the far end to read them as markup.
	 */
	const QString message = richText
		? RichText::toMarkdown(*m_edit->document()).trimmed()
		: plain;

	if (message.isEmpty()) return;

	emit sendRequested(message, richText);

	/*
	 * Emptied only where sending is the end of it. A message goes the moment it is
	 * sent and there is nothing left to decide; a post can be refused on the spot -
	 * for want of a subject, or because what it answers has just been withdrawn - and
	 * clearing here would take the words away as the reason for keeping them was being
	 * put on the screen. Where it is not cleared, the owner clears it once the thing
	 * has actually gone.
	 */
	if (m_clearOnSend) clear();
}
