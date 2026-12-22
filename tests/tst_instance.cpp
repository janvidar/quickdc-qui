/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include <core/home.h>
#include <core/instance.h>

#include <QCoreApplication>
#include <QDir>
#include <QLocalServer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <thread>

/**
 * One client per home: the first start over a home keeps it, a second hands its
 * links to the first, and a start over another home runs beside both.
 */
class TestInstance : public QObject {
	Q_OBJECT

private slots:
	void theFirstStartKeepsTheHome();
	void aSecondStartHandsItsLinksOver();
	void anotherHomeRunsBeside();
	void nobodyAnsweringIsSaid();
	void theHomeChosenIsWhereDefaultsGo();

private:
	/*
	 * The second start, on a thread of its own: it waits for an answer, and the
	 * first answers from this thread's event loop.
	 */
	static Qdc::Instance::Outcome claimElsewhere(const QString& home, const QStringList& links,
	                                             int timeout = 5000);
};

Qdc::Instance::Outcome TestInstance::claimElsewhere(const QString& home, const QStringList& links,
                                                    int timeout)
{
	std::atomic<bool> done{false};
	Qdc::Instance::Outcome outcome = Qdc::Instance::Outcome::Unreachable;

	std::thread second([&] {
		Qdc::Instance instance(home);
		outcome = instance.claim(links, timeout);
		done = true;
	});

	while (!done) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
	second.join();

	return outcome;
}

void TestInstance::theFirstStartKeepsTheHome()
{
	QTemporaryDir dir;
	const QString home = dir.filePath(QStringLiteral("home"));

	Qdc::Instance first(home);
	QCOMPARE(first.claim({}), Qdc::Instance::Outcome::Primary);
	QVERIFY(QDir(home).exists());
#ifndef _WIN32
	QVERIFY(!(QFile::permissions(home) & (QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther)));
#endif
}

void TestInstance::aSecondStartHandsItsLinksOver()
{
	QTemporaryDir dir;

	Qdc::Instance first(dir.path());
	QCOMPARE(first.claim({}), Qdc::Instance::Outcome::Primary);
	QSignalSpy requested(&first, &Qdc::Instance::requested);

	const QStringList links = {QStringLiteral("adcs://example.org:1511"),
	                           QStringLiteral("dchub://example.org")};
	QCOMPARE(claimElsewhere(dir.path(), links), Qdc::Instance::Outcome::Forwarded);

	QTRY_COMPARE(requested.count(), 1);
	QCOMPARE(requested.at(0).at(0).toStringList(), links);

	/* With nothing to open it still asks for the window. */
	QCOMPARE(claimElsewhere(dir.path(), {}), Qdc::Instance::Outcome::Forwarded);
	QTRY_COMPARE(requested.count(), 2);
	QVERIFY(requested.at(1).at(0).toStringList().isEmpty());
}

void TestInstance::anotherHomeRunsBeside()
{
	QTemporaryDir dir;

	Qdc::Instance first(dir.filePath(QStringLiteral("one")));
	QCOMPARE(first.claim({}), Qdc::Instance::Outcome::Primary);

	Qdc::Instance second(dir.filePath(QStringLiteral("two")));
	QCOMPARE(second.claim({}), Qdc::Instance::Outcome::Primary);

	QVERIFY(Qdc::Instance::serverName(dir.filePath(QStringLiteral("one")))
	        != Qdc::Instance::serverName(dir.filePath(QStringLiteral("two"))));
}

void TestInstance::nobodyAnsweringIsSaid()
{
#ifdef _WIN32
	QSKIP("a named pipe cannot be taken away from the server that holds it");
#endif
	QTemporaryDir dir;

	/* Held, but by something that never listens, as a start part way up would be. */
	Qdc::Instance first(dir.path());
	QCOMPARE(first.claim({}), Qdc::Instance::Outcome::Primary);
	QLocalServer::removeServer(Qdc::Instance::serverName(dir.path()));

	QCOMPARE(claimElsewhere(dir.path(), {}, 300), Qdc::Instance::Outcome::Unreachable);
}

void TestInstance::theHomeChosenIsWhereDefaultsGo()
{
	QVERIFY(Qdc::Home::isDefault());
	QCOMPARE(Qdc::Home::directory(), QStringLiteral("~/.quickdc"));
	QCOMPARE(Qdc::Home::downloads(), QStringLiteral("~/.quickdc/downloads"));

	QTemporaryDir dir;
	Qdc::Home::set(dir.path());
	QVERIFY(!Qdc::Home::isDefault());
	QCOMPARE(Qdc::Home::downloads(), QDir::cleanPath(dir.path()) + QStringLiteral("/downloads"));

	Qdc::Home::set(QString());
	QVERIFY(Qdc::Home::isDefault());
}

QTEST_GUILESS_MAIN(TestInstance)

#include "tst_instance.moc"
