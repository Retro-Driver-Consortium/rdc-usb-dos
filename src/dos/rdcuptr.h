/* rdcuptr.h - C mirror of rdcuptr.inc.
 *
 * Private DOS pointer block (record 0049, sections 2, 3 and 5.3; D43 in section 8).
 * Block version starts at 1. Zero is the Standalone route and clears the ring.
 * Only winhid registers, so one slot suffices. USB and BIOS have held masks.
 * Relay serials are three little-endian bytes each. Deadlines are BIOS ticks.
 * The INIT cookie is one word as carried in DX (section 9.1). Diagnostics
 * use 32-bit counters. The caller address is segment:offset packed in a dword.
 * Each ring entry is one wire report. The call copy is separate from the ring.
 * Slot and call offsets are relative to their substructures.
 * On a reader change (section 3), the shell bumps route_generation and sets
 * held_only to the queued count. Pops and overfill evictions decrement the
 * old prefix while it is nonzero.
 */

#ifndef RDCUPTR_H
#define RDCUPTR_H

#include <stdint.h>

#define RDCU_PTR_RES_VERSION_1                 1
#define RDCU_PTR_ROUTE_STANDALONE              0
#define RDCU_PTR_ROUTE_COMBINED_SOFTWARE       1
#define RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED   2
#define RDCU_PTR_ROUTE_RELAY_LIVE              3
#define RDCU_PTR_ROUTE_WINDOWS_READER_OWNED    4
#define RDCU_PTR_ROUTE_RELEASED                5

#define RDCU_PTR_SLOT_ID                       0
#define RDCU_PTR_SLOT_LIVE                     1
#define RDCU_PTR_SLOT_TOKEN                    2
#define RDCU_PTR_SLOT_DEADLINE                 6
#define RDCU_PTR_SLOT_FLAGS                    10
#define RDCU_PTR_SLOT_NAME                     11
#define RDCU_PTR_SLOT_SIZE                     27

#define RDCU_PTR_CALL_REQUEST                  0
#define RDCU_PTR_CALL_CALLER                   32
#define RDCU_PTR_CALL_PAYLOAD                  36
#define RDCU_PTR_CALL_SIZE                     52

#define RDCU_PTR_RES_VERSION                   0
#define RDCU_PTR_RES_HEAD                      1
#define RDCU_PTR_RES_TAIL                      2
#define RDCU_PTR_RES_COUNT                     3
#define RDCU_PTR_RES_RING_OVERRUN              4
#define RDCU_PTR_RES_REPORTS                   5
#define RDCU_PTR_RES_SLOT                      69
#define RDCU_PTR_RES_TOKEN_COUNTER             96
#define RDCU_PTR_RES_TOKEN_EXHAUSTED           100
#define RDCU_PTR_RES_RETIRED_TOKEN             101
#define RDCU_PTR_RES_USB_HELD                  105
#define RDCU_PTR_RES_WINHID_HELD               106
#define RDCU_PTR_RES_BIOS_HELD                 107
#define RDCU_PTR_RES_ROUTE                     108
#define RDCU_PTR_RES_RELAY_SERIAL              109
#define RDCU_PTR_RES_LAST_CLAIMED              112
#define RDCU_PTR_RES_LAST_CLOSED               115
#define RDCU_PTR_RES_CLAIM_DEADLINE            118
#define RDCU_PTR_RES_RELAY_DEADLINE            122
#define RDCU_PTR_RES_AUX_COMMITTED             126
#define RDCU_PTR_RES_INIT_COOKIE               127
#define RDCU_PTR_RES_CALL                      129
#define RDCU_PTR_RES_REJECTED_SEQUENCE         181
#define RDCU_PTR_RES_OVERRUNS                  185
#define RDCU_PTR_RES_GAPS                      189
#define RDCU_PTR_RES_ROUTE_GENERATION          193
#define RDCU_PTR_RES_HELD_ONLY                 197
#define RDCU_PTR_RES_SIZE                      198

#pragma pack(push, 1)
struct rdcu_ptr_slot {
    uint8_t id;
    uint8_t live;
    uint32_t token;
    uint32_t deadline;
    uint8_t flags;
    uint8_t name[16];
};

struct rdcu_ptr_call {
    uint8_t request[32];
    uint32_t caller;
    uint8_t payload[16];
};

struct rdcu_ptr_res {
    uint8_t version;
    uint8_t head;
    uint8_t tail;
    uint8_t count;
    uint8_t ring_overrun;
    uint8_t reports[4][16];
    struct rdcu_ptr_slot slot;
    uint32_t token_counter;
    uint8_t token_exhausted;
    uint32_t retired_token;
    uint8_t usb_held;
    uint8_t winhid_held;
    uint8_t bios_held;
    uint8_t route;
    uint8_t relay_serial[3];
    uint8_t last_claimed[3];
    uint8_t last_closed[3];
    uint32_t claim_deadline;
    uint32_t relay_deadline;
    uint8_t aux_committed;
    uint16_t init_cookie;
    struct rdcu_ptr_call call;
    uint32_t rejected_sequence;
    uint32_t overruns;
    uint32_t gaps;
    uint32_t route_generation;
    uint8_t held_only;
};
#pragma pack(pop)

#endif
