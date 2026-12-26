/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "corethread.h"
#include "boardbridge.h"
#include "completed.h"
#include "configbridge.h"
#include "corechannel.h"
#include "favourites.h"
#include "hubbridge.h"
#include "hubdirectory.h"
#include "recenthubs.h"

#include <api/core.h>

#include <QDebug>
#include <QElapsedTimer>

#include <chrono>
#include <exception>
#include <utility>

namespace {

/**
 * What a blocking call and the job it queued say to each other.
 *
 * Shared rather than left on the waiter's stack, because the two ends do not
 * finish together: a wait that expires returns while the job is still queued, and
 * a condition variable the waiter has already destroyed is not one the core
 * thread can safely notify.
 */
struct Rendezvous {
	std::mutex mutex;
	std::condition_variable changed;

	bool started = false;
	bool done = false;

	/** Set by a waiter that gave up, and the job's instruction not to run. */
	bool abandoned = false;

	std::exception_ptr failure;
};

/**
 * How long a blocking call may park the caller before it is worth saying so.
 *
 * Generous on purpose: registering a listener behind a reactor mid-turn is
 * allowed to cost a turn. Anything past this is a call that does not belong on
 * the thread that draws.
 */
const int SLOW_CALL_MS = 100;

/* Re-emits every event the core reports as the thread's own signal. */
class EventRelay final : public QuickDC::Api::EventSink {
	public:
		explicit EventRelay(Qdc::CoreChannel* channel) : channel(channel) { }

		void deliver(const QuickDC::Api::Event& event) override
		{
			channel->deliver(event);
		}

	private:
		Qdc::CoreChannel* channel;
};

}

Qdc::CoreThread::CoreThread(QObject* parent)
	: QThread(parent)
	, m_channel(new CoreChannel(this))
{

	setObjectName(QStringLiteral("quickdc-core"));
}

Qdc::CoreThread::~CoreThread()
{
	shutdown();
}

void Qdc::CoreThread::setPreferenceFiles(const QString& configFile,
                                         const QString& sessionFile,
                                         const QString& queueFile)
{
	m_configFile = configFile;
	m_sessionFile = sessionFile;
	m_queueFile = queueFile;
	m_useExplicitFiles = true;
}

void Qdc::CoreThread::setHomeDirectory(const QString& directory)
{
	m_home = directory;
}

bool Qdc::CoreThread::startAndWait()
{
	{
		std::lock_guard<std::mutex> guard(m_mutex);
		if (m_state != State::Idle) return m_state == State::Running;
		m_state = State::Starting;
	}

	start();

	std::unique_lock<std::mutex> lock(m_mutex);
	m_stateChanged.wait(lock, [this] {
		return m_state != State::Starting;
	});

	return m_state == State::Running;
}

QString Qdc::CoreThread::failureReason() const
{
	std::lock_guard<std::mutex> guard(m_mutex);
	return m_failure;
}

bool Qdc::CoreThread::isCoreRunning() const
{
	std::lock_guard<std::mutex> guard(m_mutex);
	return m_state == State::Running;
}

QuickDC::Core* Qdc::CoreThread::core() const
{
	/*
	 * No lock: m_core is only ever written by run(), on this thread, so a
	 * caller that passes the test is the thread that wrote it. Anyone else is
	 * told there is no core, which is the answer they are entitled to act on.
	 */
	return (QThread::currentThread() == this) ? m_core : nullptr;
}

void Qdc::CoreThread::shutdown()
{
	Q_ASSERT_X(QThread::currentThread() != this, "CoreThread::shutdown",
	           "a job cannot shut down the thread it is running on");

	{
		std::lock_guard<std::mutex> guard(m_mutex);

		/* Never started, so there is no thread to join. */
		if (m_state == State::Idle) return;
	}

	{
		std::lock_guard<std::mutex> guard(m_mutex);
		m_stopRequested = true;
		if (m_core) m_core->requestStop();
	}

	/*
	 * Unconditional, including for a core that failed to build or has already
	 * finished: run() having returned is not the same as the thread being
	 * joined, and ~QThread aborts on one that is still going.
	 */
	wait();
}

