/* Host-free parallel-for runner for disc scanning (pe_imp_scan_mt.h). */
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>
#endif

#include "pe_imp_scan_mt.h"

enum { PE_IMP_SCAN_MAX_THREADS = 16, PE_IMP_SCAN_DEFAULT_CAP = 8 };

int pe_imp_scan_default_threads(void) {
    const char *env = getenv("PE_IMP_SCAN_THREADS");
    if (env && *env) {
        int n = atoi(env);
        if (n < 1) n = 1;
        if (n > PE_IMP_SCAN_MAX_THREADS) n = PE_IMP_SCAN_MAX_THREADS;
        return n;
    }
    int cpus = 1;
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors > 0) cpus = (int)si.dwNumberOfProcessors;
#elif defined(_SC_NPROCESSORS_ONLN)
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n > 0) cpus = (int)n;
#endif
    if (cpus < 1) cpus = 1;
    if (cpus > PE_IMP_SCAN_DEFAULT_CAP) cpus = PE_IMP_SCAN_DEFAULT_CAP;
    return cpus;
}

typedef struct {
    int job_count;
    PeImpScanWorkerInitFn init_fn;
    PeImpScanWorkFn work_fn;
    PeImpScanWorkerFreeFn free_fn;
    void *shared_ctx;
#ifdef _WIN32
    volatile LONG next_job;
#else
    atomic_int next_job;
#endif
} ParallelState;

typedef struct {
    ParallelState *state;
    int worker_id;
} WorkerArg;

static int claim_job(ParallelState *st) {
#ifdef _WIN32
    LONG idx = InterlockedExchangeAdd(&st->next_job, 1);
    return (int)idx;
#else
    return atomic_fetch_add_explicit(&st->next_job, 1, memory_order_relaxed);
#endif
}

static void run_worker(ParallelState *st, int worker_id) {
    void *wctx = st->init_fn ? st->init_fn(worker_id, st->shared_ctx) : NULL;
    for (;;) {
        int job = claim_job(st);
        if (job >= st->job_count) break;
        st->work_fn(worker_id, job, wctx, st->shared_ctx);
    }
    if (st->free_fn) st->free_fn(worker_id, wctx, st->shared_ctx);
}

#ifdef _WIN32
static DWORD WINAPI win_thread_entry(LPVOID param) {
    WorkerArg *arg = (WorkerArg *)param;
    run_worker(arg->state, arg->worker_id);
    return 0;
}
#else
static void *posix_thread_entry(void *param) {
    WorkerArg *arg = (WorkerArg *)param;
    run_worker(arg->state, arg->worker_id);
    return NULL;
}
#endif

void pe_imp_parallel_for(int job_count, int max_threads,
                         PeImpScanWorkerInitFn init_fn,
                         PeImpScanWorkFn work_fn,
                         PeImpScanWorkerFreeFn free_fn,
                         void *shared_ctx) {
    if (job_count <= 0 || !work_fn) return;
    int nthreads = max_threads > 0 ? max_threads : pe_imp_scan_default_threads();
    if (nthreads > PE_IMP_SCAN_MAX_THREADS) nthreads = PE_IMP_SCAN_MAX_THREADS;
    if (nthreads > job_count) nthreads = job_count;

    if (job_count < 4 || nthreads <= 1) {
        void *wctx = init_fn ? init_fn(0, shared_ctx) : NULL;
        for (int j = 0; j < job_count; j++) work_fn(0, j, wctx, shared_ctx);
        if (free_fn) free_fn(0, wctx, shared_ctx);
        return;
    }

    ParallelState st;
    memset(&st, 0, sizeof st);
    st.job_count = job_count;
    st.init_fn = init_fn;
    st.work_fn = work_fn;
    st.free_fn = free_fn;
    st.shared_ctx = shared_ctx;
#ifdef _WIN32
    st.next_job = 0;
    HANDLE handles[PE_IMP_SCAN_MAX_THREADS];
    WorkerArg args[PE_IMP_SCAN_MAX_THREADS];
    int spawned = 0;
    for (int t = 1; t < nthreads; t++) {
        args[t].state = &st;
        args[t].worker_id = t;
        HANDLE h = CreateThread(NULL, 0, win_thread_entry, &args[t], 0, NULL);
        if (h) handles[spawned++] = h;
    }
    run_worker(&st, 0);
    if (spawned > 0) {
        WaitForMultipleObjects((DWORD)spawned, handles, TRUE, INFINITE);
        for (int i = 0; i < spawned; i++) CloseHandle(handles[i]);
    }
#else
    atomic_init(&st.next_job, 0);
    pthread_t threads[PE_IMP_SCAN_MAX_THREADS];
    WorkerArg args[PE_IMP_SCAN_MAX_THREADS];
    int spawned = 0;
    for (int t = 1; t < nthreads; t++) {
        args[t].state = &st;
        args[t].worker_id = t;
        if (pthread_create(&threads[spawned], NULL, posix_thread_entry, &args[t]) == 0)
            spawned++;
    }
    run_worker(&st, 0);
    for (int i = 0; i < spawned; i++) pthread_join(threads[i], NULL);
#endif
}
