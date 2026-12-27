/* Resident synchronous request, record 0010, sections 22.1 and 22.4. */
#include "rdcuvsvc.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#ifdef RDCU_TEST_TRANSFER
#include "rdcuvfig.h"
#endif

enum { REQUEST_PENDING, REQUEST_DONE, REQUEST_KEPT };

struct rdcu_sync_request {
    RDCU_XFER xfer;
    RDCU_PIPE *pipe;
    volatile int outcome;
    int caller_owns;
};

static void copy_bytes(void *to, const void *from, RDCU_SIZE length)
{
    RDCU_U8 *dst = to;
    const RDCU_U8 *src = from;
    RDCU_SIZE i;

    for (i = 0; i < length; ++i)
        dst[i] = src[i];
}

static void complete(RDCU_XFER *xfer)
{
    struct rdcu_sync_request *request = xfer->Context;

    if (request->outcome == REQUEST_PENDING)
        request->outcome = REQUEST_DONE;
}

void rdcu_sync_kept(RDCU_HOST *host, const RDCU_XFER *xfer)
{
    struct rdcu_sync_request *request = host->request;

    if (request && xfer == &request->xfer)
        request->outcome = REQUEST_KEPT;
}

/* A synchronous guard excludes any suspended completion callback. Keep
 * abandoned requests until a guarded reap sees the completed notification. */
void rdcu_sync_reap(RDCU_HOST *host)
{
    struct rdcu_sync_request *request = host->request;

    if (request && !request->caller_owns && request->outcome == REQUEST_DONE) {
        host->request = NULL;
        if (request->xfer.Buffer)
            RdcuSvcDmaFree(host, request->xfer.Buffer, request->xfer.Length);
        RdcuSvcMemFree(request);
    }
}

/* The stopped work stack holds the helper guard. A caller suspended
 * after the pump gave back its guard still owns the request. */
RDCU_STATUS rdcu_sync_cancel(RDCU_HOST *host)
{
    struct rdcu_sync_request *request = host->request;

    if (!request)
        return RDCU_OK;
    if (request->caller_owns || request->outcome == REQUEST_KEPT)
        return RDCU_E_REFUSED;
    if (request->outcome == REQUEST_PENDING)
        return RdcuXferCancel(request->pipe);
    rdcu_sync_reap(host);
    return RDCU_OK;
}

static int done(void *context)
{
    const struct rdcu_sync_request *request = context;

    return request->outcome != REQUEST_PENDING;
}

static void expire(void *context)
{
    struct rdcu_sync_request *request = context;

    /* The pump calls this with its guard still held. */
    if (request->outcome == REQUEST_PENDING)
        (void)RdcuXferCancelOne(request->pipe, &request->xfer);
}

RDCU_STATUS rdcu_sync_transfer(RDCU_HOST *host, RDCU_PIPE *pipe, void *caller,
                              RDCU_SIZE bytes, RDCU_U32 direction,
                              RDCU_U32 timeout_ms, RDCU_SIZE *actual)
{
    struct rdcu_sync_request *request;
    RDCU_STATUS status = RDCU_E_REFUSED;
    u32 flags;
    int result;

    if (!host || !pipe || (bytes && !caller) || !actual ||
        (direction != RDCU_DIR_OUT && direction != RDCU_DIR_IN) ||
        !host->client_bytes || bytes > host->client_bytes ||
        timeout_ms > host->client_timeout_ms ||
        !rdcu_poll_client_ready(host) ||
        rdcv_sync_begin() != RDCV_OK)
        return RDCU_E_REFUSED;

    *actual = 0;
    rdcu_sync_reap(host);
    if (host->request || host->dma_kept || !rdcu_poll_client_ready(host))
        goto end_guard;
    status = RDCU_E_NOMEM;
    request = RdcuSvcMemAlloc(sizeof(*request));
    if (!request)
        goto end_guard;
    {
        struct rdcu_sync_request initial = {0};
        *request = initial;
    }
    request->pipe = pipe;
    request->caller_owns = 1;
    request->xfer.Length = bytes;
    request->xfer.Direction = direction;
    request->xfer.Context = request;
    request->xfer.Complete = complete;
    if (bytes) {
        request->xfer.Buffer = RdcuSvcDmaAlloc(host, bytes, 4096, 0, &request->xfer.DevAddr);
        if (!request->xfer.Buffer) {
            RdcuSvcMemFree(request);
            goto end_guard;
        }
        if (direction == RDCU_DIR_OUT)
            copy_bytes(request->xfer.Buffer, caller, bytes);
    }
    host->request = request;
    status = RdcuXferSubmit(pipe, &request->xfer);
    if (status != RDCU_OK) {
        request->outcome = REQUEST_DONE;
        request->caller_owns = 0;
        rdcu_sync_reap(host);
        goto end_guard;
    }

    result = rdcv_pump_until(done, expire, request, rdcu_clock_span(timeout_ms));
    status = RDCU_E_CANCELLED;
    if (result == 1 && request->outcome == REQUEST_DONE && rdcu_poll_client_ready(host)) {
        RDCU_SIZE count = request->xfer.Actual;
        status = request->xfer.Status;
        if (count > bytes) {
            status = RDCU_E_IO;
        } else {
            if (direction == RDCU_DIR_IN && count)
                copy_bytes(caller, request->xfer.Buffer, count);
            *actual = count;
        }
    } else if (request->outcome == REQUEST_KEPT) {
        status = RDCU_E_KEPT;
    }
    /* Only this stack ever receives the caller's addresses. A stop that
     * interrupts this boundary must account for caller_owns until cleared. */
    flags = cpu_save_cli();
    request->caller_owns = 0;
    cpu_restore(flags);
    if (rdcu_poll_client_ready(host) && rdcv_sync_begin() == RDCV_OK) {
        rdcu_sync_reap(host);
        (void)rdcv_sync_end();
    }
    return status;

end_guard:
    (void)rdcv_sync_end();
    return status;
}
