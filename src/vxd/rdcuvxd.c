/* Shared VxD initialization gate. Design record 0010, sections 19.6 and 19.8. */

#include <stddef.h>
#include "rdcuho.h"
typedef char rdho_offer_size_must_match_layout[(sizeof(RDHO_BLOCK) == RDHO_SIZE &&
                                                sizeof(RDHO_TABLES) == RDHO_TABLES_SIZE) ? 1 : -1];
#include "rdcuholoc.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcuvmou.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuvinp.h"
#include "rdcuvdsk.h"
#ifdef RDCU_TEST_HOLD
#include "rdcuvexe.h"
#include "rdcuvprb.h"
unsigned char rdcu_test_hold;
#endif
#endif

typedef char rdcu_mouse_block_size[(sizeof(RDCU_MOUSE_BLOCK) == RDHO_MOUSE_SIZE) ? 1 : -1];

#if RDCU_VMM_TARGET != 0x0300 && RDCU_VMM_TARGET != 0x030A
#error Set RDCU_VMM_TARGET to 0300h or 030Ah.
#endif

enum {
    SYS_CRITICAL_INIT = 0x00,
    DEVICE_INIT = 0x01,
    INIT_COMPLETE = 0x02,
    SYS_VM_TERMINATE = 0x04,
    SYSTEM_EXIT = 0x05,
    VM_NOT_EXECUTEABLE = 0x0B
};

enum { RDCU_OFF, RDCU_PREPARED };
enum { WAIT_CRITICAL = 1, WAIT_DEVICE, DEVICE_SEEN };

/* VMM can leave the previous session's BSS behind. Keep the sequence
 * marker in file-backed data. The entry clears the linked BSS first.
 */
static unsigned int init_stage = WAIT_CRITICAL;
static volatile unsigned int ownership;
static RDCU_U32 startup_reference;
static RDCU_MOUSE_OFFER mouse_offer;
#if RDCU_VMM_TARGET == 0x0300
#define OFFER_TARGET RDHO_WIN30
#else
#define OFFER_TARGET RDHO_WIN31
#endif

const RDCU_U8 rdcu_vxd_package[RDHO_PACKAGE_SIZE] = { RDCU_PACKAGE_BYTES };
/* For the resident stub of the 3.0 image, which declines an offer before this code is in
 * place: scripts/mkstub.py finds it by the mark, builds the offset into the stub and points
 * the stub at the package above. The image holds the package once, as the release checks ask. */
const struct {
    char mark[8];
    RDCU_U32 offer;
    const RDCU_U8 *package;
} rdcu_vxd_identity = { { 'R', 'D', 'C', 'U', 'S', 'T', 'U', 'B' }, RDCU_LOC_OFFER, rdcu_vxd_package };

extern unsigned int __cdecl rdcu_vmm_version(void);
extern RDCU_UPTR __cdecl rdcu_vmm_dos_base(void);
extern void rdcu_exec_init(void);
#ifdef RDCU_POLL_CLASSES
extern RDCU_U32 __cdecl vmm_map_phys(RDCU_U32 phys, RDCU_U32 len);
extern int rdcu_transfer_prepare(const volatile RDHO_BLOCK *block);
#ifdef RDCU_TEST_HOLD
/* Hold 4: the image declines, as after a preparation it could not make. */
#define rdcu_transfer_prepare(block) (rdcu_test_hold == 4 ? (rdcv_log("RDCU TEST HOLD 4\n"), 0) : \
                                      (rdcu_transfer_prepare)(block))
#endif
extern void rdcu_transfer_drop(void);
extern void rdcu_run_open(void);
extern void rdcu_poll_exit(void);
extern void rdcu_stop_fatal(void);
#endif
extern void rdcv_log(const char *line);

#ifdef RDCU_VXD_TRACE
extern void __cdecl rdcu_vxd_trace(unsigned int marker);
#define TRACE(marker) rdcu_vxd_trace(marker)
#else
#define TRACE(marker) ((void)0)
#endif

static int version_matches(unsigned int version)
{
#if RDCU_VMM_TARGET == 0x0300
    return version == 0x0300;
#else
    return version == 0x030A || version == 0x030B;
#endif
}

