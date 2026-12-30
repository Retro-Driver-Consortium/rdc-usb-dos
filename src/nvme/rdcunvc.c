// building and sending NVME commands
// Copyright (c) 2026, Yeo Kheng Meng (Stor98)
/* rdcunvc.c - RDCUCORE.BIN: the NVMe command core's register access,
   doorbells, submission, completion walk, the admin command run and the
   commands that make the I/O queues and read Identify data (design record
   0052, sections 3, 7, 9 and 12).

   Arrived from rdc-nvmewin's src/nvmecmd.c and src/nvmecpl.c, commit
   0c68a6f3e21693f3febd2d0c21322ffcc4563567, by the range map
   scripts/arrival/nvme-ranges.json with the edits it lists: the register
   access through the host's services (ScsiPort's calls in rdc-nvmewin), the
   64-bit register write as two 32-bit writes with no 64-bit shift, the
   ScsiPort debug dumps left out, the completion queue's interrupt left off
   (question 1323 (a)), the completion walk of one queue with the command
   identifier of the one command in flight, and the walk's other command
   kinds (shutdown, asynchronous events, log pages, pass-through) left out.
   Written new here, in the places the map gives: the admin command run with
   its timeout and status decode, which rdc-nvmewin's NvmeAdminSync ties to its
   hot plug's stages, and the wrappers rdcunvs.c calls. The start, the
   namespaces, the transfers, the reset and the stop are written new in
   rdcunvs.c.

   The source files state, as their own notice: src/nvmecmd.c "Copyright (c)
   2026, Yeo Kheng Meng (Stor98)" (its head lines, above); src/nvmecpl.c none.
   rdc-nvmewin's LICENSE:

   BSD 3-Clause License

   Copyright (c) 2026, Atakan Gesmeli
   Copyright (c) 2026, Yeo Kheng Meng (Stor98)
   Windows 9x/NT4 port and changes (nvme9x/nvment): Copyright (c) SweetLow

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

   2. Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

   3. Neither the name of the copyright holder nor the names of its
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
   DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
   FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
   CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
   OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   rdc-nvmewin's README, its section "License": Copyright (c) 2025 Dominik Behr
   (nvme2k), 2026 ages2001 (NVMENT).

   The lines written new: Copyright (c) 2026 Retro Driver Consortium. Original
   author: Yeo Kheng Meng. */
#include "rdcunvh.h"

typedef UCHAR *PUCHAR;
/* every memset of the arrived lines writes zero; no C library is linked */
#define memset(p, v, n)     rdcunv_zero((p), (n))
#define memcpy(d, s, n)     rdcunv_copy((d), (s), (n))
/* one I/O queue pair (record 0052, section 8) */
#define NvmeIoQueue(d, i)   (&(d)->IoQueue)
/* between two looks at a completion queue: short, so that one command of a
   request completes within the call that made it where the controller is quick */
#define RDCUNV_POLL_US      20

static BOOLEAN NvmeAdminSync(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_COMMAND Cmd, IN ULONG TimeoutMs);
//
// NVMe Register Access Functions
//

ULONG NvmeReadReg32(IN PHW_DEVICE_EXTENSION DevExt, IN ULONG Offset)
{
    return DevExt->svc->rd32(DevExt->host, Offset);
}

VOID NvmeWriteReg32(IN PHW_DEVICE_EXTENSION DevExt, IN ULONG Offset, IN ULONG Value)
{
    if (!DevExt->Gone) DevExt->svc->wr32(DevExt->host, Offset, Value);
}

VOID NvmeWriteReg64(IN PHW_DEVICE_EXTENSION DevExt, IN ULONG Offset, IN ULONGLONG Value)
{
    NvmeWriteReg32(DevExt, Offset, (ULONG)Value);
    NvmeWriteReg32(DevExt, Offset + 4, ((ULONG *)&Value)[1]);
}

//
// NvmeRingDoorbell - Ring submission or completion queue doorbell
//
VOID NvmeRingDoorbell(IN PHW_DEVICE_EXTENSION DevExt, IN USHORT QueueId, IN BOOLEAN IsSubmission, IN USHORT Value)
{
    ULONG offset;

    offset = NVME_REG_DBS + (2 * QueueId * DevExt->DoorbellStride);
    if (!IsSubmission) {
        offset += DevExt->DoorbellStride;
    }

    NvmeWriteReg32(DevExt, offset, Value);
}

