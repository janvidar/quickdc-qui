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

#include <QSignalSpy>
#include <QTest>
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

QTEST_MAIN(TestComposer)

#include "tst_composer.moc"