static int all_zero(const volatile void *data, unsigned int size)
{
    const volatile RDCU_U8 *bytes = data;

    while (size--)
        if (*bytes++)
            return 0;
    return 1;
}

static volatile RDHO_BLOCK *dos_alias(RDCU_UPTR base, RDCU_U32 linear)
{
    if (base > ~(RDCU_UPTR)0 - linear - (RDHO_SIZE - 1))
        return 0;
    return (volatile RDHO_BLOCK *)(base + linear);
}

static int resident_contains(RDCU_U32 base, RDCU_U32 bytes,
                             RDCU_U32 linear, RDCU_U32 length)
{
    return length <= bytes && linear >= base && linear - base <= bytes - length;
}

static int valid_resident_extent(const volatile RDHO_BLOCK *block,
                                 RDCU_U32 reference, RDCU_U32 linear)
{
    RDCU_U32 base = (RDCU_U32)block->resident_segment << 4;
    RDCU_U32 bytes = block->resident_bytes;
    const volatile RDHO_FAR *mouse = &block->header.mouse;

    if (block->resident_segment != reference >> 16 ||
        base < RDHO_LOW || base >= RDHO_HIGH || bytes > RDHO_HIGH - base)
        return 0;
    return resident_contains(base, bytes, linear, block->header.size) &&
           resident_contains(base, bytes, ((RDCU_U32)mouse->segment << 4) +
                             mouse->offset, RDHO_MOUSE_SIZE);
}

/* Linear spans of the shell's own data. The package constants of rdcuholoc.h
 * supply them (record 0010, section 21.6).
 */
typedef struct {
    RDCU_U32 linear, bytes;
} RDCU_VM_SPAN;

static int span_disjoint(RDCU_VM_SPAN a, RDCU_VM_SPAN b)
{
    return a.linear + a.bytes <= b.linear || b.linear + b.bytes <= a.linear;
}

static RDCU_U32 sis_read(const volatile RDCU_U8 *p, unsigned int bytes)
{
    RDCU_U32 value = 0;

    while (bytes)
        value = (value << 8) | p[--bytes];
    return value;
}

static RDCU_U32 sis_linear(RDCU_U32 farptr)
{
    return ((farptr >> 16) << 4) + (farptr & 0xFFFFUL);
}

/* The startup declaration the shell published (Windows 3.1 DDK INT2FAPI.INC,
 * Win386_Startup_Info_Struc): the reference names the offer at the package's
 * offset in the resident segment, and the structure is at the package's too.
 * Its path pointer proves it is the one the shell returned in ES:BX. It names
 * no instance data. The mouse block must keep clear of it.
 */
int rdcu_vm_valid_startup(const volatile RDCU_U8 *memory,
                          const volatile RDHO_BLOCK *block, RDCU_U32 reference)
{
    enum { SIS_BYTES = 18, SIS_FILE = 6, SIS_REF = 10, SIS_LIST = 14, PATH_BYTES = 96 };
    RDCU_U32 segment = reference & 0xFFFF0000UL;
    RDCU_U32 origin = (reference >> 16) << 4;
    RDCU_VM_SPAN own, path, mouse;
    const volatile RDCU_U8 *entry = memory + origin + RDCU_LOC_SIS;

    if ((reference & 0xFFFFUL) != RDCU_LOC_OFFER)
        return 0;
    own.linear = origin + RDCU_LOC_ACTIVE;      /* the shared words, then the structure */
    own.bytes = RDCU_LOC_SIS + SIS_BYTES - RDCU_LOC_ACTIVE;
    path.linear = origin + RDCU_LOC_PATH;
    path.bytes = PATH_BYTES;
    mouse.linear = sis_linear((RDCU_U32)block->header.mouse.segment << 16 | block->header.mouse.offset);
    mouse.bytes = RDHO_MOUSE_SIZE;
    return resident_contains(origin, block->resident_bytes, own.linear, own.bytes) &&
           resident_contains(origin, block->resident_bytes, path.linear, path.bytes) &&
           span_disjoint(mouse, own) && span_disjoint(mouse, path) &&
           sis_read(entry, 2) == 3 && sis_read(entry + SIS_REF, 4) == reference &&
           sis_read(entry + SIS_FILE, 4) == (segment | RDCU_LOC_PATH) &&
           sis_read(entry + SIS_LIST, 4) == 0;
}

