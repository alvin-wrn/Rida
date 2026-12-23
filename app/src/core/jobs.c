#include "core/jobs.h"

#include "kit/base.h"
#include "platform/window.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <objbase.h>

typedef struct Job Job;
struct Job {
    JobFn work, done;
    void *arg;
    Job *next;
};

typedef struct Queue { Job *head, *tail; } Queue;

static CRITICAL_SECTION lock;
static CONDITION_VARIABLE wake;
static Queue queues[JOB_LEVELS], posted;
static HANDLE threads[64];
static int nthreads, quitting, later_running, later_max;

static void put(Queue *q, Job *j) {
    j->next = NULL;
    if (q->tail) q->tail->next = j;
    else q->head = j;
    q->tail = j;
}

static Job *take(Queue *q) {
    Job *j = q->head;
    if (j && !(q->head = j->next)) q->tail = NULL;
    return j;
}

static DWORD WINAPI worker(void *arg) {
    (void)arg;
    /* below normal: painting and input always win */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    EnterCriticalSection(&lock);
    for (;;) {
        Job *j = NULL;
        int level = 0;
        for (; level < JOB_LEVELS && !j; level++) {
            if (level == JOB_LATER && later_running >= later_max) break;
            j = take(&queues[level]);
            if (j) break;
        }
        if (quitting) break;
        if (!j) {
            SleepConditionVariableCS(&wake, &lock, INFINITE);
            continue;
        }
        if (level == JOB_LATER) later_running++;
        LeaveCriticalSection(&lock);
        j->work(j->arg);
        if (j->done) ui_post(j->done, j->arg);
        k_free(j);
        EnterCriticalSection(&lock);
        if (level == JOB_LATER) {
            later_running--;
            WakeConditionVariable(&wake);
        }
    }
    LeaveCriticalSection(&lock);
    CoUninitialize();
    return 0;
}

void jobs_init(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    InitializeCriticalSection(&lock);
    InitializeConditionVariable(&wake);
    /* one core is left for the UI; never fewer than three workers, so that a
     * slow disk cannot hold everything up even on a small machine */
    nthreads = K_CLAMP((int)si.dwNumberOfProcessors - 1, 3, 16);
    later_max = K_MAX(nthreads / 2, 1);
    for (int i = 0; i < nthreads; i++) threads[i] = CreateThread(NULL, 4 * 1024 * 1024, worker, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
}

int jobs_workers(void) { return nthreads; }

void jobs_shutdown(void) {
    EnterCriticalSection(&lock);
    quitting = 1;
    LeaveCriticalSection(&lock);
    WakeAllConditionVariable(&wake);
    WaitForMultipleObjects((DWORD)nthreads, threads, TRUE, 3000);
}

void job_run(JobLevel level, JobFn work, JobFn done, void *arg) {
    Job *j = k_alloc(sizeof(*j));
    j->work = work;
    j->done = done;
    j->arg = arg;
    EnterCriticalSection(&lock);
    put(&queues[level], j);
    LeaveCriticalSection(&lock);
    WakeConditionVariable(&wake);
}

void ui_post(JobFn fn, void *arg) {
    Job *j = k_alloc(sizeof(*j));
    j->work = fn;
    j->arg = arg;
    EnterCriticalSection(&lock);
    int first = !posted.head;
    put(&posted, j);
    LeaveCriticalSection(&lock);
    if (first) window_wake();
}

void ui_run_posted(void) {
    for (;;) {
        EnterCriticalSection(&lock);
        Job *j = take(&posted);
        LeaveCriticalSection(&lock);
        if (!j) return;
        j->work(j->arg);
        k_free(j);
    }
}
