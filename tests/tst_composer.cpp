/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

/*
 * The composer, driven with keys and its own buttons, and held to one rule: what is
 * sent reads the way the box showed it.
 *
 * The box is a QTextDocument and what is sent is markdown, and the two have different
 * ideas of where a quote or a list ends. Each case here is one place they disagreed:
 * a reply that arrived inside the quote it answered, a bullet that was sent but not
 * drawn, one item drawn on two lines that was sent as two items.
 */

#include <gui/composer.h>
#include <gui/richtext.h>

#include <QImage>
#include <QTemporaryDir>
#include <QTextImageFormat>
#include <QMimeData>
#include <QSignalSpy>
#include <QTest>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QTextBlock>
#include <QTextList>
#include <QToolButton>

class TestComposer : public QObject {
	Q_OBJECT

private slots:
	void aReplyTypedUnderAQuoteIsNotPartOfIt();
	void returnOnAnEmptyQuoteLineLeavesTheQuote();
	void returnOnAnEmptyItemEndsTheList();
	void backspaceAtTheStartOfAnItemMakesItProse();
	void backspaceAtTheStartOfAQuoteLineMakesItProse();
	void aLineBreakInsideAnItemIsOneItem();
	void aBulletThatIsNotDrawnIsNotSent();
	void quotingAListItemTakesItOutOfTheList();

	void aQuotedPostIsSentAsItIsShown();
	void aQuotedPostWithAListKeepsTheReplyOutsideIt();
	void aPastedListIsSentAsItIsShown();
	void linesPastedIntoAListItemAreSentAsTheyAreShown();
	void linesPastedIntoAQuoteAreSentAsTheyAreShown();
	void pastedTextThatLooksLikeMarkupStaysText();

	void aQuoteIsDrawnWithABarAndTheReplyIsNot();

	void markdownComesBackOutOfTheBoxAsItWentIn_data();
	void markdownComesBackOutOfTheBoxAsItWentIn();
	void aQuotedPictureThatIsHereIsShownWhole();
	void aQuotedPictureThatIsNotHereIsStillSentAsAPicture();
	void aQuotedAttachmentIsSentAsTheFileNotAsItsChip();
	void aPictureAttachedIsShownAndSentAsOne();
};

namespace {

/* A composer as a board pane sets one up, or as a conversation does. */
struct Rig {
	Qdc::Composer composer;
	Qdc::ComposerEdit* edit = nullptr;

	explicit Rig(bool post)
	{
		edit = composer.findChild<Qdc::ComposerEdit*>();
		if (post)
		{
			composer.setFill(Qdc::Composer::Fill::Available);
			edit->setReturnSends(false);
		}
		composer.show();
		edit->setFocus();
	}

	void type(const QString& text) { QTest::keyClicks(edit, text); }

	void press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QTest::keyClick(edit, key, modifiers);
	}

	void click(const QString& name)
	{
		for (QToolButton* button : composer.findChildren<QToolButton*>())
		{
			if (button->toolTip() == name || button->accessibleName() == name)
			{
				button->click();
				return;
			}
		}
		QFAIL(qPrintable(QStringLiteral("no button named ") + name));
	}

	/* The cursor at the start, or the end, of the n'th block. */
	void putCursor(int blockNumber, bool atEnd)
	{
		QTextCursor cursor(edit->document()->findBlockByNumber(blockNumber));
		if (atEnd) cursor.movePosition(QTextCursor::EndOfBlock);
		edit->setTextCursor(cursor);
	}

	QTextBlock block(int number) const { return edit->document()->findBlockByNumber(number); }

	QString sent() const { return Qdc::RichText::toMarkdown(*edit->document()); }

	QString rendered() const
	{
		return Qdc::RichText::renderMarkdown(sent(), Qdc::RichText::RenderOptions());
	}
};

/* The bar the feed draws down a quote, and the marker in front of a bullet. */
const QString QUOTE_BAR = QStringLiteral("&#9615;");
const QString BULLET = QStringLiteral("&#8226;");

/*
 * What the box draws against what the feed draws of what is sent: the bullets, and
 * the quoted lines. The feed puts a bar on every line of a quote that has words on it,
 * and a bullet in front of every item. A difference is a message that reads otherwise
 * than it was written.
 */