#ifdef RDCU_POLL_CLASSES
/* The offer's rows, copied from the DOS core's memory at Device_Init. */
RDHO_TABLES rdcu_offered;
RDHO_STOP *rdcu_stop_tables;          /* the devices stopped, in DOS's tables (record 0010, section 24.4) */
RDHO_NVME *rdcu_nvme_rows;            /* the NVMe rows there, where a drive not safe is marked */
RDHO_LOST *rdcu_lost_told;            /* DOS's marks, where what disks may lack is told back (record 0002, 4.55) */

static int pci_eligible(unsigned int disposition)
{
    return disposition == RDHO_RELEASED || disposition == RDHO_CANDIDATE;
}

static int valid_pci(const volatile RDHO_BLOCK *block)
{
    unsigned int i, j, count = block->header.pci_count;
    unsigned int mechanism = block->header.pci_mechanism;
    unsigned int last_bus = block->header.last_bus, eligible = 0;

    if (count > RDHO_PCI_MAX || mechanism > 1 ||
        (!mechanism && (count || last_bus)))
        return 0;
    for (i = 0; i < count; i++) {
        const RDHO_PCI *row = &rdcu_offered.pci[i];
        unsigned int bdf = row->bdf, type = row->type;
        RDCU_U32 class_code = ((RDCU_U32)row->class_code << 16) |
                             ((RDCU_U32)row->subclass << 8) | row->interface_code;

        if ((bdf >> 8) > last_bus || type > RDHO_PCI_TYPE_MAX ||
            class_code != RDHO_PCI_CLASS(type) ||
            row->disposition > RDHO_CANDIDATE ||
            /* [0]: why DOS left it; [1]: the hot plug's mark */
            row->reserved[1] > RDHO_ROW_PLUGGED ||
            !all_zero(row->reserved + 2, sizeof(row->reserved) - 2) ||
            /* a line stage 4 can admit, and only under /IRQ (record 0010, section 22.4) */
            row->irq_owner > RDHO_IRQ_EXCLUSIVE ||
            (row->irq_owner ? !rdho_irq_line_valid(row->irq_line) ||
                              !(rdcu_offered.settings.ownership & RDHO_SW_IRQ) : row->irq_line != 0))
            return 0;
        if ((pci_eligible(row->disposition) || row->disposition == RDHO_LEFT_OFF) &&
            ((rdcu_offered.settings.opts & (RDHO_OPT_NOUHCI >> type)) ||
             (row->disposition == RDHO_CANDIDATE &&
              !(rdcu_offered.settings.ownership & RDHO_SW_WIN))))
            return 0;
        for (j = 0; j < i; j++)
            if (rdcu_offered.pci[j].bdf == bdf)
                return 0;
        if (pci_eligible(row->disposition))
            eligible |= 1U << i;
    }
    /* DOS takes back by this mask (rdcuwin.inc, rdcu_ho_terminal_exit). */
    if (eligible != block->eligible)
        return 0;
    return all_zero(rdcu_offered.pci + count, (RDHO_PCI_MAX - count) * sizeof(RDHO_PCI));
}

