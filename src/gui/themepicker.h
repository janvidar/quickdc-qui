/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_THEMEPICKER_H
#define HAVE_QUICKDC_QUI_THEMEPICKER_H

#include "theme.h"

#include <QAbstractButton>
#include <QList>
#include <QWidget>

#include <optional>

class QButtonGroup;
class QVBoxLayout;

namespace Qdc {

/**
 * One theme as a card: the window in miniature, painted in that theme's own
 * colours, with its name under it. Checkable; the picker keeps one checked.
 */
class ThemeSwatch final : public QAbstractButton {
	Q_OBJECT

public:
	explicit ThemeSwatch(const Theme& scheme, QWidget* parent = nullptr);

	const Theme& scheme() const { return m_scheme; }
	void setScheme(const Theme& scheme);

	/** Draw the card half in @a night, split corner to corner, as the choice that follows the desktop is. */
	void setNight(const Theme& night);

	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void changeEvent(QEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;

private:
	void paintMiniature(QPainter& painter, const QRectF& box, const Theme& t) const;

	Theme m_scheme;
	std::optional<Theme> m_night;
	bool m_hovered = false;
};

/**
 * Every theme on offer as a swatch: the one that follows the desktop first, then the
 * light schemes and the dark ones, each in rows. Choosing one says so.
 */
class ThemePicker final : public QWidget {
	Q_OBJECT

public:
	explicit ThemePicker(QWidget* parent = nullptr);

	/** Rebuilt only when the names differ, so a swatch is never pulled from under a click. */
	void setThemes(const QList<Theme>& themes);
	void setCurrent(const QString& name);
	QString current() const;

signals:
	/** Somebody chose 'name'; not emitted by setCurrent(). */
	void chosen(const QString& name);

private:
	ThemeSwatch* add(const Theme& scheme, QWidget* body);

	QVBoxLayout* m_layout;
	QWidget* m_body = nullptr;
	QButtonGroup* m_group;
	QList<ThemeSwatch*> m_swatches;
};

}

#endif // HAVE_QUICKDC_QUI_THEMEPICKER_H
