#define SUMMA_WORKER_POOL_IMPLEMENTATION
#include <summa/worker_pool/worker_pool.h>

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static void* square_work(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_tls;
    int  x   = *(int*)userdata;
    int* out = malloc(sizeof(int));
    *out     = x * x;
    printf("worker %u: %d^2 = %d\n", worker_id, x, *out);
    return out;
}

int main(void) {
    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 4u;
    SummaWorkerPool* pool     = summa_worker_pool_create(&cfg);
    if (!pool)
        return 1;

    int                inputs[6]  = {2, 3, 5, 7, 11, 13};
    SummaWorkerFuture* futures[6] = {nullptr};
    for (int i = 0; i < 6; ++i) {
        futures[i] = summa_worker_pool_submit_future(pool, square_work, &inputs[i], SUMMA_WP_PRIO_NORMAL);
    }

    int sum = 0;
    for (int i = 0; i < 6; ++i) {
        int* res = summa_worker_future_get(futures[i]);
        if (res) {
            sum += *res;
            free(res);
        }
        summa_worker_future_destroy(futures[i]);
    }

    SummaWorkerPoolStats st = summa_worker_pool_stats(pool);
    printf(
        "sum=%d completed=%llu busy_us=%llu\n", sum, (unsigned long long)st.completed, (unsigned long long)st.busy_us);
    summa_worker_pool_destroy(pool);
    return 0;
}