static int valid_settings(const volatile RDHO_BLOCK *block)
{
    const RDHO_SETTINGS *settings = &rdcu_offered.settings;
    unsigned int count = settings->count, i;

    if (settings->version != RDCU_SET_TABLE_VERSION ||
        count != RDCU_SET_COUNT || count > RDHO_SETTING_MAX ||
        (settings->ownership & ~((RDCU_U32)RDHO_SW_OFFER)) ||
        (settings->bridge && (settings->bridge < 0x500UL || settings->bridge > 0x10FFF0UL - 2304UL)) ||
        (settings->uas_flags & ~RDHO_UAS_OFF) ||
        !all_zero(settings->reserved, sizeof(settings->reserved)))
        return 0;

    for (i = 0; i < RDHO_SETTING_MAX; i++) {
        RDCU_U32 id, state, value;

        if (i == count)
            return all_zero(settings->entries + i, (RDHO_SETTING_MAX - i) * sizeof(RDHO_SETTING));

        id = settings->entries[i].id;
        state = settings->entries[i].state;
        value = settings->entries[i].value;
        if (id != i || state != rdho_setting_state(id, settings->opts))
            return 0;

        if ((id == RDCU_SET_DEBUG_LEVEL &&
             (value != settings->log_level || value > 4)) ||
            (id == RDCU_SET_HUB_MULTI_TT && value != !!(settings->ownership & RDHO_SW_MULTITT)) ||
            (id == RDCU_SET_MAX_PCI_BUS && block->header.pci_mechanism &&
             value != block->header.last_bus))
            return 0;
    }
    return 1;
}

static int valid_units(const volatile RDHO_BLOCK *block)
{
    unsigned int i, count = block->header.unit_count;
    unsigned int first;

    if (count > RDHO_UNIT_MAX)
        return 0;
    first = rdcu_offered.units[0].letter;
    if (count && first + count > 26)
        return 0;
    for (i = 0; i < count; i++) {
        const RDHO_UNIT *unit = &rdcu_offered.units[i];

        if (unit->letter != first + i || unit->type > RDHO_UNIT_TYPE_MAX ||
            (unit->transport & ~RDHO_UNIT_UAS) ||
            !all_zero(unit->reserved, sizeof(unit->reserved)))
            return 0;
        /* Starts and counts use the same sector units. The last LBA must fit. */
        if (unit->sectors && unit->start.high == ~(RDCU_U32)0 &&
            unit->start.low > ~(RDCU_U32)0 - (unit->sectors - 1))
            return 0;
    }
    return all_zero(rdcu_offered.units + count, (RDHO_UNIT_MAX - count) * sizeof(RDHO_UNIT));
}

static int valid_bios(const volatile RDHO_BLOCK *block)
{
    unsigned int i, count = block->header.bios_count;
    unsigned int previous = RDHO_BIOS_FIRST - 1;

    if (count > RDHO_BIOS_MAX)
        return 0;
    for (i = 0; i < count; i++) {
        const RDHO_BIOS *disk = &rdcu_offered.bios[i];
        unsigned int drive = disk->drive;

        if (drive <= previous || drive >= RDHO_BIOS_FIRST + RDHO_BIOS_MAX ||
            (disk->state & ~RDHO_BIOS_UAS) != RDHO_BIOS_SERVED ||
            disk->cylinders > RDHO_BIOS_CYL_MAX || disk->heads > RDHO_BIOS_HEAD_MAX ||
            disk->sectors_per_track > RDHO_BIOS_SPT_MAX ||
            (!disk->heads && (disk->cylinders || disk->sectors_per_track)) ||
            (!disk->capacity.low && !disk->capacity.high))
            return 0;
        previous = drive;
    }
    return all_zero(rdcu_offered.bios + count, (RDHO_BIOS_MAX - count) * sizeof(RDHO_BIOS));
}

/* what DOS's disks may lack: not yet told back, and every free row all zero */
static int valid_lost(void)
{
    const RDHO_LOST *lost = &rdcu_offered.lost;
    unsigned int i;

    if (lost->word)
        return 0;
    for (i = 0; i < RDHO_LOST_MAX; i++)
        if (!lost->marks[i].ssize && !all_zero(&lost->marks[i], sizeof(lost->marks[i])))
            return 0;
    return 1;
}

static int valid_cds(void)
{
    unsigned int i;

    for (i = 0; i < RDHO_CD_MAX; i++) {
        const RDHO_CD *drive = &rdcu_offered.cds[i];

        if (drive->present > 1 || (drive->transport & ~RDHO_UNIT_UAS) ||
            !all_zero(drive->reserved, sizeof(drive->reserved)) ||
            (!drive->present && !all_zero(drive, sizeof(*drive))))
            return 0;
    }
    return 1;
}

/* The rows the header names, which the DOS core finished under this generation. -1 where
   Windows maps none of its memory: then nothing is known to be wrong with the offer. */
