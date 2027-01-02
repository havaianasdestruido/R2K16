
#include "rbx/TaskScheduler.h"
#include "rbx/Boost.hpp" // Phase 21: on-disk case; lowercase only worked on Windows/macOS
#include "rbx/TaskScheduler.Job.h"
#include "CPUCount.h"
#include "boost/enable_shared_from_this.hpp"
#include "rbx/Log.h"
#include "rbx/Profiler.h"
#ifndef _WIN32
#include <time.h> // Phase 21: nanosleep(); usleep() was removed from POSIX.1-2008 and is hidden under strict feature macros
#endif

using namespace RBX;
using boost::shared_ptr;

#include "CPUCount.h"

#define JOIN_TIMEOUT (1000*20) // 20 seconds

LOGGROUP(TaskSchedulerRun)
LOGGROUP(TaskSchedulerFindJob)

class TaskScheduler::Thread : public boost::enable_shared_from_this<Thread>
{
	boost::scoped_ptr<boost::thread> thread;
	// Phase 21: done/enabled are written by other threads (end(),
	// disableThreads()/enableThreads()) and read in loop() with no
	// lock held, so volatile bool was a data race (and volatile does
	// not order anything on Linux/GCC). rbx::atomic<int> keeps the
	// same read/write syntax at every use site in this file.
	rbx::atomic<int> done;
	TaskScheduler* const taskScheduler;

	Thread(TaskScheduler* taskScheduler)
		:done(0)
		,taskScheduler(taskScheduler)
		,enabled(1)
	{}
public:
	shared_ptr<Job> job;
	rbx::atomic<int> enabled;
	static shared_ptr<Thread> create(TaskScheduler* taskScheduler)
	{
		shared_ptr<Thread> thread(new Thread(taskScheduler));

        static rbx::atomic<int> count;
		std::string name = RBX::format("Roblox TaskScheduler Thread %d", static_cast<int>(++count));

		// loop holds a shared_ptr to the thread, so it won't be collected before the loop exits :)
		thread->thread.reset(new boost::thread(RBX::thread_wrapper(boost::bind(&Thread::loop, thread), name.c_str())));
		return thread;
	}

	void end()
	{
		done = true;
#ifdef __linux__
		// Phase 21 (wave 17): an idle thread may be parked in
		// waitForIdleWork; wake it so join()/dropThread() do not wait
		// out the idle timeout. Safe during teardown because the
		// idle members are declared before `threads` (see header).
		taskScheduler->wakeIdleThreads();
#endif
	}

	void join()
	{
		end();
#ifdef __linux__
		// Phase 21 (wave 16): never destroy a joinable boost::thread.
		// The old code ignored the timed_join result, so after the 20 s
		// timeout the scoped_ptr destructor ran on a still-joinable
		// thread and terminated the process; the self-join case skipped
		// the join and hit the same destructor. Detaching a timed-out
		// worker instead would let it keep touching taskScheduler after
		// the scheduler is gone (use-after-free), so on Linux the
		// timeout is a diagnostic point, not an abandonment: log it,
		// then join for real. A hung job now hangs shutdown visibly
		// instead of crashing it or corrupting memory. Self-join is
		// the one safe detach: loop() holds a shared_ptr to this
		// Thread, so it outlives the boost::thread object.
		if (!thread)
			return;
		if (thread->get_id() == boost::this_thread::get_id())
		{
			thread->detach();
			return;
		}
		if (!thread->timed_join(boost::posix_time::milliseconds(JOIN_TIMEOUT)))
		{
			if (RBX::Log::current())
				RBX::Log::current()->writeEntry(RBX::Log::Information,
					"TaskScheduler::Thread::join timed out after 20s; waiting for the job to finish instead of destroying a joinable thread");
			thread->join();
		}
#else
		if (thread->get_id() != boost::this_thread::get_id())
			thread->timed_join(boost::posix_time::milliseconds(JOIN_TIMEOUT));
#endif
	}