bool shownIsSent(const Rig& rig, QString* why)
{
	int bullets = 0;
	int quoted = 0;

	for (QTextBlock block = rig.edit->document()->begin(); block.isValid(); block = block.next())
	{
		const Qdc::RichText::BlockKind kind = Qdc::RichText::blockKind(block);

		if (kind == Qdc::RichText::Bullet) bullets++;

		if (kind == Qdc::RichText::Quote)
		{
			QString text = block.text();
			text.replace(QChar::LineSeparator, QLatin1Char('\n'));
			for (const QString& line : text.split(QLatin1Char('\n')))
				if (!line.trimmed().isEmpty()) quoted++;
		}
	}

	const QString html = rig.rendered();
	const int sentBullets = html.count(BULLET);
	const int sentBars = html.count(QUOTE_BAR);

	if (sentBullets == bullets && sentBars == quoted) return true;

	*why = QStringLiteral("shown: %1 bullets, %2 quoted lines; sent: %3 bullets, %4 quoted lines\n%5")
		.arg(bullets).arg(quoted).arg(sentBullets).arg(sentBars).arg(rig.sent());
	return false;
}

#define QVERIFY_SHOWN_IS_SENT(rig) \
	do { QString why; QVERIFY2(shownIsSent(rig, &why), qPrintable(why)); } while (0)

/* Through the clipboard and the box's own paste, as somebody pasting does. The clipboard takes the data. */
void paste(Rig& rig, QMimeData* data)
{
	QApplication::clipboard()->setMimeData(data);
	rig.edit->paste();
}


/* A picture file, and a lookup that finds it by any hash, as the hub view's does by the right one. */
struct Picture {
	QTemporaryDir dir;
	QString path;

	Picture()
	{
		path = dir.filePath(QStringLiteral("picture.png"));
		QImage image(800, 500, QImage::Format_RGB32);
		image.fill(QColor(0x3a, 0x7b, 0xd5));
		image.save(path);
	}

	std::function<Qdc::RichText::LocalMedia(const QString&)> resolver() const
	{
		const QString at = path;
		return [at](const QString&) {
			Qdc::RichText::LocalMedia here;
			here.path = at;
			here.size = QSize(800, 500);
			return here;
		};
	}
};

const QString MAGNET = QStringLiteral(
	"magnet:?xt=urn:tree:tiger:AAXFLX5NO4T54FMVTGZ6UXER2QKN6J2IGGL3W7A&dn=pasted.png&xl=123456");

/* The picture objects in the box, as Qt holds them. */
QList<QTextImageFormat> pictures(const Rig& rig)
{
	QList<QTextImageFormat> found;
	for (QTextBlock block = rig.edit->document()->begin(); block.isValid(); block = block.next())
		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
			if (it.fragment().charFormat().isImageFormat())
				found.append(it.fragment().charFormat().toImageFormat());
	return found;
}

}

void TestComposer::aReplyTypedUnderAQuoteIsNotPartOfIt()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("What the post said.\n\nAnd its second paragraph."), false);
	rig.type(QStringLiteral("My answer."));

	QCOMPARE(rig.sent(), QStringLiteral(
		"> What the post said.\n> \n> And its second paragraph.\n\nMy answer."));

	/* The two quoted lines carry the bar, and the answer does not: read inside the quote, it would be a third. */
	const QString html = rig.rendered();
	QCOMPARE(html.count(QUOTE_BAR), 2);
	QVERIFY2(html.contains(QStringLiteral("My answer.")), qPrintable(html));
}

void TestComposer::returnOnAnEmptyQuoteLineLeavesTheQuote()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("What the post said."), false);

	/* Return at the end of the quote goes on quoting, which is what the box shows... */
	rig.putCursor(0, true);
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Quote);

	/* ...and Return again, on the empty line, is the way out of it. */
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Paragraph);
	QCOMPARE(rig.block(1).blockFormat().leftMargin(), 0.0);

	rig.type(QStringLiteral("My answer."));
	QVERIFY2(rig.sent().startsWith(QStringLiteral("> What the post said.\n\nMy answer.")),
	         qPrintable(rig.sent()));
}

