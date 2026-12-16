#ifndef PE_IMP_SCAN_MT_H
#define PE_IMP_SCAN_MT_H

/* Host-free, deterministic parallel work runner for disc scanning.
 *
 * Workers claim independent job indices [0 .. job_count - 1] via an atomic counter.
 * Safety contract:
 *   - `shared_ctx` must be read-only during worker execution (or partitioned strictly by job_index).
 *   - Each worker creates its own private context (e.g. its own PeImpDisc*) in `init_fn`
 *     and destroys it in `free_fn`.
 *   - All worker threads are joined before `pe_imp_parallel_for` returns, establishing a
 *     full happens-before barrier before the caller merges results on the main thread.
 */
typedef void *(*PeImpScanWorkerInitFn)(int worker_id, void *shared_ctx);
typedef void (*PeImpScanWorkFn)(int worker_id, int job_index, void *worker_ctx, void *shared_ctx);
typedef void (*PeImpScanWorkerFreeFn)(int worker_id, void *worker_ctx, void *shared_ctx);

/* Default worker count: min(CPU cores, 8), overridable via PE_IMP_SCAN_THREADS (1..16). */
int pe_imp_scan_default_threads(void);

/* Execute `job_count` independent jobs across up to `max_threads` threads (0 = default). */
void pe_imp_parallel_for(int job_count, int max_threads,
                         PeImpScanWorkerInitFn init_fn,
                         PeImpScanWorkFn work_fn,
                         PeImpScanWorkerFreeFn free_fn,
                         void *shared_ctx);

#endif