static int take_tables(const volatile RDHO_BLOCK *block)
{
    const RDHO_TABLES *from;
    RDCU_U32 linear;

    if (block->tables_bytes != sizeof(rdcu_offered) || !block->tables_phys ||
        block->tables_phys > 0xFFFFFFFFUL - sizeof(rdcu_offered))
        return 0;
    linear = vmm_map_phys(block->tables_phys, sizeof(rdcu_offered));
    if (linear == 0xFFFFFFFFUL)
        return -1;
    from = (const RDHO_TABLES *)linear;
    rdcu_offered = *from;
    rdcu_stop_tables = (RDHO_STOP *)(linear + offsetof(RDHO_TABLES, stops));
    rdcu_nvme_rows = (RDHO_NVME *)(linear + offsetof(RDHO_TABLES, nvme));
    rdcu_lost_told = (RDHO_LOST *)(linear + offsetof(RDHO_TABLES, lost));
#ifdef RDCU_TEST_HOLD
    /* Where the copy is, so that the reading can compare it with DOS's. */
    rdcu_hold_figure("RDTAB AT", (u32)&rdcu_offered);
#endif
    return rdcu_offered.signature == RDHO_TABLES_SIGNATURE &&
           rdcu_offered.size == sizeof(rdcu_offered) && rdcu_offered.version == RDHO_VERSION &&
           rdcu_offered.generation == block->header.generation && !rdcu_offered.reserved &&
           valid_pci(block) && valid_units(block) && valid_bios(block) && valid_cds() && valid_lost() && valid_settings(block);
}
#endif

static int package_matches(const volatile RDHO_HEADER *header)
{
    unsigned int i;

    for (i = 0; i < RDHO_PACKAGE_SIZE; ++i)
        if (header->package[i] != rdcu_vxd_package[i])
            return 0;
    return 1;
}