void TestComposer::returnOnAnEmptyItemEndsTheList()
{
	Rig rig(true);
	rig.type(QStringLiteral("one"));
	rig.click(QStringLiteral("Bulleted list"));
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("two"));

	rig.press(Qt::Key_Return);
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("after"));

	QCOMPARE(rig.sent(), QStringLiteral("- one\n- two\n\nafter"));
	QVERIFY(!rig.block(2).textList());
	QCOMPARE(rig.rendered().count(BULLET), 2);
}

void TestComposer::backspaceAtTheStartOfAnItemMakesItProse()
{
	Rig rig(true);
	rig.type(QStringLiteral("one"));
	rig.click(QStringLiteral("Bulleted list"));
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("two"));

	rig.putCursor(1, false);
	rig.press(Qt::Key_Backspace);

	/* Prose to look at, and prose on the wire: not a bullet that is sent but not drawn. */
	QVERIFY(!rig.block(1).textList());
	QCOMPARE(rig.block(1).blockFormat().indent(), 0);
	QCOMPARE(rig.sent(), QStringLiteral("- one\n\ntwo"));
	QCOMPARE(rig.rendered().count(BULLET), 1);
}

void TestComposer::backspaceAtTheStartOfAQuoteLineMakesItProse()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("first\nsecond"), false);

	rig.putCursor(1, false);
	rig.press(Qt::Key_Backspace);

	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Paragraph);
	QCOMPARE(rig.block(1).text(), QStringLiteral("second"));
	QVERIFY2(rig.sent().startsWith(QStringLiteral("> first\n\nsecond")), qPrintable(rig.sent()));
}

void TestComposer::aLineBreakInsideAnItemIsOneItem()
{
	/* A conversation's box, where Shift+Return is the line break. */
	Rig rig(false);
	rig.type(QStringLiteral("first line"));
	rig.press(Qt::Key_Return, Qt::ShiftModifier);
	rig.type(QStringLiteral("second line"));

	rig.click(QStringLiteral("Bulleted list"));

	/* One bullet in the box, so one bullet on the wire, with both lines under it. */
	QCOMPARE(rig.sent(), QStringLiteral("- first line\n  second line"));
	QCOMPARE(rig.rendered().count(BULLET), 1);
	QVERIFY2(rig.rendered().contains(QStringLiteral("second line")), qPrintable(rig.rendered()));
}

void TestComposer::aBulletThatIsNotDrawnIsNotSent()
{
	/*
	 * A block marked as an item that Qt has no list for, which is what Qt leaves when it
	 * edits a list on its own. Nothing draws a marker for it, so nothing sends one.
	 */
	QTextDocument document;
	QTextCursor cursor(&document);

	QTextBlockFormat stale;
	stale.setProperty(Qdc::RichText::BlockKindProperty, Qdc::RichText::Bullet);
	cursor.setBlockFormat(stale);
	cursor.insertText(QStringLiteral("just prose"));

	QCOMPARE(Qdc::RichText::blockKind(document.begin()), Qdc::RichText::Paragraph);
	QCOMPARE(Qdc::RichText::toMarkdown(document), QStringLiteral("just prose"));
	QVERIFY(!Qdc::RichText::hasMarkup(document));
}

void TestComposer::quotingAListItemTakesItOutOfTheList()
{
	Rig rig(true);
	rig.type(QStringLiteral("item"));
	rig.click(QStringLiteral("Bulleted list"));
	QVERIFY(rig.block(0).textList());

	rig.click(QStringLiteral("Quote"));

	/* One kind at a time: a quote, with no bullet drawn in front of it. */
	QVERIFY(!rig.block(0).textList());
	QCOMPARE(Qdc::RichText::blockKind(rig.block(0)), Qdc::RichText::Quote);
	QCOMPARE(rig.sent(), QStringLiteral("> item"));
}

void TestComposer::aQuotedPostIsSentAsItIsShown()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("Some **bold** news.\n\nAnd `code` too."), true);
	rig.type(QStringLiteral("Answer."));

	QVERIFY_SHOWN_IS_SENT(rig);

	/* The emphasis leaves as emphasis, and the answer outside the quote. */
	QVERIFY2(rig.sent().contains(QStringLiteral("> Some **bold** news.")), qPrintable(rig.sent()));
	QVERIFY2(rig.sent().endsWith(QStringLiteral("\n\nAnswer.")), qPrintable(rig.sent()));
}

