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
#include <QInputDialog>
#include <QKeyEvent>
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
#include <QTimer>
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
	void aListItemQuotedIsAnItemStill();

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

	void aLineTypedBelowOthersIsQuotedAlone();
	void aLineSelectedFromTheEndOfTheOneAboveIsQuotedAlone();
	void listsCutAndPastedAreStillLists_data();
	void listsCutAndPastedAreStillLists();
	void partOfAnItemIsPastedAsWords();
	void aListPastedAfterProseStartsOnItsOwnLine();
	void aNestedListFromAPageIsPastedAsOne();
	void tabPutsAnItemUnderTheOneAbove();
	void theFirstItemHasNothingToGoUnder();
	void whatIsUnderAnItemMovesWithIt();
	void tabMovesTheFocusWhereThereIsNothingToIndent();
	void tabIndentsCode();
	void aCodeBlockIsOneBlock();
	void returnTwiceLeavesACodeBlock();
	void textPastedIntoCodeStaysLiteral();
	void theKeysForBoldAndItalic();
	void underlineIsNotOffered();
	void aSelectionMadeBackwardsIsLiftedToo();
	void inlineCodeIsDrawnOnAPanel();
	void anIndentIsUndoneInOne();
	void anEmptyItemUnderAnotherIsNotAHeading();

	void markersTypedAreFormatting_data();
	void markersTypedAreFormatting();
	void backspaceGivesTheMarkerBack();
	void markersElsewhereAreText();
	void anAddressPastedOverWordsLinksThem();
	void aLinkIsChangedAndRemoved();
	void everyButtonWithAKeyAnswersToIt();
	void aQuotedListIsLeftOneStepAtATime();
	void aQuotedPostKeepsItsStructure();
	void theSendKeyIsNamedForThisSystem();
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

		if (Qdc::RichText::isQuoted(block))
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
	Rig rig(false);
	rig.composer.setDraft(QStringLiteral("- first line\n  second line"), true);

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

