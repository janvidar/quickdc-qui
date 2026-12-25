/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_COMPOSER_H
#define HAVE_QUICKDC_QUI_COMPOSER_H

#include "richtext.h"

#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QStringList>
#include <QTextEdit>
#include <QWidget>

#include <functional>

class QCompleter;
class QStringListModel;
class QSyntaxHighlighter;
class QTextBlock;
class QToolButton;

namespace Qdc {

/**
 * The text box part of the composer.
 *
 * Split out from Composer because three behaviours have to be intercepted before
 * QTextEdit sees them: Return sends rather than breaking the line, typing after an '@'
 * offers the people who are here, and a paste has to be stripped back to the formatting
 * a chat line can actually carry.
 */
class ComposerEdit final : public QTextEdit {
	Q_OBJECT

public:
	explicit ComposerEdit(QWidget* parent = nullptr);

	/** Who can be mentioned. Replaces the previous set. */
	void setNicknames(const QStringList& nicknames);

	/**
	 * Whether formatting may come in at all; see Composer::setRichTextEnabled().
	 *
	 * Held here as well as on the composer because this is where a paste lands, and
	 * a paste that keeps bold on a hub that cannot carry it puts formatting in the
	 * box that no message will ever have.
	 */
	void setRichTextEnabled(bool enabled);

	/** Take the height given rather than the height the content asks for; see Composer::Fill. */
	void setFillAvailable(bool available);

	/** Whether Return sends or makes a paragraph; see Composer::Fill for which is which. */
	void setReturnSends(bool sends);

	/** How a picture on this machine is found, so the box can show it; see Composer::setMediaResolver(). */
	void setMediaResolver(std::function<RichText::LocalMedia(const QString& tth)> media);

	/** What the box shows pictures with, at the size there is room for. */
	RichText::ComposeOptions composeOptions() const;

	/** Make what 'range' selects a link to 'href', or no link when that is empty; the cursor ends up after it. */
	void setLink(QTextCursor range, const QString& href);

	QSize sizeHint() const override;

	/**
	 * The same as sizeHint().
	 *
	 * QAbstractScrollArea's own minimum is several lines tall and wins over a
	 * smaller hint, which left an empty composer taking a quarter of the pane.
	 */
	QSize minimumSizeHint() const override;

signals:
	/** Return was pressed with something to send. */
	void sendRequested();

	/** The keys for bold and italic: Control, or Command on a Mac, with B and I. */
	void boldRequested();
	void italicRequested();

	/**
	 * A picture was pasted rather than text.
	 *
	 * The bytes as the clipboard held them, so nothing is re-encoded on the way through,
	 * and the extension they belong in. What becomes of them - written down, hashed,
	 * offered - belongs to whoever owns the connection, exactly as a chosen file does.
	 */
	void imagePasted(const QByteArray& data, const QString& suffix);

	/**
	 * Files were dropped in, or pasted as files rather than as bytes.
	 *
	 * Local files only. A web address dragged from a browser is an address, and goes in
	 * as text the way it always did.
	 */
	void filesDropped(const QStringList& paths);

protected:
	/** Takes the keys that Qt or a menu would otherwise act on before keyPressEvent() has them. */
	bool event(QEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void changeEvent(QEvent* event) override;

	/** The selection as other programs take it, and as this box takes it back whole. */
	QMimeData* createMimeDataFromSelection() const override;

	/** The text, with quotes and code blocks marked out the way the feed marks them. */
	void paintEvent(QPaintEvent* event) override;

	/**
	 * Whether a drop or a paste is something this box can take.
	 *
	 * Asked before a drag is accepted at all, so a file dragged over the box has to be
	 * recognised here or the drop never happens.
	 */
	bool canInsertFromMimeData(const QMimeData* source) const override;

	/**
	 * Keep only the formatting a message can carry.
	 *
	 * Pasting from a browser otherwise drags in fonts, sizes, colours, headings and
	 * images, none of which survives being sent and all of which would sit in the box
	 * looking as though it would. What is kept is in RichText::Run and RichText::Passage.
	 */
	void insertFromMimeData(const QMimeData* source) override;

private:
	/**
	 * The word being typed after an '@', or empty if the cursor is not in one.
	 *
	 * A mention runs from an '@' at a word boundary to the cursor. Requiring the
	 * boundary is what stops an email address turning into a completion prompt.
	 */
	QString mentionPrefix() const;

	/** Replace the mention under the cursor with 'nickname'. */
	void completeMention(const QString& nickname);

	/** Turn the block under 'cursor' back into prose: out of any list, unmarked, unindented. */
	void makeParagraph(QTextCursor cursor);

	/** An address pasted over some words makes them a link to it. False when that is not what this is. */
	bool linkSelection(const QMimeData* source);

	/**
	 * Take a marker just typed at the start of a line for what it means: "- " or "* " a
	 * list, "1. " a numbered one, "> " a quote, "```" a code block.
	 */
	bool formatTyped();

	/** Where the cursor was left by formatTyped(), until the next key. */
	int m_formattedAt = -1;

	/** Tab, or Shift+Tab when 'by' is -1. False when there was nothing for it to move. */
	bool indent(int by);

	/** Move the selected list items, and what is under them, a level in or out. */
	bool indentItems(int by);

	/** The same for lines of code, by a tab stop of spaces. */
	bool indentCode(int by);

	/** Draws inline code on its panel. */
	QSyntaxHighlighter* m_shade = nullptr;

	QCompleter* m_completer;
	QStringListModel* m_nicknames;

	bool m_richTextEnabled = true;

	/** See Composer::Fill, which this follows. */
	bool m_fillAvailable = false;

	/** See setReturnSends(). */
	bool m_returnSends = true;

	std::function<RichText::LocalMedia(const QString& tth)> m_media;
};

/**
 * Where a message is written: a formatting bar, a text box, and a send button.
 *
 * The box holds real rich text. On the way out the document is serialized to the
 * markdown subset in richtext.h and the message is flagged as markup, so the far end
 * knows to render it rather than show the markers. A message with no formatting in it is
 * sent as its own plain text and carries no flag at all - which is what lets somebody
 * type *asterisks* and have them arrive as asterisks.
 *
 * Formatting is only offered where the protocol can carry that flag; see
 * setRichTextEnabled().
 */
class Composer final : public QWidget {
	Q_OBJECT

public:
	explicit Composer(QWidget* parent = nullptr);

