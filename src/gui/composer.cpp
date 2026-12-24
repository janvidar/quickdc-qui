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
#include <QStringListModel>
#include <QTextBlock>
#include <QTextList>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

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
	 * Said to QTextEdit as well as remembered, because its own Ctrl+B, Ctrl+I and
	 * Ctrl+U are bound whatever the formatting buttons are doing, and those are not
	 * reached by disabling them.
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
	if (!source->hasHtml())
	{
		if (source->hasText()) insertPlainText(source->text());
		return;
	}

	QTextDocument parsed;
	parsed.setHtml(source->html());

	QTextCursor out = textCursor();
	out.beginEditBlock();

	bool firstBlock = true;

	for (QTextBlock block = parsed.begin(); block.isValid(); block = block.next())
	{
		if (!firstBlock) out.insertText(QStringLiteral("\n"));
		firstBlock = false;

		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QTextFragment fragment = it.fragment();
			if (!fragment.isValid()) continue;

			const QTextCharFormat had = fragment.charFormat();

			/*
			 * A picture is the one object a message can carry, and only one that names a
			 * file by its hash - a picture out of a web page is an address of somebody
			 * else's, and fetching it would tell them who looked.
			 */
			if (had.isImageFormat())
			{
				RichText::Attachment file =
					RichText::readMagnet(QUrl(had.anchorHref(), QUrl::StrictMode));
				file.inlineMedia = true;
				RichText::insertAttachment(out, file, composeOptions(), QTextCharFormat());
				continue;
			}

			QTextCharFormat kept;
			if (had.fontWeight() >= QFont::Bold) kept.setFontWeight(QFont::Bold);
			if (had.fontItalic()) kept.setFontItalic(true);

			/*
			 * A pasted monospace run is taken as inline code, which is what somebody
			 * copying a command out of a terminal or a code sample means by it.
			 */
			if (had.fontFixedPitch()
			    || had.property(Qdc::RichText::CodeProperty).toBool())
			{
				kept.setProperty(Qdc::RichText::CodeProperty, true);
				kept.setFontFixedPitch(true);
				kept.setFontFamilies({Qdc::RichText::monospaceFamily()});
			}

			/* A link is kept when QuickDC would open it, so pasting one from a
			   browser keeps its target rather than only its text. */
			const QUrl href(had.anchorHref(), QUrl::StrictMode);
			if (had.isAnchor() && Qdc::RichText::isLinkable(href))
			{
				kept.setAnchor(true);
				kept.setAnchorHref(href.toString());
				kept.setFontUnderline(true);
			}

			out.insertText(fragment.text(), kept);
		}
	}

	out.endEditBlock();
	setTextCursor(out);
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
	cursor.beginEditBlock();

	const QTextBlock block = cursor.block();
	if (QTextList* list = block.textList()) list->remove(block);

	QTextBlockFormat format = cursor.blockFormat();
	format.clearProperty(RichText::BlockKindProperty);
	format.setIndent(0);
	format.setLeftMargin(0);
	cursor.setBlockFormat(format);

	cursor.endEditBlock();
	setTextCursor(cursor);

	emit cursorPositionChanged();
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
		const RichText::BlockKind kind = RichText::blockKind(block);
		if (kind != RichText::Quote && kind != RichText::CodeBlock) continue;

		const QRectF rect = layout->blockBoundingRect(block).translated(offset);
		if (!rect.intersects(shown)) continue;

		(kind == RichText::Quote ? quotes : code).append(rect);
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

