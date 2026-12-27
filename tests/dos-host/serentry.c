/* Host probes for the native request slot dispatcher in rdcuapid.c. */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "rdcucpu.h"
#include "rdcutest.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"

static struct rdcu_apish *sh;
static u32 calls, cdreqs, direct;
static unsigned translations, dispatches;
static unsigned char payload[96];
volatile u32 rdcu_work_wake;

void *plat_rm(u32 segoff)
{
    (void)segoff;
    translations++;
    return payload;
}

unsigned short rdcu_api_call(struct rdcu_apireq *r, void *buf)
{
    /* Answer as the dispatcher does for an unknown number, so only the
       translation and dispatch counts reveal that the image was entered. */
    (void)buf;
    r->retlen = 0;
    dispatches++;
    return RDCU_E_BADFN;
}

#if RDCU_API_V09
unsigned short rdcu_api_call_at(struct rdcu_apireq *r, void *buf, const struct rdcu_api_memory *mem)
{
    (void)mem;
    return rdcu_api_call(r, buf);
}
#endif

#include "serentry.inc"

int main(void)
{
    struct rdcu_apish shell;
    struct rdcu_apireq request;
    unsigned char original[sizeof(payload)];
    unsigned i, worker, fn;

    memset(&shell, 0, sizeof(shell));
    memset(original, 0xA5, sizeof(original));
    sh = &shell;
    for (i = 0; i != 14; i++) {
        /* Test XFER (0083h, unnamed in the 0.8 profile) first so the altered
           dispatch reports its exact path. */
        fn = i == 0 ? 0x83 : i == 1 ? RDCU_SER_RESERVED_KICK : 0x82 + i;
        for (worker = 0; worker <= 1; worker++) {
            memset(&request, 0, sizeof(request));
            memcpy(payload, original, sizeof(payload));
            request.fn = (unsigned short)fn;
            request.status = 0xFFFF;
            request.buf = 0x32000020UL;
            request.buflen = sizeof(payload);
            request.retlen = 0xA5;
            shell.req.lin = (u32)&request;
            shell.req.state = RDCU_RQ_NEW;
            rdcu_work_wake = 0;
            rdcu_api_take(!worker);
            if (worker) {
                if (shell.req.state != RDCU_RQ_TAKEN || !rdcu_work_wake ||
                    translations || dispatches || request.status != 0xFFFF) {
                    puts("native image entry: worker request was not deferred");
                    return 1;
                }
                rdcu_api_serve();
            }
            if (request.status != RDCU_E_BADFN || request.retlen ||
                shell.req.state != RDCU_RQ_DONE || translations || dispatches ||
                memcmp(payload, original, sizeof(payload))) {
                printf("%04X %s: status=%u retlen=%lu state=%lu translations=%u dispatches=%u\n",
                       fn, worker ? "worker" : "direct", request.status, request.retlen,
                       (unsigned long)shell.req.state, translations, dispatches);
                return 1;
            }
        }
    }
#if RDCU_API_V09
    shell.stage_seg = 0xC800;
    shell.caller = 0xC8000000UL;
    request.fn = RDCU_FN_SER_PORTS;
    request.buf = 0xC8000020UL;
    request.buflen = 128;
    if (usb_address(&shell, 0xC8000UL, 0xC8020UL) != RDCU_API_ADDRESS_UMB ||
        usb_address(&shell, 0xC8020UL, 0xC80A0UL) != RDCU_API_ADDRESS_UMB ||
        usb_address(&shell, 0xC8021UL, 0xC80A1UL) != RDCU_API_ADDRESS_EXCLUDED) {
        puts("native image entry: staged PORTS extents");
        return 1;
    }
    request.buf = 0xC7FF0030UL;
    if (usb_address(&shell, 0xC8020UL, 0xC80A0UL) != RDCU_API_ADDRESS_EXCLUDED) {
        puts("native image entry: staged PORTS payload alias");
        return 1;
    }
    request.buf = 0xC8000020UL;
    shell.caller = 0xC7FF0010UL;
    if (usb_address(&shell, 0xC8000UL, 0xC8020UL) != RDCU_API_ADDRESS_EXCLUDED) {
        puts("native image entry: staged PORTS request alias");
        return 1;
    }
    {
        static const struct {
            const char *label;
            u32 addr, len, end;
            int rejected;
        } legacy[] = {
            { "walk without sideband", 0xC8000CA0UL, 96, 0xC9000UL, 1 },
            { "walk with sideband", 0xC8000CA0UL, 96, 0xC9400UL, 1 },
            { "INFO buffer in public staging", 0xC8000020UL, 108, 0xC9400UL, 1 },
            { "ends at staging", 0xC7FF0000UL, 16, 0xC9000UL, 0 },
            { "crosses into staging", 0xC7FF0000UL, 17, 0xC9000UL, 1 },
            { "ends at staging end", 0xC8FF0000UL, 16, 0xC9000UL, 1 },
            { "starts at staging end", 0xC8FF0010UL, 1, 0xC9000UL, 0 },
            { "starts at CODE", 0xC8FF0010UL, 1, 0xC97E0UL, 1 },
            { "ends at CODE end", 0xC97D0000UL, 16, 0xC97E0UL, 1 },
            { "starts at CODE end", 0xC97E0000UL, 1, 0xC97E0UL, 0 },
            { "starts at sideband", 0xC8FF0010UL, 1, 0xC9400UL, 1 },
            { "ends at sideband end", 0xC93F0000UL, 16, 0xC9400UL, 1 },
            { "starts at sideband end", 0xC9400000UL, 1, 0xC9400UL, 0 },
            { "HMA", 0xFFFF0020UL, 96, 0xC9400UL, 0 },
            { "large payload", 0xC8000000UL, 0xFFFFFFFFUL, 0xC9400UL, 1 }
        };

        for (i = 0; i < sizeof(legacy) / sizeof(legacy[0]); i++) {
            int reject = legacy[i].rejected;
            shell.shell_hi = legacy[i].end;
            request.fn = RDCU_FN_INFO;
            request.buf = legacy[i].addr;
            request.buflen = legacy[i].len;
            request.retlen = 0xA5;
            shell.req.state = RDCU_RQ_NEW;
            translations = dispatches = 0;
            rdcu_api_take(1);
            if (request.status != (reject ? RDCU_E_BADARG : RDCU_E_BADFN) ||
                request.retlen || translations != !reject || dispatches != !reject) {
                printf("native image entry: legacy payload %s\n", legacy[i].label);
                return 1;
            }
        }
    }
#endif
    puts("native image entry: 28 refusals");
    return 0;
}