void TestComposer::aQuotedPostWithAListKeepsTheReplyOutsideIt()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("Points:\n\n- first\n- second"), true);
	rig.type(QStringLiteral("Agreed on both."));

	QVERIFY_SHOWN_IS_SENT(rig);
	QVERIFY2(rig.sent().endsWith(QStringLiteral("\n\nAgreed on both.")), qPrintable(rig.sent()));
}

void TestComposer::aPastedListIsSentAsItIsShown()
{
	Rig rig(true);

	QMimeData* data = new QMimeData;
	data->setHtml(QStringLiteral("<ul><li>alpha</li><li><b>beta</b></li></ul><p>after</p>"));
	data->setText(QStringLiteral("alpha\nbeta\nafter"));
	paste(rig, data);

	QVERIFY_SHOWN_IS_SENT(rig);
	QVERIFY2(rig.sent().contains(QStringLiteral("**beta**")), qPrintable(rig.sent()));
}

void TestComposer::linesPastedIntoAListItemAreSentAsTheyAreShown()
{
	Rig rig(true);
	rig.type(QStringLiteral("one"));
	rig.click(QStringLiteral("Bulleted list"));
	rig.press(Qt::Key_Return);

	QMimeData* data = new QMimeData;
	data->setText(QStringLiteral("two\nthree"));
	paste(rig, data);

	QVERIFY_SHOWN_IS_SENT(rig);

	QMimeData* html = new QMimeData;
	html->setHtml(QStringLiteral("<p>four</p><p><i>five</i></p>"));
	paste(rig, html);

	QVERIFY_SHOWN_IS_SENT(rig);
}

void TestComposer::linesPastedIntoAQuoteAreSentAsTheyAreShown()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("quoted"), false);
	rig.putCursor(0, true);

	QMimeData* data = new QMimeData;
	data->setText(QStringLiteral(" more\nand a line\n\nafter a gap"));
	paste(rig, data);

	QVERIFY_SHOWN_IS_SENT(rig);
}

void TestComposer::pastedTextThatLooksLikeMarkupStaysText()
{
	Rig rig(true);

	const QString text = QStringLiteral("- not a list\n> not a quote\n**not bold**");

	QMimeData* data = new QMimeData;
	data->setText(text);
	paste(rig, data);

	/* Nothing was formatted, so it goes as the text it is, and is read as that. */
	QVERIFY(!Qdc::RichText::hasMarkup(*rig.edit->document()));
	QCOMPARE(rig.edit->toPlainText(), text);
	QVERIFY_SHOWN_IS_SENT(rig);
}

void TestComposer::aQuoteIsDrawnWithABarAndTheReplyIsNot()
{
	Rig rig(true);
	rig.composer.resize(400, 200);
	rig.composer.setQuoted(QStringLiteral("quoted words"), false);

	/*
	 * The reply's line left empty: it starts at the margin, so a letter typed on it
	 * reaches into the column the bar is drawn in, as Windows's font does.
	 */
	QApplication::processEvents();

	const QImage drawn = rig.edit->viewport()->grab().toImage();
	const QAbstractTextDocumentLayout* layout = rig.edit->document()->documentLayout();
	const int x = static_cast<int>(rig.edit->document()->documentMargin()) + 3;

	const auto inkAt = [&](int block) {
		const QRectF rect = layout->blockBoundingRect(rig.block(block));
		return drawn.pixelColor(x, static_cast<int>(rect.center().y()));
	};

	/* Beside the quote, the bar; beside the reply, the same empty background as below all the text. */
	const QColor background = drawn.pixelColor(x, drawn.height() - 2);
	QVERIFY2(inkAt(0) != background, qPrintable(inkAt(0).name()));
	QCOMPARE(inkAt(1), background);
}

void TestComposer::markdownComesBackOutOfTheBoxAsItWentIn_data()
{
	QTest::addColumn<QString>("markdown");

	QTest::newRow("emphasis") << QStringLiteral("plain **bold** *italic* `code` end");
	QTest::newRow("paragraphs") << QStringLiteral("first\n\nsecond");
	QTest::newRow("lines") << QStringLiteral("one line\nthe next");
	QTest::newRow("bullets") << QStringLiteral("- one\n- two");
	QTest::newRow("numbers") << QStringLiteral("1. one\n2. two");
	QTest::newRow("list then prose") << QStringLiteral("- one\n\nafter");
	QTest::newRow("quote") << QStringLiteral("> quoted\n\nreply");
	QTest::newRow("code block") << QStringLiteral("```\nint x;\n```");
	QTest::newRow("link") << QStringLiteral("see [the site](https://example.org/) now");
	QTest::newRow("attachment") << QStringLiteral("[pasted.png](") + MAGNET + QStringLiteral(")");
	QTest::newRow("picture") << QStringLiteral("![pasted.png](") + MAGNET + QStringLiteral(")");
}