void Qdc::CoreThread::post(std::function<void()> job)
{
	if (!job) return;

	std::lock_guard<std::mutex> guard(m_mutex);
	if (m_state != State::Running || !m_core) return;
	m_core->post(std::move(job));
}

bool Qdc::CoreThread::runOnCoreBlocking(std::function<void()> job, int timeout)
{
	if (!job) return false;

	if (QThread::currentThread() == this)
	{
		job();
		return true;
	}

	/*
	 * One per call, so two callers waiting at once do not wake each other, and
	 * shared so that whichever end finishes last is the one that destroys it.
	 */
	auto meeting = std::make_shared<Rendezvous>();

	{
		std::lock_guard<std::mutex> guard(m_mutex);
		if (m_state != State::Running || !m_core) return false;

		const bool queued = m_core->post([meeting, job = std::move(job)] {
			{
				std::lock_guard<std::mutex> inner(meeting->mutex);

				/*
				 * The waiter gave up before this job was reached, and its stack -
				 * which is what the job captured - is gone with it. Not running
				 * the job is the whole of what abandoning one means.
				 */
				if (meeting->abandoned) return;

				meeting->started = true;
			}

			std::exception_ptr failure;

			try
			{
				job();
			}
			catch (...)
			{
				failure = std::current_exception();
			}

			{
				/*
				 * Held across the notify rather than released before it: the
				 * waiter wakes, sees the flag and returns, and a notify made
				 * after that lands on a condition variable nothing owns.
				 */
				std::lock_guard<std::mutex> inner(meeting->mutex);
				meeting->failure = failure;
				meeting->done = true;
				meeting->changed.notify_one();
			}
		});

		if (!queued) return false;
	}

	QElapsedTimer parked;
	parked.start();

	bool answered = false;

	{
		std::unique_lock<std::mutex> lock(meeting->mutex);

		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::milliseconds(timeout);

		/*
		 * A job that has started cannot be abandoned - it is reading this thread's
		 * stack - so the deadline only decides whether a job still queued is
		 * called off. Once it is running there is nothing to do but see it out.
		 */
		answered = meeting->changed.wait_until(lock, deadline, [&meeting] {
			return meeting->done;
		});

		if (!answered && meeting->started)
		{
			meeting->changed.wait(lock, [&meeting] { return meeting->done; });
			answered = true;
		}

		if (!answered) meeting->abandoned = true;

		if (meeting->failure)
		{
			std::exception_ptr failure = meeting->failure;
			lock.unlock();
			std::rethrow_exception(failure);
		}
	}

	const qint64 spent = parked.elapsed();

	if (spent > SLOW_CALL_MS)
	{
		qWarning("a blocking core call held the calling thread for %lld ms; "
		         "if this was the thread that draws, that was a frozen window",
		         static_cast<long long>(spent));
	}

	return answered;
}

bool Qdc::CoreThread::submit(const QuickDC::Api::Command& command)
{
	std::lock_guard<std::mutex> guard(m_mutex);
	if (m_state != State::Running || !m_core) return false;
	return m_core->submit(command);
}

