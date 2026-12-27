# Calling the DOS generic USB interface

This foreground Open Watcom large-model example shows several reads queued at once. Read [the developer guide](developer-guide.md) first; [the reference](api.md#usb-transfers) describes each call.

1. Load `RDCUDOS.SYS` and get the public version and multiplex ID from
   the installation check.
2. Prepare a callback that uses that ID to make the multiplex call
   (INT 2Fh, AL=01h, ES:BX at the request) and a callback that waits
   for one BIOS tick. See `src/dostools/rdcucall.h` for the shared interface.
3. Choose the device ID, expected VID/PID and bulk or interrupt IN
   endpoint from the USB tree and descriptors.

4. Allocate the request block and every buffer in conventional memory
   below the BIOS conventional-memory size. A block or buffer in a UMB
   or the HMA returns AX=BADARG with the request block untouched.
5. Call the example in foreground context. To request reads larger than
   512 bytes, first enlarge the example's buffer and change the helper
   to pass `RDCU_USB_POLL_LARGE` in `arg2` for `RDCU_FN_USB_POLL`.

The control read and six queued data reads use the same conventional-memory
buffer. Only POLL copies read data into it. The example delivers short reads
and queues another read after each collection until all six have been
submitted. It collects tickets in submission order. CLOSE releases the
handle and discards any tickets left on error.

~~~c
#include <i86.h>
#include "rdcucall.h"

#define DEPTH 3
#define READS 6

struct demo {
    struct rdcu_apireq q;
    void *ctx;
    rc_intr intr;
    rc_wait wait;
    void (*show)(const unsigned char *data, unsigned count);
};

static unsigned long far_address(void *p)
{
    unsigned offset;
    if (!p) return 0;
    offset = FP_OFF(p);
    return (((unsigned long)FP_SEG(p) + (offset >> 4)) << 16) | (offset & 15);
}

static int request(struct demo *d, unsigned fn, unsigned long a0,
                   unsigned long a1, void *buf, unsigned len)
{
    return rc_call(&d->q, fn, a0, a1, 0, far_address(buf), len,
                   d->intr, d->wait, d->ctx);
}

static int receive(struct demo *d, unsigned long handle, unsigned long ticket,
                   unsigned char *buf, unsigned len)
{
    int rc;
    do {
        rc = request(d, RDCU_FN_USB_POLL, handle, ticket, buf, len);
        d->wait(d->ctx);
    } while (rc == RDCU_E_PENDING);
    if (!rc) d->show(buf, (unsigned)d->q.retlen);
    return rc;
}

int example(struct demo *d, unsigned version, unsigned id,
            unsigned vid, unsigned pid, unsigned ep)
{
    struct rdcu_usbident ident;
    struct rdcu_info info;
    unsigned char data[512];
    unsigned long handle, tickets[DEPTH];
    unsigned sent = 0, got = 0;
    int rc, closed;

    if (version < RDCU_API_VERSION_09) return RDCU_E_BADFN;
    rc = request(d, RDCU_FN_INFO, 0, 0, &info, sizeof(info));
    if (rc) return rc;
    if (info.version < RDCU_API_VERSION_09) return RDCU_E_BADFN;
    rc = request(d, RDCU_FN_USB_IDENT, id, 0, &ident, sizeof(ident));
    if (rc) return rc;
    if (ident.vid != vid || ident.pid != pid) return RDCU_E_NODEV;
    rc = request(d, RDCU_FN_USB_OPEN, id, ident.generation, 0, 0);
    if (rc) return rc;
    handle = d->q.retlen;

    /* GET_DESCRIPTOR(device), IN, 18 bytes, default timeout. */
    rc = request(d, RDCU_FN_USB_CONTROL, handle, 0x01000680UL, 0, 18);
    if (!rc) rc = receive(d, handle, d->q.retlen, data, 18);

    while (!rc && got < READS) {
        while (!rc && sent < READS && sent - got < DEPTH) {
            rc = request(d, RDCU_FN_USB_READQ, handle, ep, 0, sizeof(data));
            if (!rc) {
                tickets[sent % DEPTH] = d->q.retlen;
                sent++;
            }
        }
        if (!rc) {
            rc = receive(d, handle, tickets[got % DEPTH], data, sizeof(data));
            if (!rc) got++;
        }
    }
    closed = request(d, RDCU_FN_USB_CLOSE, handle, 0, 0, 0);
    return rc ? rc : closed;
}
~~~

The example uses up to 512 bytes per read, so POLL's foreground large-copy
flag can stay zero. A SMALL reply leaves the ticket available for another
poll with more space. A cancelled ticket has a terminal status of its own.
A stalled endpoint can be reset after its
tickets have been collected or after the device has been closed and opened
again. When the controller reports an I/O error for a queued read, the endpoint
stays halted as it does after a STALL, so collect the tickets before
calling RESETEP. A read refused at submission leaves the endpoint usable.