void TestComposer::aListItemQuotedIsAnItemStill()
{
	Rig rig(true);
	rig.type(QStringLiteral("item"));
	rig.click(QStringLiteral("Bulleted list"));
	QVERIFY(rig.block(0).textList());

	rig.click(QStringLiteral("Quote"));

	/* Drawn as both, and sent as both. */
	QVERIFY(rig.block(0).textList());
	QVERIFY(Qdc::RichText::isQuoted(rig.block(0)));
	QCOMPARE(rig.sent(), QStringLiteral("> - item"));
	QVERIFY_SHOWN_IS_SENT(rig);

	/* Each is taken off by its own button. */
	rig.click(QStringLiteral("Bulleted list"));
	QCOMPARE(rig.sent(), QStringLiteral("> item"));
	rig.click(QStringLiteral("Bulleted list"));
	rig.click(QStringLiteral("Quote"));
	QCOMPARE(rig.sent(), QStringLiteral("- item"));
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
	QTest::newRow("struck") << QStringLiteral("a ~~b **c** `d`~~ e");
	QTest::newRow("list in a quote") << QStringLiteral("> intro\n> \n> 1. one\n>    - under\n> 2. two\n> \n> after\n\nreply");
	QTest::newRow("code in a quote") << QStringLiteral("> ```\n> if (x)\n>     y();\n> ```\n\nreply");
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

/* What is written, one line at a time, with the key that starts a new line in this box. */
static void writeLines(Rig& rig, const QStringList& lines, Qt::KeyboardModifiers newLine)
{
	for (qsizetype n = 0; n < lines.size(); n++)
	{
		if (n > 0) rig.press(Qt::Key_Return, newLine);
		rig.type(lines[n]);
	}
}

static void select(Rig& rig, int from, int to)
{
	QTextCursor cursor = rig.edit->textCursor();
	cursor.setPosition(from);
	cursor.setPosition(to, QTextCursor::KeepAnchor);
	rig.edit->setTextCursor(cursor);
}

/* The number or bullet Qt draws in front of a block. */
static QString marker(const Rig& rig, int block)
{
	const QTextBlock at = rig.block(block);
	return at.textList() ? at.textList()->itemText(at) : QString();
}

void TestComposer::aLineTypedBelowOthersIsQuotedAlone()
{
	Rig rig(false);
	writeLines(rig, {QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three")}, Qt::ShiftModifier);

	select(rig, 8, 13);
	rig.click(QStringLiteral("Quote"));
	QCOMPARE(rig.sent(), QStringLiteral("one\ntwo\n> three"));

	rig.click(QStringLiteral("Quote"));
	rig.click(QStringLiteral("Bulleted list"));
	QCOMPARE(rig.sent(), QStringLiteral("one\ntwo\n- three"));
}

void TestComposer::aLineSelectedFromTheEndOfTheOneAboveIsQuotedAlone()
{
	Rig rig(true);
	writeLines(rig, {QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three")}, Qt::NoModifier);

	/* From the end of "one" to the start of "three": "two", and a line break at each end. */
	select(rig, 3, 8);
	rig.click(QStringLiteral("Quote"));
	QCOMPARE(rig.sent(), QStringLiteral("one\n> two\n\nthree"));
}

void TestComposer::listsCutAndPastedAreStillLists_data()
{
	QTest::addColumn<QString>("markdown");

	QTest::newRow("bullets") << QStringLiteral("- one\n- **two**\n- three");
	QTest::newRow("numbers") << QStringLiteral("1. one\n2. two\n3. three");
	QTest::newRow("nested") << QStringLiteral("1. one\n   - under\n     - deeper\n   - again\n2. two");
	QTest::newRow("one item") << QStringLiteral("- one");
	QTest::newRow("prose around") << QStringLiteral("before\n\n- one\n- two\n\nafter");
	QTest::newRow("quote") << QStringLiteral("> quoted\n\nreply");
	QTest::newRow("code block") << QStringLiteral("```\nif (x) {\n    y();\n\n}\n```\n\nafter");
	QTest::newRow("runs") << QStringLiteral("a `b c` *d* [e](https://example.org/)");
}

void TestComposer::listsCutAndPastedAreStillLists()
{
	QFETCH(QString, markdown);

	Rig rig(true);
	rig.composer.setDraft(markdown, true);
	QCOMPARE(rig.sent(), markdown);

	rig.edit->selectAll();
	rig.edit->cut();
	QVERIFY(rig.composer.isEmpty());
	rig.edit->paste();
	QCOMPARE(rig.sent(), markdown);

	/* And in another box, with nothing in it. */
	Rig other(true);
	other.edit->paste();
	QCOMPARE(other.sent(), markdown);
}

void TestComposer::partOfAnItemIsPastedAsWords()
{
	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("- one two\n\nafter"), true);
	rig.type(QStringLiteral(" "));
	select(rig, 4, 7);
	rig.edit->copy();
	rig.edit->moveCursor(QTextCursor::End);
	rig.edit->paste();

	QCOMPARE(rig.sent(), QStringLiteral("- one two\n\nafter two"));
}

void TestComposer::aListPastedAfterProseStartsOnItsOwnLine()
{
	Rig source(true);
	source.composer.setDraft(QStringLiteral("- a\n- b"), true);
	source.edit->selectAll();
	source.edit->copy();

	Rig rig(true);
	rig.type(QStringLiteral("beforeafter"));
	rig.edit->setTextCursor([&] { QTextCursor c = rig.edit->textCursor(); c.setPosition(6); return c; }());
	rig.edit->paste();
	QCOMPARE(rig.sent(), QStringLiteral("before\n- a\n- b\n\nafter"));

	/* Into a list, the items join it at the level they are put in. */
	Rig nested(true);
	nested.composer.setDraft(QStringLiteral("1. x\n   - y"), true);
	nested.press(Qt::Key_Return);
	nested.edit->paste();
	QCOMPARE(nested.sent(), QStringLiteral("1. x\n   - y\n   - a\n   - b"));
}

void TestComposer::aNestedListFromAPageIsPastedAsOne()
{
	Rig rig(true);
	QMimeData* data = new QMimeData;
	data->setHtml(QStringLiteral("<p>Steps</p><ol><li>one<ul><li>under</li></ul></li><li>two</li></ol><pre>int x;\n  y;</pre>"));
	paste(rig, data);

	QCOMPARE(rig.sent(), QStringLiteral("Steps\n1. one\n   - under\n2. two\n```\nint x;\n  y;\n```"));
}

void TestComposer::tabPutsAnItemUnderTheOneAbove()
{
	Rig rig(true);
	rig.click(QStringLiteral("Numbered list"));
	writeLines(rig, {QStringLiteral("one"), QStringLiteral("sub")}, Qt::NoModifier);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.composer.focusWidget(), rig.edit);
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("sub again"));
	rig.press(Qt::Key_Return);
	rig.press(Qt::Key_Backtab, Qt::ShiftModifier);
	rig.type(QStringLiteral("two"));

	QCOMPARE(rig.sent(), QStringLiteral("1. one\n   1. sub\n   2. sub again\n2. two"));
	QCOMPARE(marker(rig, 1), QStringLiteral("1."));
	QCOMPARE(marker(rig, 2), QStringLiteral("2."));
	QCOMPARE(marker(rig, 3), QStringLiteral("2."));

	/* Return on an empty item goes out one level at a time, and then out of the list. */
	rig.press(Qt::Key_Return);
	rig.press(Qt::Key_Tab);
	QCOMPARE(Qdc::RichText::listDepth(rig.block(4)), 2);
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::listDepth(rig.block(4)), 1);
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::listDepth(rig.block(4)), 0);
}