void Qdc::CoreThread::run()
{
	QString failure;
	QuickDC::Core* built = nullptr;

	try
	{
		if (m_useExplicitFiles)
		{
			built = new QuickDC::Core(m_configFile.toStdString(),
			                          m_sessionFile.toStdString(),
			                          m_queueFile.toStdString());
		}
		else
		{
			QuickDC::Core::Home home;
			home.directory = m_home.isEmpty() ? std::string(QUICKDC_HOME) : m_home.toStdString();
			/* A fresh home, wherever it is, goes through the setup. */
			home.askFirst = true;
			if (m_mode) home.mode = toCore(*m_mode);
			built = new QuickDC::Core(home);
		}
	}
	catch (const std::exception& e)
	{
		failure = QString::fromUtf8(e.what());
	}
	catch (...)
	{
		failure = QStringLiteral("the QuickDC core threw an unrecognised exception");
	}

	if (!built && failure.isEmpty())
		failure = QStringLiteral("the QuickDC core could not be constructed");

	if (!built)
	{
		{
			std::lock_guard<std::mutex> guard(m_mutex);
			m_state = State::Failed;
			m_failure = failure;
		}
		m_stateChanged.notify_all();
		emit coreFailed(failure);
		return;
	}

	{
		std::lock_guard<std::mutex> guard(m_mutex);
		m_core = built;

		/* A shutdown() that came in while the core was being built. */
		if (m_stopRequested) m_core->requestStop();
	}

	/*
	 * Running only once the core's inbox accepts work, so that a post() made the
	 * moment startAndWait() returns is never refused.
	 */
	EventRelay relay(m_channel);
	QuickDC::Subscription events = m_core->subscribe(&relay);

	m_core->runUntilStopped([this] {
		/* Before running is said, so a bridge built on hearing it has the settings. */
		m_channel->offerSnapshot(m_core->settingsSnapshot(), m_core->state());

		{
			std::lock_guard<std::mutex> guard(m_mutex);
			m_state = State::Running;
		}
		m_stateChanged.notify_all();
		emit coreStarted();
	});

	/*
	 * The inbox has closed and run what it held, so a caller blocked in
	 * runOnCoreBlocking() has had its job run or been told the core stopped.
	 */
	{
		std::lock_guard<std::mutex> guard(m_mutex);
		m_state = State::Stopping;
		m_core = nullptr;
	}

	events.reset();
	delete built;

	{
		std::lock_guard<std::mutex> guard(m_mutex);
		m_state = State::Stopped;
	}
	m_stateChanged.notify_all();

	emit coreStopped();
}

bool Qdc::Testing::runOnCore(CoreThread* thread, std::function<void()> job, int timeout)
{
	return thread && thread->runOnCoreBlocking(std::move(job), timeout);
}

void Qdc::Testing::post(CoreThread* thread, std::function<void()> job)
{
	if (thread) thread->post(std::move(job));
}

QuickDC::Core* Qdc::Testing::core(CoreThread* thread)
{
	return thread ? thread->core() : nullptr;
}

void Qdc::Testing::announce(Favourites& kept, const QStringList& urls)
{
	QuickDC::Api::Events::FavouriteHubs told;
	for (const QString& url : urls) told.urls.push_back(url.toStdString());
	kept.take(told);
}

void Qdc::Testing::announce(RecentHubs& recent, const QList<RecentHub>& hubs)
{
	QuickDC::Api::Events::RecentHubs told;
	for (const RecentHub& hub : hubs)
		told.hubs.push_back({hub.url.toStdString(), hub.name.toStdString(),
		                     static_cast<uint64_t>(hub.visited.toSecsSinceEpoch())});
	recent.take(told);
}

void Qdc::Testing::announce(Completed& completed, const QList<CompletedDownload>& downloads)
{
	QuickDC::Api::Events::CompletedDownloads told;
	for (const CompletedDownload& one : downloads)
		told.downloads.push_back({one.filename.toStdString(), one.tth.toStdString(), one.size,
		                          static_cast<uint64_t>(one.finished.toSecsSinceEpoch())});
	completed.take(told);
}

void Qdc::Testing::announce(HubDirectory& directory, const QVector<HubListEntry>& hubs,
                            const QList<HubListSource>& sources)
{
	QuickDC::Api::Events::HubListSources listed;
	for (const HubListSource& one : sources)
		listed.sources.push_back({one.url.toStdString(),
		                          one.fetched.isValid() ? static_cast<uint64_t>(one.fetched.toSecsSinceEpoch()) : 0,
		                          static_cast<uint64_t>(one.hubs), one.cached, one.fetching,
		                          one.error.toStdString(), one.waiting.toStdString()});
	directory.take(listed);

	QuickDC::Api::Events::HubDirectory merged;
	for (const HubListEntry& hub : hubs)
	{
		QuickDC::HubListEntry entry;
		entry.name = hub.name.toStdString();
		entry.address = hub.address.toStdString();
		entry.description = hub.description.toStdString();
		entry.country = hub.country.toStdString();
		entry.users = hub.users;
		entry.shared = hub.shared;
		entry.minshare = hub.minshare;
		entry.minslots = hub.minslots;
		entry.maxhubs = hub.maxhubs;
		entry.maxusers = hub.maxusers;
		merged.hubs.push_back({entry, {}});
	}
	directory.take(merged);
}