//
// NvmeSubmitCommand - Submit a command to a queue
//
static BOOLEAN NvmeSubmitCommand(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_QUEUE Queue, IN PNVME_COMMAND Cmd)
{
    PNVME_COMMAND sqEntry;
    USHORT nextTail;
    ULONG currentHead;

    // Check if queue is full - SubmissionQueueHead is protected by lock
    nextTail = (USHORT)((Queue->SubmissionQueueTail + 1) & Queue->QueueSizeMask);
    currentHead = (USHORT)(Queue->SubmissionQueueHead & Queue->QueueSizeMask);
    if (nextTail == currentHead) {
        // Queue full - release lock and return
        return FALSE;
    }

    // Get submission queue entry
    sqEntry = (PNVME_COMMAND)((PUCHAR)Queue->SubmissionQueue +
                              (Queue->SubmissionQueueTail * NVME_SQ_ENTRY_SIZE));

    // Copy command to queue
    memcpy(sqEntry, Cmd, sizeof(NVME_COMMAND));

    // Update tail
    Queue->SubmissionQueueTail = nextTail;

    // Ring doorbell
    NvmeRingDoorbell(DevExt, Queue->QueueId, TRUE, (USHORT)(Queue->SubmissionQueueTail));

    return TRUE;
}

// handling NVME completions
static BOOLEAN NvmeProcessAdminCompletion(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_QUEUE Queue)
{
    PNVME_COMPLETION cqEntry;
    BOOLEAN processed = FALSE;
    USHORT status;
    USHORT commandId;
    ULONG queueIndex;
    ULONG expectedPhase;

    if (Queue->CompletionQueue == NULL) {
        return FALSE;
    }

    while (TRUE) {
        // Calculate queue index from current head
        queueIndex = Queue->CompletionQueueHead & Queue->QueueSizeMask;

        // Calculate expected phase from counter (toggles every QueueSize completions)
        expectedPhase = (Queue->CompletionQueueHead >> Queue->QueueSizeBits) & 1;

        // Get completion queue entry
        cqEntry = (PNVME_COMPLETION)((PUCHAR)Queue->CompletionQueue +
                                     (queueIndex * NVME_CQ_ENTRY_SIZE));

        // Check phase bit
        if ((cqEntry->Status & 1u) != expectedPhase) {
            // No more completions
            break;
        }

        processed = TRUE;

        // Extract status (SC, SCT, DNR) and command ID
        status = (USHORT)((cqEntry->Status >> 1) & 0x7FFF);
        commandId = cqEntry->CID;

        // Update submission queue head from completion entry
        Queue->SubmissionQueueHead = cqEntry->SQHead;

        // Increment completion queue head
        Queue->CompletionQueueHead++;
        if (commandId == DevExt->SyncCid) {
            DevExt->SyncStatus = status;
            DevExt->SyncDw0 = cqEntry->DW0;
            DevExt->SyncDone = TRUE;
            continue;
        }

    }

    // Ring completion doorbell ONCE with the final head position after processing all completions
    // This acknowledges all processed completions and clears the interrupt
    if (processed) {
        NvmeRingDoorbell(DevExt, Queue->QueueId, FALSE, (USHORT)(Queue->CompletionQueueHead & Queue->QueueSizeMask));
    }

    return processed;
}

static int rdcunv_status(USHORT s)
{
    if (s == 0) return RDCUNV_OK;
    if (NVME_STATUS_SCT(s) == NVME_SCT_GENERIC && NVME_STATUS_SC(s) == NVME_SC_NS_WRITE_PROTECTED)
        return RDCUNV_E_WPROT;
    return RDCUNV_E_IO;
}

/* One command on queue q, completed or given up within timeout_ms. A command
   given up leaves Busy set: its identifier and its entry may still be in use
   by the controller, so only a reset (rdcunv_reset_queues) lets another in. */
static int admin_halted(struct rdcunv_ctl *c, PNVME_QUEUE q)
{
    return q == &c->AdminQueue && c->svc->halt != NULL && c->svc->halt(c->host);
}