void TestComposer::theFirstItemHasNothingToGoUnder()
{
	Rig rig(true);
	rig.click(QStringLiteral("Bulleted list"));
	rig.type(QStringLiteral("one"));
	rig.press(Qt::Key_Tab);

	QCOMPARE(rig.sent(), QStringLiteral("- one"));
	QCOMPARE(rig.composer.focusWidget(), rig.edit);

	/* Nor can one go two levels under the one above. */
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("two"));
	rig.press(Qt::Key_Tab);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("- one\n  - two"));
	QCOMPARE(Qdc::RichText::listDepth(rig.block(1)), 2);
}

void TestComposer::whatIsUnderAnItemMovesWithIt()
{
	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("- a\n- b\n  - under b\n- c"), true);
	rig.putCursor(1, true);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("- a\n  - b\n    - under b\n- c"));

	rig.press(Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(rig.sent(), QStringLiteral("- a\n- b\n  - under b\n- c"));

	/* Several at once. */
	select(rig, rig.block(1).position(), rig.block(3).position() + 1);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("- a\n  - b\n    - under b\n  - c"));
}

void TestComposer::tabMovesTheFocusWhereThereIsNothingToIndent()
{
	Rig rig(true);
	rig.type(QStringLiteral("prose"));
	rig.press(Qt::Key_Tab);
	QVERIFY(rig.composer.focusWidget() != rig.edit);
	QCOMPARE(rig.sent(), QStringLiteral("prose"));

	rig.edit->setFocus();
	rig.click(QStringLiteral("Bulleted list"));
	rig.press(Qt::Key_Backtab, Qt::ShiftModifier);
	QVERIFY(rig.composer.focusWidget() != rig.edit);
	QCOMPARE(rig.sent(), QStringLiteral("- prose"));
}

void TestComposer::tabIndentsCode()
{
	Rig rig(true);
	rig.click(QStringLiteral("Code block"));
	rig.type(QStringLiteral("if (x)"));
	rig.press(Qt::Key_Return);
	rig.press(Qt::Key_Tab);
	rig.type(QStringLiteral("y();"));
	QCOMPARE(rig.sent(), QStringLiteral("```\nif (x)\n    y();\n```"));

	rig.edit->selectAll();
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("```\n    if (x)\n        y();\n```"));

	rig.press(Qt::Key_Backtab, Qt::ShiftModifier);
	rig.press(Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(rig.sent(), QStringLiteral("```\nif (x)\ny();\n```"));
}