namespace {

QuickDC::BoardEntry to_core(const Qdc::BoardEntry& entry)
{
	QuickDC::BoardEntry converted;
	converted.tth = entry.tth.toStdString();
	converted.size = entry.size;
	converted.board = entry.board.toStdString();
	converted.cid = entry.cid.toStdString();
	converted.nick = entry.nick.toStdString();
	converted.parent = entry.parent.toStdString();
	converted.thread = entry.thread.toStdString();
	converted.subject = entry.subject.toStdString();
	converted.timestamp = entry.timestamp;
	converted.removed = entry.removed;
	return converted;
}

}

void Qdc::Testing::announceBoard(BoardBridge& boards, const QString& hubKey, const BoardInfo& board, bool left)
{
	QuickDC::Api::Events::BoardState told;
	told.hubUrl = hubKey.toStdString();
	told.board = board.name.toStdString();
	told.described = true;
	told.descriptor.name = told.board;
	told.descriptor.title = board.title.toStdString();
	told.descriptor.description = board.description.toStdString();
	told.descriptor.permissions = board.permissions;
	told.descriptor.maxSize = board.maxSize;
	told.descriptor.newest = board.newest;
	told.descriptor.oldest = board.oldest;
	told.descriptor.posts = board.posts;
	told.subscribed = !left;
	told.left = left;
	boards.take(told);
}

void Qdc::Testing::announceNetStatus(CoreThread* thread, const HubBridge& hub, bool connected, bool secure,
                                     const QString& tlsVersion, const QString& tlsCipher, const QString& tlsGroup)
{
	QuickDC::Api::Events::HubNetStatus told;
	told.hub = hub.handle();
	told.status = connected ? QuickDC::Api::NetStatus::Connected : QuickDC::Api::NetStatus::Disconnected;
	told.secure = secure;
	told.tlsVersion = tlsVersion.toStdString();
	told.tlsCipher = tlsCipher.toStdString();
	told.tlsGroup = tlsGroup.toStdString();
	post(thread, [thread, told] { thread->channel()->deliver(told); });
}

void Qdc::Testing::announceRefused(CoreThread* thread, const HubBridge& hub, int code,
                                   const QString& message, const QString& command)
{
	const QuickDC::Api::Events::HubRefused refused{hub.handle(), code, message.toStdString(),
	                                               command.toStdString()};
	post(thread, [thread, refused] { thread->channel()->deliver(refused); });
}

void Qdc::Testing::announceCommand(CoreThread* thread, const HubBridge& hub, quint64 id, const QStringList& path,
                                    const QList<HubCommandQuestion>& questions, bool onUser, bool separator)
{
	QuickDC::Api::Events::UserCommandOffered offered;
	offered.hub = hub.handle();
	offered.command.id = id;
	offered.command.contexts = onUser ? QuickDC::UserCommand::OnUser : QuickDC::UserCommand::OnHub;
	offered.command.separator = separator;
	for (const QString& name : path) offered.command.path.push_back(name.toStdString());
	for (const HubCommandQuestion& asked : questions)
	{
		QuickDC::UserCommandQuestion question{asked.text.toStdString(), {}, static_cast<size_t>(asked.chosen)};
		for (const QString& choice : asked.choices) question.choices.push_back(choice.toStdString());
		offered.command.questions.push_back(question);
	}
	post(thread, [thread, offered] { thread->channel()->deliver(offered); });
}

