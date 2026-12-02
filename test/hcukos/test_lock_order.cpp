// hcukOS - host reproduction of the beta1 multi-pool hang (ABBA deadlock)
//   stratum task:  StratumManager::dispatch()   holds m_mutex      -> create_job_*()  takes job mutex
//   jobs task:     create_jobs_task()            holds job mutex   -> selectAsicDiff()
// beta1's StratumManagerHC::selectAsicDiff() took m_mutex -> deadlock. beta1.1/beta2 read a flag instead.
// Build: g++ -std=c++17 -O1 -pthread test_lock_order.cpp -o t && ./t
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <atomic>

static pthread_mutex_t m_mutex = PTHREAD_MUTEX_INITIALIZER;   // StratumManager::m_mutex
static pthread_mutex_t job_mutex = PTHREAD_MUTEX_INITIALIZER; // current_stratum_job_mutex
static std::atomic<bool> stop{false}, deadlock{false};
static volatile bool lockedFlag = true;
static bool beta1 = true;

static bool lockTimed(pthread_mutex_t *m)
{
    timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 2;
    if (pthread_mutex_timedlock(m, &ts) != 0) { deadlock = true; stop = true; return false; }
    return true;
}

static unsigned selectAsicDiff(unsigned d)
{
    if (beta1) {                       // beta1: PThreadGuard lock(m_mutex)
        if (!lockTimed(&m_mutex)) return d;
        bool l = lockedFlag;
        pthread_mutex_unlock(&m_mutex);
        return l ? d : d / 2;
    }
    return lockedFlag ? d : d / 2;     // beta1.1: lock-free
}

static void *stratumTask(void *)       // dispatch(): m_mutex -> create_job_mining_notify(): job mutex
{
    while (!stop) {
        if (!lockTimed(&m_mutex)) break;
        for (volatile int i = 0; i < 200; i++) {}
        if (!lockTimed(&job_mutex)) { pthread_mutex_unlock(&m_mutex); break; }
        pthread_mutex_unlock(&job_mutex);
        pthread_mutex_unlock(&m_mutex);
    }
    return nullptr;
}

static void *jobsTask(void *)          // create_jobs_task: job mutex -> selectAsicDiff()
{
    while (!stop) {
        if (!lockTimed(&job_mutex)) break;
        for (volatile int i = 0; i < 200; i++) {}
        selectAsicDiff(1024);
        pthread_mutex_unlock(&job_mutex);
    }
    return nullptr;
}

static bool run(bool isBeta1, int ms)
{
    beta1 = isBeta1; stop = false; deadlock = false;
    pthread_t a, b;
    pthread_create(&a, nullptr, stratumTask, nullptr);
    pthread_create(&b, nullptr, jobsTask, nullptr);
    timespec t{ms / 1000, 1000000L * (ms % 1000)}; nanosleep(&t, nullptr);
    stop = true;
    pthread_join(a, nullptr); pthread_join(b, nullptr);
    pthread_mutex_unlock(&m_mutex); pthread_mutex_unlock(&job_mutex); // best effort after a timeout
    pthread_mutex_destroy(&m_mutex); pthread_mutex_destroy(&job_mutex);
    pthread_mutex_init(&m_mutex, nullptr); pthread_mutex_init(&job_mutex, nullptr);
    return deadlock;
}

int main()
{
    bool b1 = run(true, 1500);
    bool b11 = run(false, 1500);
    printf("beta1 lock order:   %s\n", b1 ? "DEADLOCK reproduced" : "no deadlock in this run");
    printf("beta1.1 lock order: %s\n", b11 ? "DEADLOCK (regression!)" : "no deadlock");
    return (!b11) ? 0 : 1;
}
