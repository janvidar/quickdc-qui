/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "translations.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QTranslator>

#include <memory>
#include <vector>

namespace {

const QString PREFIX = QStringLiteral("quickdc_");
const QString ENGLISH = QStringLiteral("en");

std::vector<std::unique_ptr<QTranslator>>& installed()
{
	static std::vector<std::unique_ptr<QTranslator>> translators;
	return translators;
}

void load(const QString& directory, const QString& file)
{
	auto translator = std::make_unique<QTranslator>();
	if (!translator->load(file, directory)) return;

	QCoreApplication::installTranslator(translator.get());
	installed().push_back(std::move(translator));
}

}

QStringList Qdc::Translations::available(const QString& directory)
{
	QStringList languages;
	for (const QString& file : QDir(directory).entryList({PREFIX + QStringLiteral("*.qm")}, QDir::Files, QDir::Name))
		languages.append(file.mid(PREFIX.size()).chopped(3));

	/* English's is its plurals only, and English is spoken anyway. */
	languages.removeAll(ENGLISH);
	return languages;
}

QString Qdc::Translations::install(const QString& language, const QString& directory)
{
	for (const auto& translator : installed()) QCoreApplication::removeTranslator(translator.get());
	installed().clear();
	QLocale::setDefault(QLocale::system());

	const QStringList offered = available(directory);

	/*
	 * "pt_BR" is spoken by pt_BR, "zh-Hans-CN" by zh_CN, which only QLocale knows is
	 * the same, and "nb_NO" by nb; and a system preferring English is not given a
	 * second choice.
	 */
	QString chosen;
	const QStringList wanted = language.isEmpty() ? QLocale::system().uiLanguages() : QStringList{language};
	for (QString candidate : wanted)
	{
		candidate.replace(QLatin1Char('-'), QLatin1Char('_'));
		if (candidate.startsWith(QStringLiteral("en"))) break;

		for (const QString& tried : {candidate, QLocale(candidate).name(), candidate.section(QLatin1Char('_'), 0, 0)})
		{
			if (!offered.contains(tried)) continue;
			chosen = tried;
			break;
		}
		if (!chosen.isEmpty()) break;
	}

	/* Without it "%n hub(s)" is read out as written: English has plural forms too. */
	if (chosen.isEmpty())
	{
		load(directory, PREFIX + ENGLISH);
		return QString();
	}

	load(directory, QStringLiteral("qtbase_") + chosen);
	load(directory, PREFIX + chosen);
	QLocale::setDefault(QLocale(chosen));
	return chosen;
}