	void printJobInfo()
	{
		if (RBX::Log::current() && job)
		{
			Time now = Time::now<Time::Fast>();
			std::stringstream ss;
			if (job->isRunning())
				ss << "TaskScheduler::Job: " << job->name.c_str() << ", state: " << (int)job->getState() << ", seconds spend in job: " << (now - job->stepStartTime).seconds();
			else
				ss << "TaskScheduler::Job: " << job->name.c_str() << ", state: " << (int)job->getState();

			RBX::Log::current()->writeEntry(RBX::Log::Information, ss.str().c_str());
		}
	}

	~Thread()
	{
		join();
	}

	void loop();
	void releaseJob();
	TaskScheduler::StepResult runJob();
};

void TaskScheduler::printJobs()
{
	std::for_each(threads.begin(), threads.end(), boost::bind(&Thread::printJobInfo, _1));
}

void TaskScheduler::endAllThreads()
{
	std::for_each(threads.begin(), threads.end(), boost::bind(&Thread::join, _1));
}

void TaskScheduler::setThreadCount(ThreadPoolConfig threadConfig)
{
	static const unsigned int kDefaultCoreCount = 1;
	int realCoreCount = RbxTotalUsableCoreCount(kDefaultCoreCount);

	int requestedCount;
	RBX::mutex::scoped_lock lock(mutex);
	if (threadConfig==Auto)
	{
		// automatic: 1 thread per core
		requestedCount = realCoreCount;
	}
	else if (threadConfig>=PerCore1)
	{
		requestedCount = realCoreCount * (threadConfig - PerCore1 + 1);
	}
	else
	{
		requestedCount = (int) threadConfig;
	}

	RBXASSERT(requestedCount>0);

	desiredThreadCount = (size_t)requestedCount;
#ifdef __linux__
	wakeIdleThreads(); // Phase 21: idle threads re-check shouldDropThread()
#endif

	while (threads.size() < (size_t)requestedCount)
		threads.push_back(Thread::create(this));
}


TaskScheduler::StepResult TaskScheduler::Thread::runJob()
{
	job->stepStartTime = Time::now<Time::Fast>();

	TaskScheduler::Job::Stats stats(*job, job->stepStartTime);

	job->preStep();
	
	TaskScheduler::StepResult result;
	++taskScheduler->runningJobCount;
	RBXASSERT(currentJob.get()==NULL);
	currentJob.reset(job.get());

	// No need for exception handling. If an exception is thrown here
	// then we should abort the application.
	taskScheduler->taskCount++;
	result = job->step(stats);

	RBXASSERT(currentJob.get()==job.get());
	currentJob.reset(NULL);
	--taskScheduler->runningJobCount;

	job->postStep(result);

	job->lastThreadUsed = shared_from_this();

	return result;
}


bool TaskScheduler::conflictsWithScheduledJob(RBX::TaskScheduler::Job* job) const
{
	if (threads.size() == 1)
		return false;

	const shared_ptr<Arbiter>& arbiter = job->getArbiter();
	if (!arbiter)
		return false;

	for (Threads::const_iterator iter = threads.begin(); iter != threads.end(); ++iter)
	{
		RBX::TaskScheduler::Job* other = (*iter)->job.get();
		if (other)
		{
			if (Job::haveDifferentArbiters(job, other))
				continue;	// different Arbiter domains can run concurrently

			if (arbiter->areExclusive(job, other))
				return true;
		}
	}
	return false;
}


void TaskScheduler::Thread::releaseJob()
{
	job->state = Job::Unknown;

	if (job->isRemoveRequested)
	{
		if (job->joinEvent)
			job->joinEvent->Set();

		if( taskScheduler->cyclicExecutiveEnabled && job->cyclicExecutive )
		{
			taskScheduler->releaseCyclicExecutive(job.get());
		}

	}
	else
	{
		taskScheduler->scheduleJob(*job);
	}
	job.reset();
#ifdef __linux__
	// Phase 21 (wave 17): finishing a job can unblock arbiter-
	// conflicting waiting jobs and release the cyclic executive,
	// neither of which scheduleJob() signals on the remove-requested
	// path. Wake idle threads to re-check. (The scheduleJob() path
	// signals too; a second broadcast is harmless.)
	wakeIdleThreads();
#endif
}