void TestComposer::markdownComesBackOutOfTheBoxAsItWentIn()
{
	QFETCH(QString, markdown);

	QTextDocument document;
	QTextCursor cursor(&document);
	Qdc::RichText::insertMarkdown(cursor, markdown, Qdc::RichText::ComposeOptions());

	QCOMPARE(Qdc::RichText::toMarkdown(document), markdown);
}

void TestComposer::aQuotedPictureThatIsHereIsShownWhole()
{
	Picture picture;
	Rig rig(true);
	rig.composer.setMediaResolver(picture.resolver());

	rig.composer.setQuoted(QStringLiteral("Look:\n\n![pasted.png](") + MAGNET + QStringLiteral(")"), true);
	rig.type(QStringLiteral("Nice."));

	/* The picture itself, scaled to fit but far taller than a line - not a strip of its top. */
	const QList<QTextImageFormat> shown = pictures(rig);
	QCOMPARE(shown.size(), 1);
	QVERIFY2(shown.first().height() >= 100, qPrintable(QString::number(shown.first().height())));
	QVERIFY(qAbs(shown.first().width() / shown.first().height() - 800.0 / 500.0) < 0.05);

	/* And sent as the picture it is, quoted, with the answer after it. */
	QVERIFY2(rig.sent().contains(QStringLiteral("> ![pasted.png](") + MAGNET + QStringLiteral(")")),
	         qPrintable(rig.sent()));
	QVERIFY2(rig.sent().endsWith(QStringLiteral("\n\nNice.")), qPrintable(rig.sent()));
}

void TestComposer::aQuotedPictureThatIsNotHereIsStillSentAsAPicture()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("![pasted.png](") + MAGNET + QStringLiteral(")"), true);

	/* Its name in the box, since there is nothing to draw; the '!' kept on the wire. */
	QVERIFY(pictures(rig).isEmpty());
	QVERIFY2(rig.edit->toPlainText().contains(QStringLiteral("pasted.png")), qPrintable(rig.edit->toPlainText()));
	QVERIFY2(rig.sent().startsWith(QStringLiteral("> ![pasted.png](") + MAGNET), qPrintable(rig.sent()));
}

void TestComposer::aQuotedAttachmentIsSentAsTheFileNotAsItsChip()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("[pasted.png](") + MAGNET + QStringLiteral(")"), true);

	/* The file's name as the link's words: no size, no glyph, nothing of how the feed draws it. */
	QVERIFY2(rig.sent().startsWith(QStringLiteral("> [pasted.png](") + MAGNET + QStringLiteral(")")),
	         qPrintable(rig.sent()));
	QVERIFY2(!rig.sent().contains(QStringLiteral("KiB")), qPrintable(rig.sent()));
}

void TestComposer::aPictureAttachedIsShownAndSentAsOne()
{
	Picture picture;
	Rig rig(true);
	rig.composer.setMediaResolver(picture.resolver());

	Qdc::RichText::Attachment file = Qdc::RichText::readMagnet(QUrl(MAGNET));
	file.inlineMedia = true;
	rig.composer.insertAttachment(file);

	QCOMPARE(pictures(rig).size(), 1);
	QVERIFY2(rig.sent().startsWith(QStringLiteral("![pasted.png](") + MAGNET + QStringLiteral(")")),
	         qPrintable(rig.sent()));
	QVERIFY(Qdc::RichText::hasMarkup(*rig.edit->document()));

	/* Copied and pasted again, within the box, it is still the picture. */
	rig.edit->selectAll();
	rig.edit->copy();
	rig.edit->clear();
	rig.edit->paste();

	QCOMPARE(pictures(rig).size(), 1);
	QVERIFY2(rig.sent().startsWith(QStringLiteral("![pasted.png](") + MAGNET), qPrintable(rig.sent()));
}

QTEST_MAIN(TestComposer)

#include "tst_composer.moc"