void TestComposer::aCodeBlockIsOneBlock()
{
	Rig rig(true);
	writeLines(rig, {QStringLiteral("a *b*"), QString(), QStringLiteral("c")}, Qt::NoModifier);
	rig.edit->selectAll();
	rig.click(QStringLiteral("Code block"));

	QCOMPARE(rig.sent(), QStringLiteral("```\na *b*\n\nc\n```"));
	QVERIFY(rig.block(0).begin().fragment().charFormat().fontFixedPitch());

	rig.click(QStringLiteral("Code block"));
	QVERIFY(!rig.block(0).begin().fragment().charFormat().fontFixedPitch());
	QVERIFY(!Qdc::RichText::hasMarkup(*rig.edit->document()));
}

void TestComposer::returnTwiceLeavesACodeBlock()
{
	Rig rig(true);
	rig.click(QStringLiteral("Code block"));
	writeLines(rig, {QStringLiteral("a"), QString(), QStringLiteral("b"), QString(), QString()}, Qt::NoModifier);
	rig.press(Qt::Key_Return);
	rig.type(QStringLiteral("prose"));

	QCOMPARE(rig.sent(), QStringLiteral("```\na\n\nb\n```\nprose"));
	QVERIFY(!rig.edit->currentCharFormat().fontFixedPitch());
}

void TestComposer::textPastedIntoCodeStaysLiteral()
{
	Rig rig(true);
	rig.click(QStringLiteral("Code block"));
	QMimeData* data = new QMimeData;
	data->setHtml(QStringLiteral("<ul><li><b>x</b></li><li>y</li></ul>"));
	data->setText(QStringLiteral("x\n  y"));
	paste(rig, data);
	QCOMPARE(rig.sent(), QStringLiteral("```\nx\n  y\n```"));
}

void TestComposer::theKeysForBoldAndItalic()
{
	Rig rig(true);
	rig.type(QStringLiteral("one "));
	rig.press(Qt::Key_B, Qt::ControlModifier);
	rig.type(QStringLiteral("two"));
	rig.press(Qt::Key_B, Qt::ControlModifier);
	rig.type(QStringLiteral(" "));
	rig.press(Qt::Key_I, Qt::ControlModifier);
	rig.type(QStringLiteral("three"));
	rig.press(Qt::Key_I, Qt::ControlModifier);
	rig.type(QStringLiteral(" four"));
	QCOMPARE(rig.sent(), QStringLiteral("one **two** *three* four"));

	/* With no selection it is for what is typed next, and leaves the word before it alone. */
	rig.press(Qt::Key_B, Qt::ControlModifier);
	QCOMPARE(rig.sent(), QStringLiteral("one **two** *three* four"));
	rig.press(Qt::Key_B, Qt::ControlModifier);

	select(rig, 0, 3);
	rig.press(Qt::Key_B, Qt::ControlModifier);
	QCOMPARE(rig.sent(), QStringLiteral("**one** **two** *three* four"));
	rig.press(Qt::Key_B, Qt::ControlModifier);
	QCOMPARE(rig.sent(), QStringLiteral("one **two** *three* four"));

	/* A menu with the same key does not take it from the box. */
	QKeyEvent asked(QEvent::ShortcutOverride, Qt::Key_B, Qt::ControlModifier);
	asked.ignore();
	QApplication::sendEvent(rig.edit, &asked);
	QVERIFY(asked.isAccepted());

	/* Nothing on a hub that cannot carry it. */
	rig.composer.setRichTextEnabled(false);
	rig.edit->selectAll();
	rig.press(Qt::Key_B, Qt::ControlModifier);
	QVERIFY(!Qdc::RichText::hasMarkup(*rig.edit->document()));
}

void TestComposer::underlineIsNotOffered()
{
	Rig rig(true);
	rig.press(Qt::Key_U, Qt::ControlModifier);
	rig.type(QStringLiteral("text"));
	QVERIFY(!rig.block(0).begin().fragment().charFormat().fontUnderline());
}

void TestComposer::aSelectionMadeBackwardsIsLiftedToo()
{
	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("a **bold** b"), true);
	select(rig, 6, 2);
	rig.press(Qt::Key_B, Qt::ControlModifier);
	QCOMPARE(rig.sent(), QStringLiteral("a bold b"));
}