bool TaskScheduler::shouldDropThread() const
{
	RBXASSERT(desiredThreadCount <= threads.size());
	return desiredThreadCount < threads.size();
}
void TaskScheduler::dropThread(Thread* thread)
{
	thread->end();
	for(Threads::iterator iter = threads.begin(); iter != threads.end(); ++iter){
		if(iter->get() == thread){
			threads.erase(iter);
			break;
		}
	}
}

void TaskScheduler::disableThreads(int count, Threads& threads)
{
	for (Threads::const_iterator iter = this->threads.begin(); count>0 && iter != this->threads.end(); ++iter)
	{
		const shared_ptr<Thread>& t = *iter;
		if (t->job)
			continue;
		if (!t->enabled)
			continue;
		t->enabled = false;
		threads.push_back(t);
		count--;
	}
}

void TaskScheduler::enableThreads(Threads& threads)
{
	for (Threads::const_iterator iter = threads.begin(); iter != threads.end(); ++iter)
	{
		RBXASSERT(!(*iter)->enabled);
		(*iter)->enabled = true;
	}
#ifdef __linux__
	if (!threads.empty())
		wakeIdleThreads(); // Phase 21: re-enabled threads may take work now
#endif
	threads.clear();
}

void TaskScheduler::Thread::loop()
{
	Profiler::onThreadCreate(format("TS %p", this).c_str());

	taskScheduler->incrementThreadCount();

	TaskScheduler::Threads participatingThreads;	// threads that are turned off during a parallel run

	shared_ptr<Thread> self(shared_from_this());
	while (!done)
	{
#ifdef __linux__
		// Phase 21 (wave 17): snapshot the idle generation BEFORE
		// looking for a job, so a signal landing between the
		// no-job decision and the wait is caught by the wait
		// predicate instead of being lost. The timeout is computed
		// under the scheduler mutex below.
		const unsigned long long idleGeneration = taskScheduler->idleGenerationSnapshot();
		double idleTimeoutSeconds = 0.010;
#endif
		{
			RBX::mutex::scoped_lock lock(taskScheduler->mutex);
			FASTLOG1(FLog::TaskSchedulerFindJob,
				"Took mutex %p in thread TaskScheduler::Thread::loop", &(taskScheduler->mutex));
				
			const RBX::Time start(taskScheduler->schedulerDutyCycle.startSample());

			if (job)
			{
				taskScheduler->enableThreads(participatingThreads);
				job->allotedConcurrency = -1;
				job->notifyCoordinatorsPostStep();
				releaseJob();
			}

			if(taskScheduler->shouldDropThread())
				taskScheduler->dropThread(this);
			else
			{
				if (enabled && !done)
				{
					job = taskScheduler->findJobToRun(self);
					if (job)
					{
						RBXASSERT(!job->isDisabled());
						// This must be synchronized with findJobToRun
						// because Coordinators expect atomicity with
						// isInhibited
						job->notifyCoordinatorsPreStep();

						taskScheduler->disableThreads(job->getDesiredConcurrencyCount() - 1, participatingThreads);
						job->allotedConcurrency = int(participatingThreads.size()) + 1;
					}
				}
			}

			taskScheduler->schedulerDutyCycle.stopSample(start);

			FASTLOG1(FLog::TaskSchedulerFindJob,
				"Releasing mutex %p in TaskScheduler::Thread::loop", &(taskScheduler->mutex));

			if (done)
				break;
#ifdef __linux__
			if (!job)
				idleTimeoutSeconds = taskScheduler->idleWaitTimeoutSeconds();
#endif
		}

		if (job)
		{
			if (runJob() == TaskScheduler::Done)
				job->isRemoveRequested = true;
		}
		else
		{
#ifdef __linux__
			// Phase 21 (wave 17): signaled idle wait instead of the
			// 1 ms nap. Returns immediately when add/reschedule/
			// scheduleJob/enable/end bumped the generation since the
			// snapshot at the top of this iteration (no lost wakeup,
			// including the disabled/arbiter-conflict case wave 16
			// napped through), otherwise at the earliest of the next
			// sleeping job's due time, the cyclic frame boundary and
			// the 10 ms cap for time-based eligibility nobody
			// signals. No busy-spin: the wait has a floor and even a
			// condvar failure falls back to a 1 ms nap inside.
			taskScheduler->waitForIdleWork(idleGeneration, idleTimeoutSeconds);
#else
			Time::Interval sleepTime = taskScheduler->getShortestSleepTime();
			if (sleepTime.seconds()>0)
			{
				// The most efficient thing is to sleep for a super-short period of time.
				// This is more efficient than waiting on a mutex, and the timespan is
				// short enough to make the system responsive.
#ifdef _WIN32
				::Sleep(1);
#else
				// Phase 21: nanosleep instead of usleep (see <time.h>
				// include above). Same 1 ms idle nap; EINTR just wakes
				// the loop early to re-check for work/done.
				const struct timespec nap = {0, 1000000};
				::nanosleep(&nap, NULL);
#endif
			}
#endif
		}
	}

	if (job)
	{
		RBX::mutex::scoped_lock lock(taskScheduler->mutex);
		taskScheduler->enableThreads(participatingThreads);
		job->allotedConcurrency = -1;
		job->notifyCoordinatorsPostStep();
		releaseJob();
	}

	taskScheduler->decrementThreadCount();

	Profiler::onThreadExit();
}