void Qdc::Testing::announceCertificateChanged(CoreThread* thread, const HubBridge& hub, const QString& keyprint,
                                               bool address)
{
	const QuickDC::Api::Events::HubCertificateChanged changed{hub.handle(), keyprint.toStdString(), address};
	QuickDC::Api::Events::HubNetStatus failed;
	failed.hub = hub.handle();
	failed.status = QuickDC::Api::NetStatus::TlsError;
	failed.secure = true;
	post(thread, [thread, changed, failed] {
		thread->channel()->deliver(changed);
		thread->channel()->deliver(failed);
	});
}

void Qdc::Testing::announceRedirect(CoreThread* thread, const HubBridge& hub, const QString& address,
                                     const QString& url, Redirect::Kind kind)
{
	using Why = QuickDC::Api::Events::HubRedirect::Why;

	QuickDC::Api::Events::HubRedirect sent;
	sent.hub = hub.handle();
	sent.address = address.toStdString();
	sent.url = url.toStdString();
	sent.why = kind == Redirect::Kind::Offered       ? Why::Policy
	         : kind == Redirect::Kind::OtherProtocol ? Why::OtherProtocol
	         : kind == Redirect::Kind::Downgrade     ? Why::Downgrade
	         : kind == Redirect::Kind::Loop          ? Why::Loop
	                                                 : Why::Invalid;

	QuickDC::Api::Events::HubNetStatus ended;
	ended.hub = hub.handle();
	ended.status = QuickDC::Api::NetStatus::Disconnected;
	post(thread, [thread, sent, ended] {
		thread->channel()->deliver(sent);
		thread->channel()->deliver(ended);
	});
}

void Qdc::Testing::announceGone(BoardBridge& boards, const QString& hubKey, const QString& board)
{
	QuickDC::Api::Events::BoardState told;
	told.hubUrl = hubKey.toStdString();
	told.board = board.toStdString();
	told.gone = true;
	boards.take(told);
}

void Qdc::Testing::announceEntries(BoardBridge& boards, const QString& hubKey, const QString& board,
                                   const QVector<BoardEntry>& entries, int unread, bool whole)
{
	QuickDC::Api::Events::BoardEntries told;
	told.hubUrl = hubKey.toStdString();
	told.board = board.toStdString();
	for (const BoardEntry& entry : entries) told.entries.push_back(to_core(entry));
	told.whole = whole;
	told.unread = unread;
	boards.take(told);
}

void Qdc::Testing::announceRead(BoardBridge& boards, const QString& hubKey, const QString& board, int unread,
                                const QStringList& read, bool whole)
{
	QuickDC::Api::Events::BoardRead told;
	told.hubUrl = hubKey.toStdString();
	told.board = board.toStdString();
	told.unread = unread;
	for (const QString& tth : read) told.read.push_back(tth.toStdString());
	told.whole = whole;
	boards.take(told);
}

void Qdc::Testing::announcePost(BoardBridge& boards, const BoardPost& post, const QString& attributedTo)
{
	using Status = QuickDC::Api::Events::PostStatus;
	Status told;
	told.tth = post.tth.toStdString();
	told.state = post.state == PostState::Disputed ? Status::State::Disputed : Status::State::Verified;
	told.post.tth = told.tth;
	told.post.cid = post.cid.toStdString();
	told.post.parent = post.parent.toStdString();
	told.post.subject = post.subject.toStdString();
	told.post.body = post.body.toStdString();
	told.post.dated = post.dated;
	told.post.date = post.date;
	told.post.richText = post.richText;
	told.attributedTo = attributedTo.toStdString();
	boards.take(told);
}

void Qdc::Testing::announceUnreadable(BoardBridge& boards, const QString& tth)
{
	using Status = QuickDC::Api::Events::PostStatus;
	Status told;
	told.tth = tth.toStdString();
	told.state = Status::State::Unreadable;
	told.why = Status::Why::NotAPost;
	boards.take(told);
}