static volatile RDHO_BLOCK *valid_offer(RDCU_U32 reference, RDCU_MOUSE_OFFER *candidate,
                                        RDCU_UPTR *memory)
{
    volatile RDHO_BLOCK *block;
    const volatile RDHO_HEADER *header;
    RDCU_U32 offset = reference & 0xFFFFUL;
    RDCU_U32 linear = ((reference >> 16) << 4) + offset;
    RDCU_UPTR dos_base;

    if (offset > 0x10000UL - RDHO_SIZE ||
        linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return 0;
    dos_base = rdcu_vmm_dos_base();
    *memory = dos_base;
    block = dos_alias(dos_base, linear);
    TRACE('A');
    if (!block)
        return 0;
    header = &block->header;
    /* Another layout has its result elsewhere: nothing is written to it. */
    if (header->signature != RDHO_SIGNATURE || header->size != RDHO_SIZE ||
        header->version != RDHO_VERSION ||
        (header->target != RDHO_WIN30 && header->target != RDHO_WIN31) ||
        header->contract != RDCU_CONTRACT_VERSION ||
        header->reserved0 || header->reserved1 ||
        block->reserved >= block->resident_bytes ||     /* the serial area's offset */
        (header->switches & ~RDHO_SW_WIN))
        return 0;
    if (header->state != RDHO_OFFERED || !header->generation ||
        block->result.generation != header->generation)
        return 0;
    if (!all_zero(&block->result.phase,
                  sizeof(block->result) - sizeof(block->result.generation)))
        return 0;
    if (!valid_resident_extent(block, reference, linear))
        return 0;
    if (!rdcu_mouse_offer_prepare(candidate, header->mouse.segment, header->mouse.offset,
                                  header->mouse_size, linear, RDHO_SIZE, dos_base,
                                  header->generation, RDHO_LOW, RDHO_HIGH))
        return 0;
    return block;
}

static int active_offer(const volatile RDCU_U8 *memory,
                        const volatile RDHO_BLOCK *block, RDCU_U32 generation)
{
    RDCU_U32 segment = startup_reference >> 16;
    RDCU_U32 origin = segment << 4;

    return block->resident_segment == segment &&
           sis_read(memory + origin + RDCU_LOC_ACTIVE, 4) == generation;
}

#ifdef RDCU_POLL_CLASSES
/* The offer and its DOS memory as validated at Device_Init. */
static volatile RDHO_BLOCK *input_block;
static RDCU_UPTR input_memory;

/* The serial area in the resident part, which every virtual machine sees; its
   offset is the offer's, 0 where DOS serves no serial port. */
RDCU_U32 rdcu_vxd_ser_area(RDCU_U32 bytes)
{
    const volatile RDHO_BLOCK *block = input_block;

    if (!block || !block->reserved || block->reserved >= block->resident_bytes ||
        bytes > block->resident_bytes - block->reserved)
        return 0;
    return (RDCU_U32)input_memory + ((RDCU_U32)block->resident_segment << 4) + block->reserved;
}

/* The live input host routes DOS-owned reports through the validated offer. */
RDCU_MOUSE_OFFER *rdcu_vxd_mouse_offer(void)
{
    return &mouse_offer;
}

/* Running is the published phase of the offer prepared here, still active
   in the resident shell with the same generation. */
int rdcu_vxd_offer_running(void)
{
    const volatile RDHO_BLOCK *block = input_block;
    RDCU_U32 generation = mouse_offer.generation;

    return ownership == RDCU_PREPARED && block && generation &&
           mouse_offer.phase == OFFER_PREPARED &&
           block->header.state == RDHO_OFFERED &&
           block->header.generation == generation &&
           block->result.generation == generation &&
           block->result.phase == RDHO_RUNNING &&
           active_offer((const volatile RDCU_U8 *)input_memory, block, generation);
}

/* The resident shell's active generation, as active_offer reads it. */
const volatile RDCU_U32 *rdcu_vxd_resident_generation(void)
{
    return (const volatile RDCU_U32 *)(rdcu_vmm_dos_base() +
           ((startup_reference >> 16) << 4) + RDCU_LOC_ACTIVE);
}

static int pending_offer(const volatile RDCU_U8 *memory,
                         const volatile RDHO_BLOCK *block, RDCU_U32 generation)
{
    return block->header.state == RDHO_OFFERED &&
           block->header.generation == generation &&
           block->result.generation == generation &&
           block->result.phase == RDHO_PENDING &&
           active_offer(memory, block, generation);
}
#endif

extern void __cdecl rdcu_vmm_dos_hook(void);    /* rdcuvmm.asm */
extern const char *__cdecl rdcu_vmm_exec_path(void);
extern const char *__cdecl rdcu_vmm_profile(const char *key, const char *def);
RDCU_U32 rdcu_win_drives;       /* the drives of WIN386.EXE and of PagingDrive=, a bit each (record 0010, section 24.4) */

static void note_drive(const char *path)
{
    if (path && path[0] && path[1] == ':') {
        unsigned letter = (path[0] | 0x20) - 'a';
        if (letter < 26)
            rdcu_win_drives |= 1UL << letter;
    }
}

void __cdecl rdcu_vxd_control(unsigned int message, RDCU_U32 reference, RDCU_U32 vm)
{
    volatile RDHO_BLOCK *block;
    int matching_version, taken;

    TRACE('e');
#ifdef RDCU_TEST_HOLD
    rdcu_probe_vm(message, vm, reference);
#endif
    switch (message) {
    case SYS_CRITICAL_INIT:
        ownership = RDCU_OFF;
        startup_reference = reference;
        init_stage = WAIT_DEVICE;
        break;
    case DEVICE_INIT: {
        RDCU_MOUSE_OFFER candidate = {0};
        RDCU_UPTR memory = 0;

        TRACE('D');
#ifdef RDCU_TEST_HOLD
        rdcu_test_hold = *(const volatile unsigned char *)(rdcu_vmm_dos_base() + 0x4F0);
        if (rdcu_test_hold == 5) {
            rdcv_log("RDCU TEST HOLD 5\n");
            break;
        }
#endif
        if (init_stage != WAIT_DEVICE)
            break;
        init_stage = DEVICE_SEEN;
        if (ownership != RDCU_OFF)
            break;
        matching_version = version_matches(rdcu_vmm_version());
        if (matching_version)
            TRACE('V');
        block = valid_offer(startup_reference, &candidate, &memory);
        if (!block)
            break;
        if (!matching_version ||
            block->header.target != OFFER_TARGET ||
            !package_matches(&block->header) ||
            !rdcu_vm_valid_startup((const volatile RDCU_U8 *)memory, block,
                                   startup_reference)) {
            block->result.phase = RDHO_DECLINED;
            break;
        }
        if (!active_offer((const volatile RDCU_U8 *)memory, block, candidate.generation))
            break;
        taken = take_tables(block);
        if (taken <= 0) {
            /* No controller was touched: DOS takes them back after a decline. */
            if (taken < 0 && pending_offer((const volatile RDCU_U8 *)memory, block, candidate.generation))
                block->result.phase = RDHO_DECLINED;
            break;
        }
        rdcu_exec_init();
        taken = rdcu_transfer_prepare(block);
        if (taken <= 0) {
            if (pending_offer((const volatile RDCU_U8 *)memory, block, candidate.generation)) {
                if (taken < 0)          /* a reason: DOS leaves the controllers off */
                    block->result.reason = RDCU_E_FAILED;
                block->result.phase = RDHO_DECLINED;
            }
            break;
        }
        if (!pending_offer((const volatile RDCU_U8 *)memory, block, candidate.generation)) {
            rdcu_transfer_drop();
            break;
        }
        mouse_offer = candidate;
        input_block = block;
        input_memory = memory;
        rdcu_vinput_start();
        if (!rdcu_vdisk_prepare(block, (void *)(memory + ((startup_reference >> 16) << 4) + RDCU_LOC_CB),
                                ((startup_reference >> 16) << 4) + RDCU_LOC_CB))
            rdcv_log("USB disks are not served in Windows\n");
        else {
            rdcu_vmm_dos_hook();   /* for the flush at the exit */
            note_drive(rdcu_vmm_exec_path());           /* the drives no removal may take */
            note_drive(rdcu_vmm_profile("PagingDrive", ""));
        }
        block->result.phase = RDHO_PREPARED;
        TRACE('P');
        ownership = RDCU_PREPARED;
        break;
    }
    case INIT_COMPLETE:
#ifdef RDCU_POLL_CLASSES
#ifdef RDCU_TEST_HOLD
        if (rdcu_test_hold == 7 && ownership == RDCU_PREPARED) {
            unsigned n;
            u32 began = rdcv_ms();

            for (n = 0; n < 200; ++n)
                rdcv_udelay(1000);
            rdcu_hold_figure("RDCU TEST CLOCK MS", rdcv_ms() - began);
            rdcu_hold_figure("RDCU TEST CLOCK KIND", rdcv_clock_kind());
            rdcv_log("RDCU TEST HOLD 7\n");
            break;
        }
#endif
        if (ownership == RDCU_PREPARED) {
            rdcu_run_open();
            rdcu_vdisk_open();
            /* The mouse driver enables once, before the first pump may come. */
            rdcu_vinput_class_tick();
        }
#endif
        break;
    case VM_NOT_EXECUTEABLE:
#ifdef RDCU_POLL_CLASSES
        rdcu_vdisk_vm_gone(vm);
#else
        (void)vm;
#endif
        break;
    case SYSTEM_EXIT:
    case SYS_VM_TERMINATE:
#ifdef RDCU_POLL_CLASSES
        /* Record 0010, section 22.1. The first of the two does the work. */
        rdcu_vinput_stop();
        if (message == SYS_VM_TERMINATE)
            rdcu_poll_exit();
        else {
            rdcu_vdisk_fatal();
            rdcu_stop_fatal();
        }
        if (init_stage == DEVICE_SEEN)
            rdcu_transfer_drop();
        input_block = 0;
        input_memory = 0;
#endif
        rdcu_mouse_offer_revoke(&mouse_offer);
#ifdef RDCU_WIN386_INPUT
        rdcu_mouse_input_open = 0;
        rdcu_mouse_teardown(&rdcu_win386_mouse);
#endif
        if (init_stage != WAIT_CRITICAL) {
            ownership = RDCU_OFF;
            init_stage = WAIT_CRITICAL;
        }
        break;
    }
}
