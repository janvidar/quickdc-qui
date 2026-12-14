/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include <gui/theme.h>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

#include <algorithm>
#include <cmath>

/**
 * The theme, as data.
 *
 * The scheme itself is a matter of taste and is not tested. What is tested is the
 * machinery that turns a file into one: that the stylesheet is found at all, that
 * every token in it resolves, and that a theme file layers onto another rather than
 * having to restate it.
 */
class TestTheme final : public QObject {
	Q_OBJECT

private slots:
	void sheetIsFound();
	void everyTokenResolves();
	void schemesAreOffered();
	void everyShippedSchemeIsLegible();
	void automaticFollowsTheDesktop();
	void jsonLayersOntoItsBase();
	void jsonKeepsItsBaseName();
	void alphaSurvivesARoundTrip();
	void badValuesAreReportedNotApplied();
};

void TestTheme::sheetIsFound()
{
	/*
	 * The resource, in other words. A static library's resources are dropped by the
	 * linker unless something registers them, so this failing means the interface
	 * would have come up as unstyled Fusion widgets.
	 */
	const QString sheet = Qdc::styleSheet(Qdc::defaultTheme());

	QVERIFY(!sheet.isEmpty());
	QVERIFY(sheet.contains(QStringLiteral("QWidget#navigationRail")));
}

void TestTheme::everyTokenResolves()
{
	/*
	 * A name in the sheet that no theme sets is dropped with a warning, and a warning
	 * nobody is watching for is a warning on every start. This is the watching.
	 */
	QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));

	const QString sheet = Qdc::styleSheet(Qdc::defaultTheme());

	/*
	 * A name the theme does not set is left out of the sheet, and Qt answers the
	 * broken declaration by discarding the whole rule silently. So the check is that
	 * the substitution left nothing of its own syntax behind.
	 */
	QVERIFY(!sheet.contains(QRegularExpression(QStringLiteral(R"(%\(\w+\))"))));

	/* And that the substitution happened at all rather than the sheet being empty. */
	QVERIFY(sheet.contains(Qdc::defaultTheme().frame.name(QColor::HexRgb)));
}

void TestTheme::schemesAreOffered()
{
	const QList<Qdc::Theme> themes = Qdc::availableThemes();

	QVERIFY(!themes.isEmpty());
	QCOMPARE(themes.constFirst().name, Qdc::defaultTheme().name);

	/*
	 * By name rather than by count: this reads whatever is in ~/.quickdc/themes as
	 * well, and a developer with files of their own there is not a failing test.
	 */
	const auto named = [&themes](const QString& name) {
		return std::any_of(themes.begin(), themes.end(),
			[&name](const Qdc::Theme& theme) { return theme.name == name; });
	};

	QVERIFY(named(QStringLiteral("Indigo")));
	QVERIFY(named(QStringLiteral("Dark")));

	/*
	 * Dark states only what it changes about Indigo, so this is also the check that
	 * layering works on the file as shipped and not only on one built in a test.
	 */
	const Qdc::Theme dark = Qdc::themeByName(QStringLiteral("Dark"));

	QVERIFY(dark.contentIsDark());
	QCOMPARE(dark.radiusLarge, Qdc::defaultTheme().radiusLarge);

	/* The three surfaces keep their order, darkest to lightest, in either scheme. */
	QVERIFY(dark.frame.lightness() < dark.sidebar.lightness());
	QVERIFY(dark.sidebar.lightness() < dark.content.lightness());

	/* And an unknown name is the default rather than an empty theme. */
	QCOMPARE(Qdc::themeByName(QStringLiteral("no such theme")).name,
	         Qdc::defaultTheme().name);
}