void TestComposer::inlineCodeIsDrawnOnAPanel()
{
	Rig rig(true);
	QPalette palette = rig.edit->palette();
	palette.setColor(QPalette::Base, Qt::white);
	palette.setColor(QPalette::AlternateBase, QColor(0x20, 0xc0, 0x40));
	rig.edit->setPalette(palette);
	rig.type(QStringLiteral("plain "));

	const auto panel = [&] {
		QApplication::processEvents();
		const QImage drawn = rig.edit->viewport()->grab().toImage();
		int count = 0;
		for (int y = 0; y < drawn.height(); y++)
			for (int x = 0; x < drawn.width(); x++)
				if (drawn.pixelColor(x, y) == QColor(0x20, 0xc0, 0x40)) count++;
		return count;
	};
	QCOMPARE(panel(), 0);

	rig.click(QStringLiteral("Code"));
	rig.type(QStringLiteral("code"));
	QVERIFY(panel() > 50);
	QVERIFY(rig.edit->currentCharFormat().fontFixedPitch());
	QCOMPARE(rig.sent(), QStringLiteral("plain `code`"));

	/* The panel is drawn and no more: not in the text, so not in what is copied. */
	QVERIFY(!rig.edit->currentCharFormat().hasProperty(QTextFormat::BackgroundBrush));

	rig.edit->selectAll();
	rig.click(QStringLiteral("Code"));
	rig.click(QStringLiteral("Code"));
	select(rig, 0, 0);
	QCOMPARE(panel(), 0);
	QCOMPARE(rig.sent(), QStringLiteral("plain code"));
}

void TestComposer::anIndentIsUndoneInOne()
{
	Rig rig(true);
	const QString before = QStringLiteral("1. a\n2. b\n3. c");
	rig.composer.setDraft(before, true);
	rig.putCursor(1, true);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("1. a\n   1. b\n2. c"));
	rig.edit->undo();
	QCOMPARE(rig.sent(), before);
	QCOMPARE(marker(rig, 2), QStringLiteral("3."));
}

void TestComposer::anEmptyItemUnderAnotherIsNotAHeading()
{
	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("- a"), true);
	rig.press(Qt::Key_Return);
	rig.press(Qt::Key_Tab);
	QCOMPARE(rig.sent(), QStringLiteral("- a"));
}

void TestComposer::markersTypedAreFormatting_data()
{
	QTest::addColumn<QString>("typed");
	QTest::addColumn<QString>("sent");

	QTest::newRow("dash") << QStringLiteral("- one") << QStringLiteral("- one");
	QTest::newRow("star") << QStringLiteral("* one") << QStringLiteral("- one");
	QTest::newRow("number") << QStringLiteral("1. one") << QStringLiteral("1. one");
	QTest::newRow("quote") << QStringLiteral("> one") << QStringLiteral("> one");
	QTest::newRow("quoted list") << QStringLiteral("> - one") << QStringLiteral("> - one");
	QTest::newRow("code") << QStringLiteral("```x = *y*") << QStringLiteral("```\nx = *y*\n```");
}

void TestComposer::markersTypedAreFormatting()
{
	QFETCH(QString, typed);
	QFETCH(QString, sent);

	Rig rig(true);
	rig.type(typed);
	QCOMPARE(rig.sent(), sent);
	QVERIFY(Qdc::RichText::hasMarkup(*rig.edit->document()));

	/* Not where it could not be sent. */
	Rig plain(true);
	plain.composer.setRichTextEnabled(false);
	plain.type(typed);
	QCOMPARE(plain.edit->toPlainText(), typed);
}

void TestComposer::backspaceGivesTheMarkerBack()
{
	for (const QString& marker : {QStringLiteral("- "), QStringLiteral("1. "), QStringLiteral("> "), QStringLiteral("```")})
	{
		Rig rig(true);
		rig.type(marker);
		QVERIFY(Qdc::RichText::hasMarkup(*rig.edit->document()));
		rig.press(Qt::Key_Backspace);
		rig.type(QStringLiteral("x"));
		QCOMPARE(rig.edit->toPlainText(), QString(marker + QStringLiteral("x")));
		QVERIFY(!Qdc::RichText::hasMarkup(*rig.edit->document()));
	}

	/* Later on it is Backspace as ever. */
	Rig rig(true);
	rig.type(QStringLiteral("- ab"));
	rig.press(Qt::Key_Backspace);
	QCOMPARE(rig.sent(), QStringLiteral("- a"));
}

