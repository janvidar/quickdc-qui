/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_WIDGETS_H
#define HAVE_QUICKDC_QUI_WIDGETS_H

class QLabel;
class QString;
class QWidget;

namespace Qdc {

/**
 * A line of explanation under whatever it explains.
 *
 * Wrapped, a point smaller than the text around it, and named 'mutedText' so the
 * stylesheet colours it rather than each caller copying the colour into a palette
 * of its own - a copy that cannot hear about a theme change and so survives one.
 */
QLabel* makeNote(const QString& text, QWidget* parent);

/**
 * Keep 'content' as tall as its text needs at its width, as laid out in 'holder'.
 * A scroll area asks how tall a page is at its own width, where wrapped text takes
 * fewer lines, and squeezes what wrapped more than that until the end is cut off.
 */
void fitToText(QWidget* holder, QWidget* content);

}

#endif // HAVE_QUICKDC_QUI_WIDGETS_H