int rdcunv_cmd(struct rdcunv_ctl *c, PNVME_QUEUE q, PNVME_COMMAND cmd, u32 timeout_ms)
{
    u32 t0, csts;

    if (c->Gone) return RDCUNV_E_GONE;
    if (c->Busy) return RDCUNV_E_IO;
    /* a window that reads all ones has gone: no doorbell is written to it */
    if (NvmeReadReg32(c, NVME_REG_CSTS) == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return RDCUNV_E_GONE;
    }
    /* the admin commands are a start's and a reset's alone: none is given once
       the host's stop is asked (the stop's flushes are the I/O queue's) */
    if (admin_halted(c, q)) return RDCUNV_E_HALT;
    /* nor any past the bound over it: its wait would be over before it began */
    if (c->HasDeadline && (s32)(c->svc->ms(c->host) - c->DeadlineMs) >= 0) return RDCUNV_E_TIMEOUT;
    c->NextCid = (u16)(c->NextCid + 1);
    if (c->NextCid == 0) c->NextCid = 1;
    cmd->CDW0.Fields.CommandId = c->NextCid;
    c->SyncCid = c->NextCid;
    c->SyncDone = 0;
    c->SyncStatus = 0;
    c->SyncDw0 = 0;
    if (!NvmeSubmitCommand(c, q, cmd)) return RDCUNV_E_IO;
    c->Busy = 1;
    t0 = c->svc->ms(c->host);
    for (;;) {
        NvmeProcessAdminCompletion(c, q);
        /* completed: its own status is the answer, whatever becomes of the
           controller after it (the next command finds that) */
        if (c->SyncDone) break;
        /* nor is one waited for past it (its doorbell may be the host's to
           withhold): the stop's disable ends it */
        if (admin_halted(c, q)) return RDCUNV_E_HALT;
        csts = NvmeReadReg32(c, NVME_REG_CSTS);
        if (csts == 0xFFFFFFFFUL) {
            c->Gone = 1;
            return RDCUNV_E_GONE;
        }
        if (csts & NVME_CSTS_CFS) return RDCUNV_E_FATAL;
        /* looked at after the completion queue: a call parked past the
           deadline still finds a command that completed meanwhile */
        if (c->svc->ms(c->host) - t0 >= timeout_ms) return RDCUNV_E_TIMEOUT;
        /* a stop's or a start's bound ends its command too (record 0052, sections 9 and 11) */
        if (c->HasDeadline && (s32)(c->svc->ms(c->host) - c->DeadlineMs) >= 0) return RDCUNV_E_TIMEOUT;
        c->svc->stall(c->host, RDCUNV_POLL_US);
    }
    c->Busy = 0;
    return rdcunv_status(c->SyncStatus);
}

void rdcunv_deadline(struct rdcunv_ctl *c, u32 ms_from_now)
{
    c->HasDeadline = (u8)(ms_from_now != 0);
    c->DeadlineMs = c->svc->ms(c->host) + ms_from_now;
}

static BOOLEAN NvmeAdminSync(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_COMMAND Cmd, IN ULONG TimeoutMs)
{
    DevExt->LastRc = rdcunv_cmd(DevExt, &DevExt->AdminQueue, Cmd, TimeoutMs);
    return (BOOLEAN)(DevExt->LastRc == RDCUNV_OK);
}
//
// NvmeResetIoQueues - software state of the I/O queues as after a controller
// reset (doorbells 0, phase 1); Clear also zeroes the queue memory, so that
// stale phase bits from an earlier run cannot look new
//
VOID NvmeResetIoQueues(IN PHW_DEVICE_EXTENSION DevExt, IN BOOLEAN Clear)
{
    ULONG i;

    for (i = 0; i < DevExt->IoQueuesAllocated; i++) {
        PNVME_QUEUE q = NvmeIoQueue(DevExt, i);
        q->SubmissionQueueHead = 0;
        q->SubmissionQueueTail = 0;
        q->CompletionQueueHead = q->QueueSize;
        q->CompletionQueueTail = 0;
        q->Outstanding = 0;
        if (Clear && q->SubmissionQueue != NULL && q->CompletionQueue != NULL) {
            memset(q->SubmissionQueue, 0, q->QueueSize * NVME_SQ_ENTRY_SIZE);
            memset(q->CompletionQueue, 0, q->QueueSize * NVME_CQ_ENTRY_SIZE);
        }
    }
}

static BOOLEAN NvmeCreateIoCQ(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_QUEUE Queue)
{
    NVME_COMMAND cmd;

    memset(&cmd, 0, sizeof(NVME_COMMAND));

    cmd.CDW0.Fields.Opcode = NVME_ADMIN_CREATE_CQ;
    cmd.CDW0.Fields.Flags = 0;
    cmd.CDW10 = ((ULONG)(Queue->QueueSize - 1) << 16) | Queue->QueueId;
    // CDW11: PC=1 (bit 0), IEN=0 (bit 1): polled, no interrupt (IV=0)
    cmd.CDW11 = NVME_QUEUE_PHYS_CONTIG;
    cmd.PRP1 = Queue->CompletionQueuePhys.QuadPart;

    return NvmeAdminSync(DevExt, &cmd, NVMEWIN_ADMIN_TIMEOUT_MS);
}