namespace {

double luminance(const QColor& colour)
{
	const auto linear = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
	return 0.2126 * linear(colour.redF()) + 0.7152 * linear(colour.greenF()) + 0.0722 * linear(colour.blueF());
}

double contrast(const QColor& a, const QColor& b)
{
	const double la = luminance(a), lb = luminance(b);
	return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

}

/*
 * Each scheme the application ships reads without a complaint, keeps the surfaces in
 * order, and has every ink legible on the surface it is written on: 7:1 for the
 * conversation, 4.5:1 for the rest of the text, WCAG's AAA and AA.
 */
void TestTheme::everyShippedSchemeIsLegible()
{
	const QStringList names{QStringLiteral("Indigo"), QStringLiteral("Dark"), QStringLiteral("Dusk"),
	                        QStringLiteral("Ember"), QStringLiteral("Forest"), QStringLiteral("Graphite"),
	                        QStringLiteral("Lagoon")};

	for (const QString& file : QDir(QStringLiteral(":/themes")).entryList({QStringLiteral("*.json")}))
	{
		QFile read(QDir(QStringLiteral(":/themes")).filePath(file));
		QVERIFY(read.open(QIODevice::ReadOnly));
		const QJsonObject object = QJsonDocument::fromJson(read.readAll()).object();
		const Qdc::Theme base = object.value(QStringLiteral("base")).toString() == QStringLiteral("Dark")
			? Qdc::themeByName(QStringLiteral("Dark")) : Qdc::defaultTheme();
		QStringList problems;
		Qdc::themeFromJson(object, base, &problems);
		QVERIFY2(problems.isEmpty(), qPrintable(file + QStringLiteral(": ") + problems.join(QStringLiteral("; "))));
	}

	for (const QString& name : names)
	{
		const Qdc::Theme t = Qdc::themeByName(name);
		QCOMPARE(t.name, name);

		QVERIFY2(t.frame.lightness() <= t.sidebar.lightness() && t.sidebar.lightness() <= t.content.lightness(),
		         qPrintable(name + QStringLiteral(": the surfaces are out of order")));

		const struct { QColor ink; QColor on; double least; const char* what; } pairs[] = {
			{t.contentText, t.content, 7.0, "contentText on content"},
			{t.contentText, t.contentAlt, 7.0, "contentText on contentAlt"},
			{t.contentMuted, t.content, 4.5, "contentMuted on content"},
			{t.contentMuted, t.contentAlt, 4.5, "contentMuted on contentAlt"},
			{t.frameText, t.frame, 4.5, "frameText on frame"},
			{t.railText, t.rail, 4.5, "railText on rail"},
			{t.railTextActive, t.railActive, 4.5, "railTextActive on railActive"},
			{t.sidebarText, t.sidebar, 4.5, "sidebarText on sidebar"},
			{t.sidebarTextActive, t.sidebarActive, 4.5, "sidebarTextActive on sidebarActive"},
			{t.selectionText, t.selection, 4.5, "selectionText on selection"},
			{t.accentText, t.accent, 4.5, "accentText on accent"},
			{t.noticeText, t.notice, 4.5, "noticeText on notice"},
			{t.warningText, t.warning, 4.5, "warningText on warning"},
			{t.notificationText, t.notification, 4.5, "notificationText on notification"},
		};

		for (const auto& pair : pairs)
		{
			const double ratio = contrast(pair.ink, pair.on);
			QVERIFY2(ratio >= pair.least, qPrintable(QStringLiteral("%1: %2 is %3:1")
				.arg(name, QLatin1String(pair.what)).arg(ratio, 0, 'f', 2)));
		}
	}
}

/* Nothing stored, or "Automatic", is Indigo or Dark as the desktop is; a name is that scheme whatever the desktop. */
void TestTheme::automaticFollowsTheDesktop()
{
	QVERIFY(Qdc::followsDesktop(QString()));
	QVERIFY(Qdc::followsDesktop(Qdc::AUTOMATIC_THEME));
	QVERIFY(!Qdc::followsDesktop(QStringLiteral("Forest")));

	const QString expected = Qdc::desktopIsDark() ? QStringLiteral("Dark") : QStringLiteral("Indigo");
	QCOMPARE(Qdc::themeForChoice(QString()).name, expected);
	QCOMPARE(Qdc::themeForChoice(Qdc::AUTOMATIC_THEME).name, expected);
	QCOMPARE(Qdc::themeForChoice(QStringLiteral("Lagoon")).name, QStringLiteral("Lagoon"));

	Qdc::applyThemeChoice(QStringLiteral("Ember"));
	QCOMPARE(Qdc::theme().name, QStringLiteral("Ember"));
	Qdc::applyThemeChoice(QString());
	QCOMPARE(Qdc::theme().name, expected);
}

void TestTheme::jsonLayersOntoItsBase()
{
	const QJsonObject object{
		{QStringLiteral("name"), QStringLiteral("Test")},
		{QStringLiteral("accent"), QStringLiteral("#ff0000")},
		{QStringLiteral("radiusLarge"), 20}
	};

	QStringList problems;
	const Qdc::Theme theme = Qdc::themeFromJson(object, Qdc::defaultTheme(), &problems);

	QVERIFY2(problems.isEmpty(), qUtf8Printable(problems.join(QStringLiteral("; "))));

	QCOMPARE(theme.name, QStringLiteral("Test"));
	QCOMPARE(theme.accent, QColor(0xff, 0x00, 0x00));
	QCOMPARE(theme.radiusLarge, 20);

	/* Everything it did not mention is what it was layered onto. */
	QCOMPARE(theme.frame, Qdc::defaultTheme().frame);
	QCOMPARE(theme.radiusSmall, Qdc::defaultTheme().radiusSmall);
}

void TestTheme::jsonKeepsItsBaseName()
{
	/*
	 * A file that does not name itself is a set of changes to what it extends, and so
	 * replaces it in the list instead of appearing beside it under the same name.
	 */
	const QJsonObject object{{QStringLiteral("star"), QStringLiteral("#123456")}};

	const Qdc::Theme theme = Qdc::themeFromJson(object, Qdc::defaultTheme());

	QCOMPARE(theme.name, Qdc::defaultTheme().name);
	QCOMPARE(theme.star, QColor(0x12, 0x34, 0x56));
}

void TestTheme::alphaSurvivesARoundTrip()
{
	/*
	 * The rgba() form is what the stylesheet prints for a colour that is not opaque,
	 * so it has to be a form a theme file can be written in.
	 */
	const QJsonObject object{
		{QStringLiteral("railHover"), QStringLiteral("rgba(255,255,255,0.5)")},
		{QStringLiteral("sidebarHover"), QStringLiteral("#40ffffff")}
	};

	QStringList problems;
	const Qdc::Theme theme = Qdc::themeFromJson(object, Qdc::defaultTheme(), &problems);

	QVERIFY2(problems.isEmpty(), qUtf8Printable(problems.join(QStringLiteral("; "))));

	QCOMPARE(theme.railHover.red(), 255);
	QCOMPARE(theme.railHover.alpha(), 128);

	QCOMPARE(theme.sidebarHover.alpha(), 0x40);
}

void TestTheme::badValuesAreReportedNotApplied()
{
	const QJsonObject object{
		{QStringLiteral("accent"), QStringLiteral("not a colour")},
		{QStringLiteral("radiusSmall"), QStringLiteral("four")},
		{QStringLiteral("acccent"), QStringLiteral("#ff0000")}
	};

	QStringList problems;
	const Qdc::Theme theme = Qdc::themeFromJson(object, Qdc::defaultTheme(), &problems);

	QCOMPARE(problems.size(), 3);

	/* A typo costs one wrong colour at worst, and here it costs nothing. */
	QCOMPARE(theme.accent, Qdc::defaultTheme().accent);
	QCOMPARE(theme.radiusSmall, Qdc::defaultTheme().radiusSmall);
}

QTEST_MAIN(TestTheme)

#include "tst_theme.moc"