	/** Who can be mentioned; normally the hub's user list. */
	void setNicknames(const QStringList& nicknames);

	void setPlaceholderText(const QString& text);

	/**
	 * How a picture on this machine is found by its hash.
	 *
	 * The same answer the feed is given, so that a picture in the box - pasted, or in a
	 * post being quoted - is drawn as the picture the message will show, rather than as
	 * a name. Left unset, every picture is its name.
	 */
	void setMediaResolver(std::function<RichText::LocalMedia(const QString& tth)> media);

	/** Disable everything, with a reason shown in place of the placeholder. */
	void setSendable(bool sendable, const QString& reason = QString());
	bool isSendable() const;

	/**
	 * Whether formatting may be applied at all.
	 *
	 * False on a hub that cannot flag a message as markdown - NMDC has nowhere to put
	 * the flag, so formatting there would be sent as markers the far end shows
	 * literally. The controls are disabled rather than quietly dropping what they did,
	 * and any formatting already in the box is flattened.
	 */
	void setRichTextEnabled(bool enabled);
	bool isRichTextEnabled() const;

	/**
	 * How tall the box wants to be.
	 *
	 * A message in a conversation is written at the foot of what is being said, in a box
	 * that grows a few lines with what is typed and gives the rest of the room back to
	 * the conversation - which is what the room is for there. A post is the only thing on
	 * the screen while it is being written, and is written at length, so its box takes
	 * the height it is given and holds it whether there is one line in it or forty.
	 */
	enum class Fill {
		/** Grow with the content, to a few lines at most. */
		Content,

		/** Take the height available, and hold it. */
		Available
	};

	void setFill(Fill fill);

	/**
	 * Whether sending empties the box.
	 *
	 * True for a message, which has gone the moment it is sent. False where what was
	 * written may still be refused on the spot - a post with no subject, or a reply to
	 * something withdrawn while it was being written - since emptying the box there
	 * takes the words away as the reason for keeping them is being put on the screen.
	 * An owner that turns this off clears the box itself once the thing has gone.
	 */
	void setClearOnSend(bool clearing);

	/**
	 * Open on a quotation of what is being answered, with room underneath to answer in.
	 *
	 * The body goes in as what it is and not as the characters it is written with: one
	 * that said it was markdown is rendered, so the quote leaves as a quote and the
	 * emphasis as emphasis. Put in as plain text it would go out either as literal
	 * asterisks or, the moment anything else in the reply were formatted, as markdown
	 * escaped to say that its markers are not markers.
	 *
	 * @param richText whether the body being quoted is the markdown subset.
	 */
	void setQuoted(const QString& body, bool richText);

	/**
	 * Put a file somebody chose into the message, as a link to its hash.
	 *
	 * The document holds an ordinary anchor whose target is the magnet URI, so it
	 * serializes as a markdown link and needs no special case on the way out. Only the
	 * name is shown: a hash is not something anybody reads.
	 */
	void insertAttachment(const RichText::Attachment& file);