void TestComposer::markersElsewhereAreText()
{
	Rig rig(true);
	rig.type(QStringLiteral("a - b 1. c > d *e* -f"));
	QVERIFY(!Qdc::RichText::hasMarkup(*rig.edit->document()));
}

void TestComposer::anAddressPastedOverWordsLinksThem()
{
	const auto address = [](const QString& text) {
		QMimeData* data = new QMimeData;
		data->setText(text);
		return data;
	};

	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("see **the** site now"), true);
	select(rig, 4, 12);
	paste(rig, address(QStringLiteral("https://example.org/a\n")));
	rig.type(QStringLiteral("!"));
	QCOMPARE(rig.edit->toPlainText(), QStringLiteral("see the site! now"));
	QCOMPARE(rig.sent(), QStringLiteral("see [**the**](https://example.org/a)[ site](https://example.org/a)! now"));

	/* Words go in place of words, and an address in place of an address. */
	Rig words(true);
	words.type(QStringLiteral("one two"));
	select(words, 4, 7);
	paste(words, address(QStringLiteral("three")));
	QCOMPARE(words.sent(), QStringLiteral("one three"));

	Rig other(true);
	other.type(QStringLiteral("https://example.org/a"));
	other.edit->selectAll();
	paste(other, address(QStringLiteral("https://example.org/b")));
	QCOMPARE(other.edit->toPlainText(), QStringLiteral("https://example.org/b"));

	/* An address nobody would open is only text. */
	Rig bad(true);
	bad.type(QStringLiteral("word"));
	bad.edit->selectAll();
	paste(bad, address(QStringLiteral("javascript:x")));
	QCOMPARE(bad.edit->toPlainText(), QStringLiteral("javascript:x"));
}

/* Answers the dialog that asks for an address, once it is up. */
struct Answer {
	QTimer timer;
	QString stood;

	explicit Answer(const QString& address)
	{
		QObject::connect(&timer, &QTimer::timeout, &timer, [this, address] {
			QInputDialog* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
			if (!dialog) return;
			timer.stop();
			stood = dialog->textValue();
			dialog->setTextValue(address);
			dialog->accept();
		});
		timer.start(1);
	}
};

/* Press the link button, and answer what it asks with 'address'. Gives what stood there. */
static QString askForLink(Rig& rig, const QString& address)
{
	Answer answer(address);
	rig.click(QStringLiteral("Link"));
	return answer.stood;
}

void TestComposer::aLinkIsChangedAndRemoved()
{
	Rig rig(true);
	rig.composer.setDraft(QStringLiteral("a [the **site**](https://example.org/a) b"), true);

	/* With the cursor anywhere in it. */
	for (const int at : {2, 5, 10})
	{
		select(rig, at, at);
		QCOMPARE(askForLink(rig, QStringLiteral("https://example.org/a")), QStringLiteral("https://example.org/a"));
	}

	select(rig, 4, 4);
	askForLink(rig, QStringLiteral("example.org/b"));
	QCOMPARE(rig.sent(), QStringLiteral("a [the ](https://example.org/b)[**site**](https://example.org/b) b"));

	select(rig, 4, 4);
	askForLink(rig, QString());
	QCOMPARE(rig.sent(), QStringLiteral("a the **site** b"));
	QVERIFY(!rig.block(0).begin().fragment().charFormat().fontUnderline());

	/* With nothing to link, the address is the text. */
	Rig empty(true);
	QCOMPARE(askForLink(empty, QStringLiteral("https://example.org/")), QString());
	empty.type(QStringLiteral(" x"));
	QCOMPARE(empty.sent(), QStringLiteral("[https://example.org/](https://example.org/) x"));
}