void TaskScheduler::getJobsInfo(std::vector<shared_ptr<const Job> >& result)
{
	RBX::mutex::scoped_lock lock(mutex);
	for (AllJobs::iterator iter = allJobs.begin(); iter!=allJobs.end(); ++iter)
		result.push_back(*iter);
}

static void setJobExtendedStatsWindow(shared_ptr<TaskScheduler::Job> job, double seconds)
{
	job->getDutyCycleWindow().setMaxWindow(Time::Interval(seconds));
	if(seconds == 0.0)
	{
		job->getDutyCycleWindow().clear();
	}
}

RBX::Time::Interval maxDutyCycleWindow(0.0);

void TaskScheduler::setJobsExtendedStatsWindow(double seconds)
{
	maxDutyCycleWindow = Time::Interval(seconds);

	std::vector<boost::shared_ptr<TaskScheduler::Job> > jobs;
	{
		RBX::mutex::scoped_lock lock(mutex);
		for (AllJobs::iterator iter = allJobs.begin(); iter!=allJobs.end(); ++iter)
			jobs.push_back(*iter);
	}
	std::for_each(jobs.begin(), jobs.end(), boost::bind(setJobExtendedStatsWindow, _1, seconds));
}

void TaskScheduler::cancelCyclicExecutive()
{
	// It turns out that determining this is a server may happen late enough that a lock is needed.
	RBX::mutex::scoped_lock lock(mutex);

	cyclicExecutiveEnabled = false;
	for (CyclicExecutiveJobs::iterator i = cyclicExecutiveJobs.begin(); i != cyclicExecutiveJobs.end(); ++i)
	{
		Job* j = i->job.get();
		j->cyclicExecutive = false;
		if( i->isRunning == false )
		{
			scheduleJob( *j );
		}
	}
	cyclicExecutiveJobs.clear();

	RBXASSERT( cyclicExecutiveJobs.empty() );
#ifdef __linux__
	wakeIdleThreads(); // Phase 21: cyclic gating lifted for waiting jobs
#endif
}

void TaskScheduler::releaseCyclicExecutive(TaskScheduler::Job* job)
{
	RBXASSERT(std::find( cyclicExecutiveJobs.begin(), cyclicExecutiveJobs.end(), *job ) != cyclicExecutiveJobs.end());
	cyclicExecutiveJobs.erase(std::find( cyclicExecutiveJobs.begin(), cyclicExecutiveJobs.end(), *job ));
}

void TaskScheduler::getJobsByName(const std::string& name, std::vector<boost::shared_ptr<const Job> >& result)
{
	RBX::mutex::scoped_lock lock(mutex);
	for (AllJobs::iterator iter = allJobs.begin(); iter!=allJobs.end(); ++iter)
	{
		if((*iter)->name == name)
		{
			result.push_back(*iter);
		}
	}
}