static BOOLEAN NvmeCreateIoSQ(IN PHW_DEVICE_EXTENSION DevExt, IN PNVME_QUEUE Queue)
{
    NVME_COMMAND cmd;

    memset(&cmd, 0, sizeof(NVME_COMMAND));

    cmd.CDW0.Fields.Opcode = NVME_ADMIN_CREATE_SQ;
    cmd.CDW0.Fields.Flags = 0;
    cmd.CDW10 = ((ULONG)(Queue->QueueSize - 1) << 16) | Queue->QueueId;
    cmd.CDW11 = NVME_QUEUE_PHYS_CONTIG | ((ULONG)Queue->QueueId << 16);  // CQID
    cmd.PRP1 = Queue->SubmissionQueuePhys.QuadPart;

    return NvmeAdminSync(DevExt, &cmd, NVMEWIN_ADMIN_TIMEOUT_MS);
}

//
// NvmeIdentifySync - Identify (CNS, NSID) into the utility buffer
//
static BOOLEAN NvmeIdentifyInto(IN PHW_DEVICE_EXTENSION DevExt, IN ULONG NamespaceId, IN ULONG CNS,
                                IN PVOID Buffer, IN PHYSICAL_ADDRESS BufferPhys, IN ULONG TimeoutMs)
{
    NVME_COMMAND cmd;

    memset(Buffer, 0, NVME_PAGE_SIZE);
    memset(&cmd, 0, sizeof(NVME_COMMAND));
    cmd.CDW0.Fields.Opcode = NVME_ADMIN_IDENTIFY;
    cmd.NSID = NamespaceId;
    cmd.PRP1 = BufferPhys.QuadPart;
    cmd.PRP2 = 0;  // Single page transfer, no PRP2 needed
    cmd.CDW10 = CNS;

    return NvmeAdminSync(DevExt, &cmd, TimeoutMs);
}

static BOOLEAN NvmeHasBytes(IN const UCHAR *Bytes, IN ULONG Length)
{
    ULONG i;
    for (i = 0; i < Length; i++) {
        if (Bytes[i] != 0) {
            return TRUE;
        }
    }
    return FALSE;
}

int rdcunv_identify(struct rdcunv_ctl *c, u32 nsid, u32 cns)
{
    PHYSICAL_ADDRESS pa;

    /* the call's budget looked at before the page is cleared, and so between
       two of them, however fast they complete */
    c->svc->stall(c->host, 1);
    pa.QuadPart = c->mem.id_pa;
    NvmeIdentifyInto(c, nsid, cns, c->mem.id, pa, NVMEWIN_ADMIN_TIMEOUT_MS);
    return c->LastRc;
}

/* the I/O queue pair, completion queue first (NVMe base specification,
   section 7.6.1) */
int rdcunv_create_io(struct rdcunv_ctl *c)
{
    if (!NvmeCreateIoCQ(c, &c->IoQueue)) return c->LastRc;
    if (!NvmeCreateIoSQ(c, &c->IoQueue)) return c->LastRc;
    return RDCUNV_OK;
}

/* both queue pairs as after a controller reset, their pages zeroed so that a
   stale phase bit cannot look new (record 0052, section 8) */
void rdcunv_reset_queues(struct rdcunv_ctl *c)
{
    PNVME_QUEUE a = &c->AdminQueue;

    a->SubmissionQueueHead = 0;
    a->SubmissionQueueTail = 0;
    a->CompletionQueueHead = a->QueueSize;
    a->CompletionQueueTail = 0;
    a->Outstanding = 0;
    memset(a->SubmissionQueue, 0, NVME_PAGE_SIZE);
    memset(a->CompletionQueue, 0, NVME_PAGE_SIZE);
    NvmeResetIoQueues(c, TRUE);
    c->Busy = 0;
    c->SyncDone = 0;
}

int rdcunv_has_bytes(const u8 *p, u32 n)
{
    return NvmeHasBytes(p, n);
}

void rdcunv_zero(void *p, u32 n)
{
    u8 *b = (u8 *)p;

    /* four bytes at a time: a queue's page within a call's budget */
    for (; n >= 4; n -= 4, b += 4) *(u32 *)b = 0;
    while (n--) *b++ = 0;
}

void rdcunv_copy(void *d, const void *s, u32 n)
{
    u8 *a = (u8 *)d;
    const u8 *b = (const u8 *)s;

    for (; n >= 4; n -= 4, a += 4, b += 4) *(u32 *)a = *(const u32 *)b;
    while (n--) *a++ = *b++;
}

/* CRC-32 (IEEE 802.3, as the image's crc32), bit by bit: the core calls no
   function of its host's for it, so that its host test needs none */
u32 rdcunv_crc32(u32 crc, const void *p, u32 n)
{
    const u8 *b = (const u8 *)p;
    u32 i, k;

    crc = ~crc;
    for (i = 0; i < n; i++) {
        crc ^= b[i];
        for (k = 0; k < 8; k++) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320UL : crc >> 1;
    }
    return ~crc;
}