void TestComposer::everyButtonWithAKeyAnswersToIt()
{
	const auto after = [](Qt::Key key, Qt::KeyboardModifiers modifiers) {
		Rig rig(true);
		rig.composer.activateWindow();
		if (!QTest::qWaitForWindowActive(&rig.composer)) return QStringLiteral("not active");
		rig.edit->setFocus();
		rig.type(QStringLiteral("word"));
		rig.edit->selectAll();
		rig.press(key, modifiers);
		return rig.sent();
	};
	const Qt::KeyboardModifiers both = Qt::ControlModifier | Qt::ShiftModifier;

	QCOMPARE(after(Qt::Key_B, Qt::ControlModifier), QStringLiteral("**word**"));
	QCOMPARE(after(Qt::Key_I, Qt::ControlModifier), QStringLiteral("*word*"));
	QCOMPARE(after(Qt::Key_X, both), QStringLiteral("~~word~~"));
	QCOMPARE(after(Qt::Key_E, Qt::ControlModifier), QStringLiteral("`word`"));
	QCOMPARE(after(Qt::Key_E, both), QStringLiteral("```\nword\n```"));
	QCOMPARE(after(Qt::Key_7, both), QStringLiteral("1. word"));
	QCOMPARE(after(Qt::Key_8, both), QStringLiteral("- word"));
	QCOMPARE(after(Qt::Key_9, both), QStringLiteral("> word"));

	const Answer answer(QStringLiteral("https://example.org/"));
	QCOMPARE(after(Qt::Key_K, Qt::ControlModifier), QStringLiteral("[word](https://example.org/)"));
}

void TestComposer::aQuotedListIsLeftOneStepAtATime()
{
	Rig rig(true);
	rig.type(QStringLiteral("> - one"));
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Bullet);
	QVERIFY(Qdc::RichText::isQuoted(rig.block(1)));

	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Quote);
	rig.press(Qt::Key_Return);
	QCOMPARE(Qdc::RichText::blockKind(rig.block(1)), Qdc::RichText::Paragraph);
	rig.type(QStringLiteral("reply"));
	QCOMPARE(rig.sent(), QStringLiteral("> - one\n\nreply"));
}

void TestComposer::aQuotedPostKeepsItsStructure()
{
	Rig rig(true);
	rig.composer.setQuoted(QStringLiteral("~~old~~\n\n1. one\n   - under\n2. two\n\n```\na\nb\n```"), true);
	rig.type(QStringLiteral("Yes."));

	const QString expected = QStringLiteral(
		"> ~~old~~\n> \n> 1. one\n>    - under\n> 2. two\n> \n> ```\n> a\n> b\n> ```\n\nYes.");
	QCOMPARE(rig.sent(), expected);

	rig.edit->selectAll();
	rig.edit->cut();
	rig.edit->paste();
	QCOMPARE(rig.sent(), expected);

	/* Drawn with one edge to it, and every line of the code as code. */
	const QString html = rig.rendered();
	for (const QString& line : {QStringLiteral("a"), QStringLiteral("b")})
		QVERIFY2(html.contains(QStringLiteral("font-family:'%1'; color:#000000\">%2</span>")
		                       .arg(Qdc::RichText::monospaceFamily(), line)), qPrintable(html));
	QVERIFY2(!html.contains(QStringLiteral("margin-left:54px")), qPrintable(html));

	/* And Tab leaves it quoted. */
	rig.putCursor(4, true);
	rig.press(Qt::Key_Tab);
	QVERIFY2(rig.sent().contains(QStringLiteral(">    - under\n>    1. two\n")), qPrintable(rig.sent()));
}

void TestComposer::theSendKeyIsNamedForThisSystem()
{
	Rig rig(true);
	QStringList tips;
	for (QToolButton* button : rig.composer.findChildren<QToolButton*>()) tips.append(button->toolTip());
#ifdef Q_OS_MACOS
	QVERIFY(tips.contains(QStringLiteral("Post this (⌘ Return)")));
#else
	QVERIFY2(tips.contains(QStringLiteral("Post this (Ctrl + Return)")), qPrintable(tips.join(u'\n')));
	QVERIFY(tips.contains(QStringLiteral("Bold (Ctrl+B)")));
#endif
}

QTEST_MAIN(TestComposer)

#include "tst_composer.moc"