	/** Whether the last thing asked for was a picture to show; see attachRequested(). */
	bool wantsMedia() const;

	/**
	 * Whether a pasted picture may be offered at all.
	 *
	 * A picture travels as a link in a markdown message, so on a hub that cannot carry
	 * one there is nothing to paste - see setRichTextEnabled().
	 */
	bool acceptsMedia() const;

	void clear();

	/** Whether there is nothing in the box: no words, and no picture either. */
	bool isEmpty() const;

	/**
	 * Open the box on a message written before, as it was sent: 'markdown' built back into
	 * the formatting it came from when 'richText' says it is markdown, and taken as its
	 * own text when it does not. The cursor at the end.
	 */
	void setDraft(const QString& message, bool richText);

	/**
	 * Open the box with these words in it, as plain text, cursor at the end.
	 *
	 * For a message that starts from something rather than from nothing - a reply
	 * quoting what it answers. Plain text and no formatting: what is put here is the
	 * author's own bytes, and a box opened with markup in it would send markup nobody
	 * applied.
	 */
	void setText(const QString& text);

	void focusInput();

signals:
	/**
	 * Never emitted with empty or whitespace-only text.
	 *
	 * @param richText the text is markdown and the message should say so.
	 */
	void sendRequested(const QString& message, bool richText);

	/**
	 * What is written here was changed by hand; @a empty when that left nothing. Not
	 * for what is put in the box or taken out of it by the client.
	 */
	void edited(bool empty);

	/**
	 * Somebody wants to attach a file.
	 *
	 * Only asked for here. Choosing the file, hashing it and offering it to the hub all
	 * belong to whoever owns the connection, and the answer comes back through
	 * insertAttachment().
	 */
	void attachRequested();

	/** A picture was pasted into the box; see ComposerEdit::imagePasted(). */
	void imagePasted(const QByteArray& data, const QString& suffix);

	/** Files were dropped into the box; see ComposerEdit::filesDropped(). */
	void filesDropped(const QStringList& paths);

private:
	/** Whether all of the selection has a format, or what is typed next will have it. */
	bool inForce(const std::function<bool(const QTextCharFormat&)>& has) const;

	/** Change the format of the selection, or of what is typed next when there is none. */
	void reformat(const std::function<void(QTextCharFormat&)>& change);

	void toggleBold();
	void toggleItalic();
	void toggleStrike();
	void toggleCode();

	/** Turn the selected blocks into a quote, a code block or a list, or back to prose. */
	void toggleBlockKind(RichText::BlockKind kind);

	/** Whether every selected block is of this kind, or for Quote in one, or the one the cursor is in. */
	bool allOfKind(RichText::BlockKind kind) const;

	/** Ask for an address and link the selection to it, or change or remove the link the cursor is in. */
	void insertLink();

	/** A format button's tooltip: what it does, and the key for it when it has one. */
	QString formatTip(const QToolButton* button) const;

	QToolButton* makeFormatButton(const QString& label, const QString& tooltip,
	                              bool bold, bool italic, bool monospace);

	void showEmojiPicker();
	void send();

	/** Follow the cursor: the format buttons show what is in force where it sits. */
	void refreshFormatState();

	/**
	 * Take all formatting off what is in the box, leaving the words.
	 *
	 * Done through a cursor rather than by setting the plain text back: QTextEdit
	 * applies the format at the cursor to text set that way, so a bold document would
	 * come back bold.
	 */
	void flattenDocument();

	ComposerEdit* m_edit;
	QToolButton* m_emoji;
	QToolButton* m_send;

	QToolButton* m_bold;
	QToolButton* m_italic;
	QToolButton* m_strike;
	QToolButton* m_code;
	QToolButton* m_quote;
	QToolButton* m_codeBlock;
	QToolButton* m_attach;
	QToolButton* m_image;
	QToolButton* m_bullets;
	QToolButton* m_numbers;
	QToolButton* m_link;

	/** Everything that applies formatting, so it can be enabled as a group. */
	QList<QToolButton*> m_formatButtons;

	/** The key for each that has one. */
	QHash<const QToolButton*, QKeySequence> m_keys;

	bool m_richTextEnabled = true;

	/** Which control asked for a file: the picture one, or the plain attachment. */
	bool m_wantsMedia = false;

	/** See setClearOnSend(). */
	bool m_clearOnSend = true;

	/** The words as last seen, since the box reports a change of format as one of text. */
	QString m_written;

	/** The client is changing the box, not whoever is writing. */
	bool m_filling = false;
};

}

#endif // HAVE_QUICKDC_QUI_COMPOSER_H