void Qdc::ComposerEdit::keyPressEvent(QKeyEvent* event)
{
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

	/*
	 * Return on an empty item or an empty line of a quote is how a list or a quote is
	 * left, as in every other editor; otherwise the only way out is the button, and
	 * everything typed below goes on being part of what is above it.
	 */
	if (isReturn && setApart && here.block().text().isEmpty() && !here.hasSelection())
	{
		makeParagraph(here);
		return;
	}

	/*
	 * And Backspace at the start of one puts that block back to prose, rather than
	 * joining it to the block above: the marker is the thing in front of the cursor.
	 */
	if (event->key() == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier
	    && setApart && here.atBlockStart() && !here.hasSelection())
	{
		makeParagraph(here);
		return;
	}

	/*
	 * Shift+Return is the only way to get a new line here, so inside a list it has to
	 * mean the next item. QTextEdit would otherwise insert a soft break, which leaves
	 * two lines sharing one bullet.
	 */
	if (isReturn && here.block().textList())
	{
		QTextCursor cursor = textCursor();
		cursor.insertBlock();
		setTextCursor(cursor);
		return;
	}

	QTextEdit::keyPressEvent(event);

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
	m_formatButtons = {m_bold, m_italic, m_code, m_quote, m_codeBlock,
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
	connect(m_code, &QToolButton::clicked, this, &Composer::toggleCode);
	connect(m_quote, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::Quote);
	});
	connect(m_codeBlock, &QToolButton::clicked, this, [this] {
		toggleBlockKind(RichText::CodeBlock);
	});
	connect(m_bullets, &QToolButton::clicked, this, [this] {
		toggleList(RichText::Bullet);
	});
	connect(m_numbers, &QToolButton::clicked, this, [this] {
		toggleList(RichText::Number);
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
	face.setBold(bold);
	face.setItalic(italic);
	if (monospace) face.setFamily(RichText::monospaceFamily());
	button->setFont(face);

	if (is_picture(label)) set_glyph_icon(button, label);

	return button;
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
	                                  .arg(QStringLiteral("⌘"))
	                             : QString());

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
		button->setToolTip(enabled ? button->accessibleName()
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

	/*
	 * And every block of it marked as a quote, which is what makes it leave as one. A
	 * list inside something being quoted is still quoted: its items keep their markers
	 * as text, since a quote is one kind of block and cannot be an item as well.
	 */
	cursor.movePosition(QTextCursor::Start);

	while (true)
	{
		const QTextBlock block = cursor.block();

		if (QTextList* list = block.textList())
		{
			const QString marker = list->format().style() == QTextListFormat::ListDecimal
				? QStringLiteral("%1. ").arg(list->itemNumber(block) + 1)
				: QStringLiteral("\u2022 ");
			list->remove(block);

			QTextCursor front(block);
			front.insertText(marker, QTextCharFormat());
		}

		QTextBlockFormat format = cursor.blockFormat();
		format.setProperty(RichText::BlockKindProperty, RichText::Quote);
		format.setIndent(0);
		format.setLeftMargin(12);
		cursor.setBlockFormat(format);

		if (!cursor.movePosition(QTextCursor::NextBlock)) break;
	}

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

void Qdc::Composer::toggleCharFormat(const QTextCharFormat& on,
                                     const QTextCharFormat& off, bool enable)
{
	QTextCursor cursor = m_edit->textCursor();

	/*
	 * With nothing selected the word under the cursor is taken, which is what makes
	 * the buttons useful without having to select first. An empty document has no word,
	 * and then the format applies to whatever is typed next.
	 */
	if (!cursor.hasSelection()) cursor.select(QTextCursor::WordUnderCursor);

	const QTextCharFormat& format = enable ? on : off;

	if (cursor.hasSelection())
		cursor.mergeCharFormat(format);
	else
		m_edit->mergeCurrentCharFormat(format);

	m_edit->setFocus(Qt::OtherFocusReason);
	refreshFormatState();
}

void Qdc::Composer::toggleBold()
{
	QTextCharFormat on;
	on.setFontWeight(QFont::Bold);

	QTextCharFormat off;
	off.setFontWeight(QFont::Normal);

	toggleCharFormat(on, off, m_bold->isChecked());
}

void Qdc::Composer::toggleItalic()
{
	QTextCharFormat on;
	on.setFontItalic(true);

	QTextCharFormat off;
	off.setFontItalic(false);

	toggleCharFormat(on, off, m_italic->isChecked());
}

void Qdc::Composer::toggleCode()
{
	/*
	 * The property is what marks a run as code; the monospace font is only how it
	 * looks. Detecting code from the family instead would mistake somebody who simply
	 * prefers a monospace font for somebody quoting a command.
	 */
	QTextCharFormat on;
	on.setProperty(RichText::CodeProperty, true);
	on.setFontFixedPitch(true);
	on.setFontFamilies({RichText::monospaceFamily()});

	QTextCharFormat off;
	off.setProperty(RichText::CodeProperty, false);
	off.setFontFixedPitch(false);
	off.setFontFamilies({m_edit->font().family()});

	toggleCharFormat(on, off, m_code->isChecked());
}

void Qdc::Composer::toggleBlockKind(RichText::BlockKind kind)
{
	QTextCursor cursor = m_edit->textCursor();

	const int from = cursor.selectionStart();
	const int to = cursor.selectionEnd();

	cursor.beginEditBlock();
	cursor.setPosition(from);

	/*
	 * Pressing the button again on a block that is already that kind puts it back to
	 * prose, so the same control both applies and lifts.
	 */
	const QVariant current = cursor.blockFormat().property(RichText::BlockKindProperty);
	const bool lifting = current.isValid()
		&& static_cast<RichText::BlockKind>(current.toInt()) == kind;

	while (true)
	{
		/* A block is one kind at a time, and a quote drawn with a bullet would be sent without it. */
		if (QTextList* list = cursor.block().textList()) list->remove(cursor.block());

		QTextBlockFormat format = cursor.blockFormat();
		format.setIndent(0);
		format.setProperty(RichText::BlockKindProperty,
		                   lifting ? RichText::Paragraph : kind);

		/* Indented so a quote or a code block reads as set apart while it is typed. */
		format.setLeftMargin(lifting ? 0 : 12);
		cursor.setBlockFormat(format);

		QTextCharFormat runs;
		if (kind == RichText::CodeBlock && !lifting)
		{
			runs.setFontFixedPitch(true);
			runs.setFontFamilies({RichText::monospaceFamily()});
		}
		else if (kind == RichText::CodeBlock)
		{
			runs.setFontFixedPitch(false);
			runs.setFontFamilies({m_edit->font().family()});
		}

		if (runs.propertyCount() > 0)
		{
			QTextCursor whole = cursor;
			whole.select(QTextCursor::BlockUnderCursor);
			whole.mergeCharFormat(runs);
		}

		if (cursor.block().position() + cursor.block().length() > to) break;
		if (!cursor.movePosition(QTextCursor::NextBlock)) break;
	}

	cursor.endEditBlock();

	m_edit->setFocus(Qt::OtherFocusReason);
	refreshFormatState();
}

Qdc::RichText::BlockKind Qdc::Composer::blockKindAtCursor() const
{
	return RichText::blockKind(m_edit->textCursor().block());
}

void Qdc::Composer::toggleList(RichText::BlockKind kind)
{
	QTextCursor cursor = m_edit->textCursor();

	const int from = cursor.selectionStart();
	const int to = cursor.selectionEnd();

	const bool lifting = blockKindAtCursor() == kind;

	cursor.beginEditBlock();
	cursor.setPosition(from);

	QTextList* list = nullptr;

	while (true)
	{
		const QTextBlock block = cursor.block();

		if (lifting)
		{
			if (QTextList* owner = block.textList()) owner->remove(block);

			QTextBlockFormat format = cursor.blockFormat();
			format.clearProperty(RichText::BlockKindProperty);
			format.setIndent(0);
			format.setLeftMargin(0);
			cursor.setBlockFormat(format);
		}
		else
		{
			/*
			 * One list for the whole run, so Qt numbers the items against each other
			 * rather than restarting at every block.
			 */
			if (!list)
			{
				QTextListFormat listFormat;
				listFormat.setStyle(kind == RichText::Number
					? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
				listFormat.setIndent(1);

				list = cursor.createList(listFormat);
			}
			else
			{
				list->add(block);
			}

			/*
			 * Merged rather than set: the block format is where list membership is
			 * recorded, and replacing it would take the block out of the list again.
			 */
			QTextBlockFormat mark;
			mark.setProperty(RichText::BlockKindProperty, kind);
			cursor.mergeBlockFormat(mark);
		}

		if (cursor.block().position() + cursor.block().length() > to) break;
		if (!cursor.movePosition(QTextCursor::NextBlock)) break;
	}

	cursor.endEditBlock();

	m_edit->setFocus(Qt::OtherFocusReason);
	refreshFormatState();
}

void Qdc::Composer::insertLink()
{
	QTextCursor cursor = m_edit->textCursor();

	if (!cursor.hasSelection()) cursor.select(QTextCursor::WordUnderCursor);

	const QString label = cursor.selectedText();

	bool accepted = false;
	const QString typed = QInputDialog::getText(this, tr("Link"),
		tr("Address:"), QLineEdit::Normal, QString(), &accepted);

	if (!accepted) return;

	const QUrl url(typed.trimmed(), QUrl::StrictMode);

	/*
	 * The same set the feed is willing to open, checked here so that a link nobody
	 * could follow is refused while it can still be corrected rather than arriving as
	 * dead text at the far end.
	 */
	if (!RichText::isLinkable(url))
	{
		QMessageBox::information(this, tr("Link"),
			tr("'%1' is not an address QuickDC will open. Web addresses and hub "
			   "addresses work: http, https, adc, adcs and dchub.")
				.arg(typed.trimmed()));
		return;
	}

	QTextCharFormat format;
	format.setAnchor(true);
	format.setAnchorHref(url.toString());
	format.setFontUnderline(true);

	cursor.insertText(label.isEmpty() ? url.toString() : label, format);

	/*
	 * The anchor format would otherwise carry on into whatever is typed next, which
	 * would quietly extend the link past its text.
	 */
	QTextCharFormat plain;
	plain.setAnchor(false);
	plain.setAnchorHref(QString());
	plain.setFontUnderline(false);
	m_edit->setCurrentCharFormat(plain);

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
	const QTextCharFormat format = m_edit->currentCharFormat();
	const RichText::BlockKind current = blockKindAtCursor();

	for (QToolButton* button : m_formatButtons)
	{
		const QSignalBlocker blocker(button);

		if (button == m_bold) button->setChecked(format.fontWeight() >= QFont::Bold);
		else if (button == m_italic) button->setChecked(format.fontItalic());
		else if (button == m_code)
			button->setChecked(format.property(RichText::CodeProperty).toBool());
		else if (button == m_quote) button->setChecked(current == RichText::Quote);
		else if (button == m_codeBlock)
			button->setChecked(current == RichText::CodeBlock);
		else if (button == m_bullets) button->setChecked(current == RichText::Bullet);
		else if (button == m_numbers) button->setChecked(current == RichText::Number);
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
