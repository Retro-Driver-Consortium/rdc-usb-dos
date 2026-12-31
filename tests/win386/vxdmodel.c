/* Exercise the production dispatch and private DOS exchange. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RDCU_VXD_TRACE
#include "rdcuvxd.c"
#include "holayout.h"
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
/* Contract 0.51: thirteen settings rows make the hand-over tables 2544 bytes, layout 21. */
typedef char vxd_thirteen_row_offer[(RDHO_TABLES_SIZE == 2544 && sizeof(RDHO_TABLES) == 2544 &&
                                     RDHO_SETTING_MAX == 13) ? 1 : -1];
#endif

#define POISON 0xA55AA55AU
#ifdef RDCU_REAL_SHELL
/* The shell assembled from the sources, at the offsets rdcuholoc.h gives. */
#define DOS_REFERENCE (0x10000000UL | RDCU_LOC_OFFER)
#define DOS_LINEAR (0x10000UL + RDCU_LOC_OFFER)
/* The assembled shell's mailbox and the smallest extent its hand-over check accepts. */
static RDCU_U32 real_mouse, real_resident;
#define RESIDENT_BYTES real_resident
#else
#define DOS_REFERENCE 0x10000200UL
#define DOS_LINEAR 0x10200UL
#define RESIDENT_BYTES 0x4000U
#endif
#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s, line %d: %s\n", test_case, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#define CHECK_ID(id, cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s, line %d: %s\n", test_case, __LINE__, id); \
        exit(1); \
    } \
} while (0)

/* The test's own locator constants (vxdalter.py writes rdcuholoc.h): the shell's
 * declaration at the fixture's offsets in the segment of DOS_REFERENCE. */
typedef char locator_offer[(RDCU_LOC_OFFER == (DOS_REFERENCE & 0xFFFFUL)) ? 1 : -1];

static const char *test_case;
static unsigned int fake_vmm_version, version_calls, exec_inits, base_calls;

void __cdecl rdcu_vxd_trace(unsigned int marker)
{
    (void)marker;
}

static const char *last_log = "";

void rdcv_log(const char *line)
{
    last_log = line;
}
static RDCU_U8 dos_memory[RDHO_HIGH];
static RDCU_UPTR dos_base = (RDCU_UPTR)dos_memory;
static RDHO_BLOCK * const offer = (RDHO_BLOCK *)(dos_memory + DOS_LINEAR);

#define TABLES_PHYS 0x123450UL
/* The DOS core's tables in extended memory. */
static RDHO_TABLES tables;

#ifdef RDCU_POLL_CLASSES
static int tables_unmapped;
static RDCU_U32 table_maps, table_phys;

static RDCU_U32 map_tables(RDCU_U32 phys, RDCU_U32 len)
{
    CHECK(len == sizeof(tables));
    ++table_maps;
    table_phys = phys;
    return tables_unmapped ? 0xFFFFFFFFUL : (RDCU_U32)&tables;
}

/* The live host's other parts. */
static unsigned int inputs, input_stops, run_opens, disk_prepares, disk_opens, class_ticks,
                    ordered_stops, fatal_stops, input_order;
static RDCU_U32 gone_vm;
static const volatile RDHO_BLOCK *disk_block;

void rdcu_vinput_start(void) { CHECK(mouse_offer.phase == OFFER_PREPARED); ++inputs; }
void rdcu_vinput_class_tick(void) { ++class_ticks; }
void rdcu_vinput_stop(void) { ++input_stops; input_order = ordered_stops + fatal_stops; }
void rdcu_run_open(void) { ++run_opens; }
void rdcu_run_nvme(int taken) { (void)taken; }
void rdcu_poll_exit(void) { ++ordered_stops; }
void rdcu_stop_fatal(void) { ++fatal_stops; }
void rdcu_vdisk_open(void) { ++disk_opens; }
void rdcu_vdisk_vm_gone(RDCU_U32 vm) { gone_vm = vm; }
void rdcu_vdisk_fatal(void) {}
int rdcu_vdisk_prepare(volatile RDHO_BLOCK *block, void *control, RDCU_U32 linear)
{
    CHECK(linear == ((DOS_REFERENCE >> 16) << 4) + RDCU_LOC_CB);
    CHECK((RDCU_U8 *)control == dos_memory + linear);
    /* The entry of the disks is published before the phase. */
    CHECK(block->result.phase == RDHO_PENDING);
    ++disk_prepares;
    disk_block = block;
    return 1;
}
#endif

#if defined(RDCU_POLL_CLASSES) && !defined(RDCU_REAL_TRANSFER)
static unsigned int transfer_probes, transfer_drops;
static int transfer_refused, transfer_stale;   /* 2: the PCI registers were not put back */
static const volatile RDHO_BLOCK *prepared_block;

RDCU_U32 __cdecl vmm_map_phys(RDCU_U32 phys, RDCU_U32 len)
{
    return map_tables(phys, len);
}

int rdcu_transfer_prepare(const volatile RDHO_BLOCK *block)
{
    CHECK(exec_inits);
    prepared_block = block;
    ++transfer_probes;
    if (transfer_stale)
        memset(dos_memory + 0x10000UL + RDCU_LOC_ACTIVE, 0, 4);
    return transfer_refused == 2 ? -1 : !transfer_refused;
}

void rdcu_transfer_drop(void)
{
    ++transfer_drops;
}
#endif

void rdcu_exec_init(void)
{
    CHECK(ownership == RDCU_OFF && version_calls == 1);
    ++exec_inits;
}

void __cdecl rdcu_vmm_dos_hook(void) {}
const char *__cdecl rdcu_vmm_exec_path(void) { return "C:\\WINDOWS\\WIN386.EXE"; }
const char *__cdecl rdcu_vmm_profile(const char *key, const char *def) { (void)key; return def; }
unsigned int __cdecl rdcu_vmm_version(void)
{
    CHECK(ownership == RDCU_OFF);
    ++version_calls;
    return fake_vmm_version;
}

RDCU_UPTR __cdecl rdcu_vmm_dos_base(void)
{
    ++base_calls;
    return dos_base;
}

static void sis_store(RDCU_U32 where, RDCU_U32 value, unsigned int bytes)
{
    while (bytes--) {
        dos_memory[where++] = (RDCU_U8)value;
        value >>= 8;
    }
}

/* The startup declaration the shell returns, without instance data. The real
 * shell image carries its own (real_shell). */
#ifdef RDCU_REAL_SHELL
static void startup_declaration(void)
{
}
#else
static void startup_declaration(void)
{
    const RDCU_U32 segment = DOS_REFERENCE & 0xFFFF0000UL;
    const RDCU_U32 origin = DOS_LINEAR - (DOS_REFERENCE & 0xFFFFUL);
    const RDCU_U32 sis = origin + RDCU_LOC_SIS;

    memset(dos_memory + sis, 0, 18);
    sis_store(sis, 3, 2);
    sis_store(sis + 6, segment | RDCU_LOC_PATH, 4);
    sis_store(sis + 10, DOS_REFERENCE, 4);
}
#endif

static void fresh_offer(RDCU_U32 sequence)
{
    unsigned int i;

    memset(offer, 0, sizeof(*offer));
    memset(&tables, 0, sizeof(tables));
    tables.signature = RDHO_TABLES_SIGNATURE;
    tables.size = RDHO_TABLES_SIZE;
    tables.version = RDHO_VERSION;
    tables.generation = sequence;
    tables.nvme[0].bdf = tables.nvme[1].bdf = RDHO_NVME_NONE;
    offer->tables_phys = TABLES_PHYS;
    offer->tables_bytes = RDHO_TABLES_SIZE;
    offer->header.signature = RDHO_SIGNATURE;
    offer->header.size = RDHO_SIZE;
    offer->header.version = RDHO_VERSION;
    offer->header.contract = RDCU_CONTRACT_VERSION;
    offer->header.state = RDHO_OFFERED;
    offer->header.target = RDCU_TEST_TARGET == 0x0300 ? RDHO_WIN30 : RDHO_WIN31;
    memcpy(offer->header.package, rdcu_vxd_package, sizeof(rdcu_vxd_package));
    offer->header.generation = sequence;
    offer->result.generation = sequence;
    offer->header.mouse.offset = 0x0100;
    offer->header.mouse.segment = 0x1000;
    offer->header.mouse_size = RDHO_MOUSE_SIZE;
    offer->resident_segment = DOS_REFERENCE >> 16;
    offer->resident_bytes = RESIDENT_BYTES;
    tables.settings.ownership = (sequence & 1) ? RDHO_SW_WIN : 0;
    tables.settings.opts = 1;
    tables.settings.opts2 = 2;
    tables.settings.pointer_speed = 100;
    tables.settings.log_level = 2;
    tables.settings.slot_request = 0x82;
    tables.settings.version = RDCU_SET_TABLE_VERSION;
    tables.settings.count = RDCU_SET_COUNT;
    for (i = 0; i < RDCU_SET_COUNT; ++i)
        tables.settings.entries[i].id = i;
    tables.settings.entries[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].value = 7200;
    tables.settings.entries[RDCU_SET_OHCI_OUT_PACKETS].value = 32;
    tables.settings.entries[RDCU_SET_DEBUG_LEVEL].value = tables.settings.log_level;
    tables.settings.entries[RDCU_SET_HUB_MULTI_TT].value = 1;
    tables.settings.entries[RDCU_SET_USB3_HUBS].value = RDCU_SET_USB3_HUBS_DEFAULT;
    tables.settings.entries[RDCU_SET_VENDOR_CONFIG].value = RDCU_SET_VENDOR_CONFIG_DEFAULT;
    tables.settings.entries[RDCU_SET_AMD_SMBUS_REV].value = RDCU_SET_AMD_SMBUS_REV_DEFAULT;
    tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = RDCU_SET_MAX_PCI_BUS_DEFAULT;
#ifdef RDCU_SET_XHCI_EXTENDED_TBC
    tables.settings.entries[8].value = RDCU_SET_XHCI_EXTENDED_TBC_DEFAULT;
#endif
#ifdef RDCU_SET_ISO_QUEUE_MS
    tables.settings.entries[9].value = 320;
#endif
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    /* the DOS host passes any value it found (rdc-usb-core record 0121, section 9) */
    tables.settings.entries[RDCU_SET_XHCI_PACKET_ALIGN].value = 7;
    tables.settings.entries[RDCU_SET_XHCI_DOORBELL_READBACK].value = 0xFFFFFFFFUL;
#endif
    tables.settings.ownership |= RDHO_SW_MULTITT | RDHO_SW_IRQ;
    startup_declaration();
    sis_store(((RDCU_U32)offer->resident_segment << 4) + RDCU_LOC_ACTIVE, sequence, 4);
}

static void offer_pci(void)
{
    static const RDHO_PCI rows[] = {
        { 0x0000, 0, RDHO_EXCLUDED, 0x8086, 0x7112, 0x0C, 3, 0, 1,
          { 0, 0, 0, 0, 0xC041, 0 }, 0, 0, 0, 0, { 0 } },
        { 0x0100, 1, RDHO_RELEASED, 0x1234, 0x1111, 0x0C, 3, 0x10, 1,
          { 0xFEB00000UL }, 0, 0, 0, 0, { 0 } },
        { 0x0101, 2, RDHO_LEFT_OFF, 0x1234, 0x2222, 0x0C, 3, 0x20, 1,
          { 0xFEB10000UL }, 0, 0, 0, 0, { 0 } },
        { 0x0200, 3, RDHO_CANDIDATE, 0x1234, 0x3333, 0x0C, 3, 0x30, 1,
          { 0xFEB2000CUL, 0 }, 0x1234, 0x5678, 0, 0, { 0 } }
    };

    offer->header.pci_mechanism = 1;
    offer->header.last_bus = 2;
    offer->header.pci_count = sizeof(rows) / sizeof(rows[0]);
    memcpy(tables.pci, rows, sizeof(rows));
    offer->eligible = 1 << 1 | 1 << 3;
    tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = offer->header.last_bus;
}

static void offer_units(void)
{
    offer->header.unit_count = 2;
    tables.units[0].letter = 24;
    tables.units[0].type = 1;
    tables.units[0].state = 5;
    tables.units[0].partition = 3;
    tables.units[0].key = 0x01234567UL;
    tables.units[0].key2 = 0xFEDCBA98UL;
    tables.units[0].start.low = 0xFFFFFFF8UL;
    tables.units[0].start.high = 0x81;
    tables.units[0].sectors = 0x8008;
    tables.units[0].media_generation = 241;
    tables.units[1].letter = 25;
    tables.units[1].type = RDHO_UNIT_TYPE_MAX;
}

static void offer_bios(void)
{
    static const RDHO_BIOS disks[] = {
        { 0x81, RDHO_BIOS_SERVED, 1024, 255, 63, 0x01234567UL, 2, { 0, 0x81 }, 5 },
        { 0x87, RDHO_BIOS_SERVED, 0, 0, 0, 0x89ABCDEFUL, 0, { 0x8000, 0 } }
    };

    offer->header.bios_count = sizeof(disks) / sizeof(disks[0]);
    memcpy(tables.bios, disks, sizeof(disks));
}

static void check_invalid(RDCU_U32 reference, unsigned int maps)
{
    RDHO_BLOCK before;
    RDHO_TABLES rows = tables;

    memcpy(&before, offer, sizeof(before));
    exec_inits = version_calls = base_calls = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, reference, 0);
    rdcu_vxd_control(DEVICE_INIT, DOS_REFERENCE, 0);
    CHECK(ownership == RDCU_OFF && exec_inits == 0);
    CHECK(base_calls == maps && version_calls == 1);
    CHECK_ID("invalid offer leaves the block unchanged", memcmp(&before, offer, sizeof(before)) == 0);
    CHECK_ID("the tables are only read", memcmp(&rows, &tables, sizeof(rows)) == 0);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
}

#define BAD_FIELD(label, change) do { \
    test_case = label; \
    fresh_offer(55); \
    change; \
    check_invalid(DOS_REFERENCE, 1); \
} while (0)

/* The rows in the DOS core's memory. */
#define BAD_TABLE BAD_FIELD

#ifdef RDCU_POLL_CLASSES
/* The settings judged as the copy taken at Device_Init. */
static int settings_accepted(void)
{
    rdcu_offered = tables;
    return valid_settings(offer);
}

static void merged_settings(void)
{
    static const unsigned levels[] = {0, 2, 4, 3};
    unsigned i;

    for (i = 0; i < sizeof(levels) / sizeof(levels[0]); ++i) {
        test_case = "merged DOS settings";
        fresh_offer(55);
        tables.settings.log_level = (RDCU_U8)levels[i];
        if (levels[i] == 3) tables.settings.opts |= 0x0020u; /* DOS /D */
        tables.settings.entries[RDCU_SET_DEBUG_LEVEL].value = levels[i];
        tables.settings.ownership |= RDHO_SW_MULTITT;
        tables.settings.entries[RDCU_SET_HUB_MULTI_TT].value = 1;
        offer->header.pci_mechanism = 1;
        offer->header.last_bus = 7;
        tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = 7;
        CHECK(settings_accepted());
        tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value ^= 1;
        CHECK(!settings_accepted());
    }
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    test_case = "an offer with both xHCI rules";
    fresh_offer(55);
    CHECK(settings_accepted());
    tables.settings.opts |= RDHO_OPT_NOUHCI >> 3;
    for (i = 0; i < RDCU_SET_COUNT; ++i)
        tables.settings.entries[i].state = rdho_setting_state(i, tables.settings.opts);
    CHECK(tables.settings.entries[RDCU_SET_XHCI_PACKET_ALIGN].state == RDHO_SETTING_EXCLUDED &&
          tables.settings.entries[RDCU_SET_XHCI_DOORBELL_READBACK].state == RDHO_SETTING_EXCLUDED &&
          settings_accepted());
    tables.settings.entries[RDCU_SET_XHCI_DOORBELL_READBACK].state = RDHO_SETTING_APPLICABLE;
    CHECK(!settings_accepted());
#endif
}

#endif

static void invalid_offers(void)
{
    fake_vmm_version = RDCU_TEST_TARGET;
    test_case = "zero VM base";
    CHECK(dos_alias(0, DOS_LINEAR) == (volatile RDHO_BLOCK *)DOS_LINEAR);
    fresh_offer(55);
    test_case = "missing";
    check_invalid(0, 0);
    test_case = "below DOS area";
    check_invalid(0x004000F0UL, 0);
    test_case = "past DOS area";
    check_invalid(0x9F900000UL | (RDHO_HIGH - RDHO_SIZE + 1 - 0x9F900UL), 0);
    test_case = "wrap in segment";
    check_invalid(0x10000000UL | (0x10000UL - RDHO_SIZE + 1), 0);
    test_case = "alias overflow";
    dos_base = ~(RDCU_UPTR)0 - DOS_LINEAR + 1;
    check_invalid(DOS_REFERENCE, 1);
    test_case = "missing VM alias";
    dos_base = ~(RDCU_UPTR)0;
    check_invalid(DOS_REFERENCE, 1);
    dos_base = (RDCU_UPTR)dos_memory;

    BAD_FIELD("signature", offer->header.signature ^= 1);
    BAD_FIELD("size", --offer->header.size);
    BAD_FIELD("oversize", ++offer->header.size);
    BAD_FIELD("version", ++offer->header.version);
    BAD_FIELD("wrong resident segment", --offer->resident_segment);
    BAD_FIELD("extent misses offer", offer->resident_bytes = 0x200 + RDHO_SIZE - 1);
    BAD_FIELD("extent misses resident mouse",
              offer->header.mouse.offset = offer->resident_bytes - RDHO_MOUSE_SIZE + 1);
    BAD_FIELD("target", offer->header.target = 0);
    fake_vmm_version = 0;
    BAD_FIELD("wrong VMM with invalid offer", --offer->header.size);
    fake_vmm_version = RDCU_TEST_TARGET;
    BAD_FIELD("contract", ++offer->header.contract);
    BAD_FIELD("zero generation", offer->header.generation = offer->result.generation = 0);
    BAD_FIELD("stale result generation", --offer->result.generation);
    BAD_FIELD("stale active generation",
              sis_store(DOS_LINEAR - (DOS_REFERENCE & 0xFFFFUL) + RDCU_LOC_ACTIVE, 1, 4));
    BAD_FIELD("revoked generation", offer->header.state = RDHO_REVOKED);
    BAD_FIELD("nonzero initial result", offer->result.reserved0[0] = 1);
    BAD_FIELD("replayed generation", offer->result.phase = RDHO_PREPARED);
    BAD_FIELD("header reserved", offer->header.reserved0 = 1);
    BAD_FIELD("header switches", offer->header.switches = RDHO_SW_NOVXD);
    BAD_FIELD("serial area past the resident part", offer->reserved = offer->resident_bytes);
    BAD_TABLE("tables absent", offer->tables_phys = 0);
    BAD_TABLE("tables past 4 GB", offer->tables_phys = 0xFFFFFFFFUL - RDHO_TABLES_SIZE + 1);
    BAD_TABLE("tables of another size", offer->tables_bytes -= 12);
    BAD_TABLE("tables signature", tables.signature ^= 1);
    BAD_TABLE("tables own size", --tables.size);
    BAD_TABLE("tables version", --tables.version);
    BAD_TABLE("tables of an earlier offer", --tables.generation);
    BAD_TABLE("tables reserved", tables.reserved = 1);
    BAD_TABLE("marks already told back", tables.lost.word = RDHO_LOST_KNOWN);
    BAD_TABLE("a free mark not empty", tables.lost.marks[7].key = 1);
    BAD_TABLE("PCI count", offer->header.pci_count = RDHO_PCI_MAX + 1);
    BAD_TABLE("DOS unit count", offer->header.unit_count = RDHO_UNIT_MAX + 1);
    BAD_TABLE("DOS unit order", offer_units(); --tables.units[1].letter);
    BAD_TABLE("DOS unit letter overflow", offer_units(); ++tables.units[0].letter);
    BAD_TABLE("DOS unit type", offer_units(); ++tables.units[1].type);
    BAD_TABLE("DOS unit reserved bytes", offer_units(); tables.units[0].reserved[1] = 1);
    BAD_TABLE("DOS unit transport", offer_units(); tables.units[0].transport = RDHO_UNIT_UAS + 1);
    BAD_TABLE("DOS unit LBA overflow", offer_units(); tables.units[0].start.high = ~(RDCU_U32)0);
    BAD_TABLE("first unused DOS unit row", offer_units();
              tables.units[offer->header.unit_count].reserved[1] = 1);
    BAD_TABLE("BIOS count", offer->header.bios_count = RDHO_BIOS_MAX + 1);
    BAD_TABLE("duplicate BIOS drive", offer_bios(); tables.bios[1].drive = tables.bios[0].drive);
    BAD_TABLE("BIOS drive below range", offer_bios(); tables.bios[0].drive = 0x7F);
    BAD_TABLE("BIOS drive above range", offer_bios(); ++tables.bios[1].drive);
    BAD_TABLE("reserved BIOS row", offer_bios(); tables.bios[1].state = 0);
    BAD_TABLE("BIOS cylinder overflow", offer_bios(); ++tables.bios[0].cylinders);
    BAD_TABLE("BIOS head overflow", offer_bios(); ++tables.bios[0].heads);
    BAD_TABLE("zero BIOS heads with cylinders", offer_bios(); tables.bios[1].cylinders = 1);
    BAD_TABLE("zero BIOS heads with sectors per track", offer_bios(); tables.bios[1].sectors_per_track = 1);
    BAD_TABLE("BIOS sector overflow", offer_bios(); ++tables.bios[0].sectors_per_track);
    BAD_TABLE("BIOS zero capacity", offer_bios(); tables.bios[0].capacity.high = 0);
    BAD_TABLE("BIOS extra row", offer_bios(); --offer->header.bios_count);
    BAD_TABLE("CD drive flag", tables.cds[0].present = 2);
    BAD_TABLE("CD drive reserved bytes", tables.cds[7].present = 1; tables.cds[7].reserved[1] = 1);
    BAD_TABLE("CD drive transport", tables.cds[7].present = 1; tables.cds[7].transport = RDHO_UNIT_UAS + 1);
    BAD_TABLE("CD unit with a drive's identity and none", tables.cds[1].key = 1);
    BAD_TABLE("PCI mechanism", offer->header.pci_mechanism = 2);
    BAD_TABLE("PCI rows without mechanism #1", offer_pci();
              memset(tables.pci + 1, 0, sizeof(tables.pci) - sizeof(RDHO_PCI));
              offer->eligible = 0; offer->header.pci_count = 1; offer->header.pci_mechanism = 0; offer->header.last_bus = 0);
    BAD_TABLE("duplicate PCI BDF", offer_pci(); tables.pci[2].bdf = tables.pci[1].bdf);
    BAD_TABLE("PCI type/class mismatch", offer_pci(); tables.pci[3].type = 2);
    BAD_TABLE("PCI class", offer_pci(); tables.pci[3].class_code ^= 1);
    BAD_TABLE("PCI subclass", offer_pci(); tables.pci[3].subclass ^= 1);
    BAD_TABLE("PCI interface", offer_pci(); tables.pci[3].interface_code |= 1);
    BAD_TABLE("PCI type out of range", offer_pci(); tables.pci[3].type = RDHO_PCI_TYPE_MAX + 1);
    BAD_TABLE("PCI reserved bytes", offer_pci(); tables.pci[3].reserved[5] = 1);
    BAD_TABLE("PCI IRQ line without ownership", offer_pci(); tables.pci[3].irq_line = 11);
    BAD_TABLE("PCI IRQ owner", offer_pci(); tables.settings.ownership |= RDHO_SW_IRQ;
              tables.pci[1].irq_owner = RDHO_IRQ_EXCLUSIVE + 1; tables.pci[1].irq_line = 11);
    BAD_TABLE("PCI IRQ line DOS cannot admit", offer_pci(); tables.settings.ownership |= RDHO_SW_IRQ;
              tables.pci[1].irq_owner = RDHO_IRQ_EXCLUSIVE; tables.pci[1].irq_line = 14);
    BAD_TABLE("PCI IRQ line without /IRQ", offer_pci(); tables.settings.ownership &= ~RDHO_SW_IRQ;
              tables.pci[1].irq_owner = RDHO_IRQ_EXCLUSIVE; tables.pci[1].irq_line = 11);
    BAD_TABLE("eligible row missing in the header", offer_pci(); offer->eligible = 1 << 1);
    BAD_TABLE("row not eligible in the header", offer_pci(); offer->eligible |= 1 << 2);
    BAD_TABLE("row beyond the count in the header", offer_pci(); offer->eligible |= 1 << 4);
    BAD_TABLE("PCI disposition", offer_pci(); tables.pci[3].disposition = RDHO_CANDIDATE + 1;
              offer->eligible = 1 << 1);
    BAD_TABLE("PCI candidate without /WIN", offer_pci(); tables.settings.ownership &= ~RDHO_SW_WIN);
    BAD_TABLE("eligible PCI type disabled", offer_pci(); tables.settings.opts |= RDHO_OPT_NOUHCI >> 1;
              tables.settings.entries[RDCU_SET_OHCI_OUT_PACKETS].state = RDHO_SETTING_EXCLUDED);
    BAD_TABLE("left-off PCI type disabled", offer_pci(); tables.settings.opts |= RDHO_OPT_NOUHCI >> 2;
              tables.settings.entries[RDCU_SET_AMD_SMBUS_REV].state = RDHO_SETTING_EXCLUDED;
              tables.settings.entries[RDCU_SET_ISO_BEFORE_INTERRUPT].state = RDHO_SETTING_EXCLUDED;
              tables.settings.entries[RDCU_SET_MAX_PCI_BUS].state = RDHO_SETTING_EXCLUDED);
    BAD_TABLE("PCI bus beyond last bus", offer_pci(); tables.pci[3].bdf += 0x100);
    BAD_TABLE("first unused PCI row", offer_pci(); --offer->header.pci_count; offer->eligible = 1 << 1);
    BAD_TABLE("last PCI bus", offer->header.last_bus = 1);
    BAD_FIELD("short mouse span", --offer->header.mouse_size);
    BAD_FIELD("long mouse span", ++offer->header.mouse_size);
    BAD_FIELD("missing mouse descriptor",
              memset(&offer->header.mouse, 0, sizeof(offer->header.mouse));
              offer->header.mouse_size = 0);
    BAD_FIELD("mouse below DOS area",
              offer->header.mouse.segment = 0x003F; offer->header.mouse.offset = 0x010F);
    BAD_FIELD("mouse beyond DOS area",
              offer->header.mouse.segment = 0x9F00; offer->header.mouse.offset = 0x0FF1);
    BAD_FIELD("mouse wraps in segment", offer->header.mouse.offset = 0xFFF1);
    BAD_FIELD("mouse overlaps start of offer",
              offer->header.mouse.segment = 0x1010; offer->header.mouse.offset = 0x00F1);
    BAD_FIELD("mouse overlaps end of offer",
              offer->header.mouse.offset = (DOS_REFERENCE & 0xFFFF) + RDHO_SIZE - 1);
    BAD_TABLE("unused inventory row", tables.pci[15].bdf = 1);
    BAD_TABLE("unused unit row", tables.units[15].key = 1);
    BAD_TABLE("unused BIOS row", tables.bios[7].drive = 0x80);
    BAD_TABLE("suppressed VxD", tables.settings.ownership |= RDHO_SW_NOVXD);
    BAD_TABLE("short settings table", --tables.settings.count;
              memset(&tables.settings.entries[tables.settings.count], 0, sizeof(RDHO_SETTING)));
    BAD_TABLE("extra settings rows", tables.settings.count = RDHO_SETTING_MAX + 1);
    BAD_TABLE("settings version", ++tables.settings.version);
    BAD_TABLE("gapped settings IDs", tables.settings.entries[RDCU_SET_COUNT - 1].id = RDCU_SET_COUNT;
              tables.settings.entries[RDCU_SET_COUNT - 1].state = RDHO_SETTING_UNKNOWN);
    BAD_TABLE("out of order settings IDs", tables.settings.entries[0].id = RDCU_SET_OHCI_OUT_PACKETS;
              tables.settings.entries[1].id = RDCU_SET_XHCI_COMMAND_TIMEOUT_MS);
    BAD_TABLE("duplicate settings ID", tables.settings.entries[1].id = tables.settings.entries[0].id);
    BAD_TABLE("settings state out of range", tables.settings.entries[0].state = RDHO_SETTING_EXCLUDED + 1);
    BAD_TABLE("known ID marked unknown", tables.settings.entries[0].state = RDHO_SETTING_UNKNOWN);
    BAD_TABLE("excluded setting marked applicable", tables.settings.opts |= RDHO_OPT_NOUHCI >> 3);
    BAD_TABLE("applicable setting marked excluded", tables.settings.entries[1].state = RDHO_SETTING_EXCLUDED);
    BAD_TABLE("settings debug level disagrees", tables.settings.log_level = 4);
    BAD_TABLE("settings debug level above range",
              tables.settings.log_level = 5;
              tables.settings.entries[RDCU_SET_DEBUG_LEVEL].value = 5);
    BAD_TABLE("settings multi-TT disagrees", tables.settings.ownership &= ~RDHO_SW_MULTITT);
    BAD_TABLE("settings SMBus last bus disagrees", offer_pci();
              --tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value);
    BAD_TABLE("settings reserved", tables.settings.reserved[2] = 1);
    BAD_TABLE("bridge block address", tables.settings.bridge = 0x200);
    BAD_FIELD("prior V86 entry", offer->result.v86_entry.offset = 1);
    BAD_FIELD("prior reason", offer->result.reason = -1);
    BAD_FIELD("prior PCI outcome", offer->result.pci[15] = RDHO_STARTING);
#ifdef RDCU_SET_XHCI_PACKET_ALIGN
    BAD_TABLE("settings table a row short", tables.settings.count = RDCU_SET_COUNT - 1;
              memset(&tables.settings.entries[RDCU_SET_COUNT - 1], 0, sizeof(RDHO_SETTING)));
    BAD_TABLE("settings table of an earlier version", tables.settings.version = RDCU_SET_TABLE_VERSION - 1);
#endif
}

/* A valid offer whose delivered startup declaration is wrong is Declined with
 * the VxD Off and nothing else in the block written. */
static void check_startup_declined(RDCU_U32 reference)
{
    RDHO_BLOCK expected_offer;

    memcpy(&expected_offer, (const void *)(dos_memory + (reference >> 16 << 4) + (reference & 0xFFFFUL)),
           sizeof(expected_offer));
    expected_offer.result.phase = RDHO_DECLINED;
    exec_inits = version_calls = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, reference, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("startup declined with nothing else written",
             ownership == RDCU_OFF && exec_inits == 0 &&
             memcmp((const void *)(dos_memory + (reference >> 16 << 4) + (reference & 0xFFFFUL)),
                    &expected_offer, sizeof(expected_offer)) == 0);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
}

#define BAD_STARTUP(label, change) do { \
    test_case = label; \
    fresh_offer(55); \
    change; \
    check_startup_declined(DOS_REFERENCE); \
} while (0)

static void startup_declarations(void)
{
    const RDCU_U32 segment = DOS_REFERENCE & 0xFFFF0000UL;
    const RDCU_U32 origin = DOS_LINEAR - (DOS_REFERENCE & 0xFFFFUL);
    const RDCU_U32 sis = origin + RDCU_LOC_SIS;
    const RDCU_U32 moved = 0x300;

    fake_vmm_version = RDCU_TEST_TARGET;
#ifdef RDCU_POLL_CLASSES
    /* Windows maps nothing: no controller was touched, and DOS takes them back. */
    tables_unmapped = 1;
    BAD_STARTUP("tables not mapped", (void)0);
    tables_unmapped = 0;
#endif
    test_case = "startup declaration delivered";
    fresh_offer(55);
    exec_inits = version_calls = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("delivered declaration prepares",
             ownership == RDCU_PREPARED && offer->result.phase == RDHO_PREPARED &&
             exec_inits == 1);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);

    BAD_STARTUP("startup SIS version", sis_store(sis, 0x0103, 2));

    /* The same valid offer and a consistent SIS, at another offset of the resident
     * segment. Only the package's offer offset tells it from the shell's. */
    test_case = "startup wrong offer origin";
    fresh_offer(55);
    memmove(dos_memory + origin + moved, offer, sizeof(*offer));
    sis_store(sis + 10, segment | moved, 4);
    check_startup_declined(segment | moved);

    BAD_STARTUP("startup SIS reference", sis_store(sis + 10, DOS_REFERENCE + 16, 4));
    /* The mouse mailbox is the offer's own and must keep clear of the shell's storage. */
    BAD_STARTUP("startup mouse over SIS", offer->header.mouse.offset = RDCU_LOC_SIS + 10);
    BAD_STARTUP("startup mouse over shared words", offer->header.mouse.offset = RDCU_LOC_ACTIVE - 8);
    BAD_STARTUP("startup mouse over path", offer->header.mouse.offset = RDCU_LOC_PATH + 80);
    BAD_STARTUP("startup SIS path offset", sis_store(sis + 6, segment | (RDCU_LOC_PATH + 1), 4));
    BAD_STARTUP("startup SIS path segment", sis_store(sis + 6, (segment + 0x10000UL) | RDCU_LOC_PATH, 4));
    BAD_STARTUP("startup instance list", sis_store(sis + 14, segment | 0x160, 4));

    test_case = "startup declaration inside the resident extent";
    fresh_offer(55);
    offer->resident_bytes = RDCU_LOC_PATH + 96;
    CHECK(rdcu_vm_valid_startup(dos_memory, offer, DOS_REFERENCE));
    --offer->resident_bytes;
    CHECK_ID("path exceeds resident extent", !rdcu_vm_valid_startup(dos_memory, offer, DOS_REFERENCE));
}

#ifdef RDCU_WIN386_INPUT
static u16 pm_call(int system_vm, u16 function)
{
    u32 frame[8] = {0};

    frame[5] = 0x1234;
    frame[6] = 0x87;
    frame[7] = 0xA55A0000UL | function;
    rdcu_mouse_pm_api(system_vm, frame);
    return (u16)frame[7];
}

static void mouse_pm_lifetime(void)
{
    unsigned int i;
    u32 generation;
    RDCU_VMOUSE *mouse = &rdcu_win386_mouse;

    /* Input is closed here even in a copy whose System Exit left it open. */
    rdcu_vxd_control(SYS_VM_TERMINATE, 0, 0);
    test_case = "PM registration refused while Off";
    CHECK_ID("Off rejects registration", pm_call(1, 1) == 1 && !mouse->selector);
    test_case = "PM Disable accepted while Off";
    generation = mouse->generation;
    CHECK(pm_call(1, 2) == 0 && mouse->generation == generation + 1);
    test_case = "PM unknown function returns failure";
    CHECK(pm_call(1, 0) == 1);

    for (i = 0; i < 2; ++i) {
        unsigned int withdrawal = i ? SYSTEM_EXIT : SYS_VM_TERMINATE;

        fresh_offer(55);
        version_calls = 0;
        rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
        rdcu_vxd_control(DEVICE_INIT, 0, 0);
        test_case = "PM registration refused while Prepared";
        CHECK(pm_call(1, 1) == 1 && !mouse->selector);
        test_case = "PM Disable accepted while Prepared";
        generation = mouse->generation;
        CHECK(pm_call(1, 2) == 0 && mouse->generation == generation + 1);

        rdcu_mouse_offer_run(&mouse_offer);
        test_case = "PM registration admitted while Running";
        CHECK(rdcu_mouse_input_open);
        test_case = "PM registration refused from another VM";
        CHECK(pm_call(0, 1) == 1 && !mouse->selector);
        test_case = "PM Disable accepted while Running";
        generation = mouse->generation;
        CHECK(pm_call(1, 2) == 0 && mouse->generation == generation + 1);
        test_case = "PM registration clears AX while Running";
        CHECK(pm_call(1, 1) == 0);
        test_case = "PM registration takes selector from CX and offset from DX";
        CHECK(mouse->selector == 0x87 && mouse->offset == 0x1234);
        test_case = "PM Disable refused from another VM";
        CHECK(pm_call(0, 2) == 1 && mouse->selector == 0x87);
        generation = mouse->generation;
        rdcu_vxd_control(withdrawal, 0, 0);
        test_case = i ? "System Exit retires the PM registration" :
                        "System VM termination retires the PM registration";
        CHECK(!mouse->selector && mouse->generation == generation + 1);
        test_case = i ? "PM registration refused after System Exit" :
                        "PM registration refused after System VM termination";
        CHECK_ID("teardown rejects registration", pm_call(1, 1) == 1 && !mouse->selector);
        test_case = "PM Disable accepted after teardown";
        generation = mouse->generation;
        CHECK(pm_call(1, 2) == 0 && mouse->generation == generation + 1);
    }
}
#endif

#ifdef RDCU_REAL_SHELL
/* The built shell's own bytes with INIT's stores applied: the real offsets
 * and shared words must satisfy the validator, which the fixture's offsets cannot show. */
static int real_shell(const char *image, RDCU_U32 mouse, RDCU_U32 resident)
{
    RDCU_U8 assembled[sizeof(RDHO_HEADER)];
    const RDCU_U32 segment = DOS_REFERENCE >> 16;
    const RDCU_U32 origin = DOS_LINEAR - RDCU_LOC_OFFER;
    const RDCU_U32 sis = origin + RDCU_LOC_SIS;
    FILE *file = fopen(image, "rb");
    size_t length = 0;

    test_case = "real shell image";
    CHECK_ID("shell image readable", file != NULL);
    length = fread(dos_memory + origin, 1, 0x10000, file);   /* the shell addresses its image with 16-bit offsets: 64 KB at most */
    fclose(file);
    real_mouse = mouse;
    real_resident = resident;
    CHECK_ID("shell image holds its resident extent",
             length >= resident && length < 0x10000 && resident == RDCU_LOC_RESIDENT_WORD + 2);
    /* The fixture's offer carries the assembled offer's static fields. */
    memcpy(assembled, dos_memory + DOS_LINEAR, sizeof(assembled));
    fake_vmm_version = RDCU_TEST_TARGET;
    fresh_offer(55);
    offer->header.mouse.offset = (RDCU_U16)mouse;
#define SAME_FIELD(field) (memcmp(assembled + offsetof(RDHO_HEADER, field), \
                              &offer->header.field, sizeof(offer->header.field)) == 0)
    CHECK_ID("assembled offer's static fields match the fixture's",
             SAME_FIELD(signature) && SAME_FIELD(size) && SAME_FIELD(version) &&
             SAME_FIELD(reserved0) && SAME_FIELD(contract) && SAME_FIELD(package) &&
             SAME_FIELD(reserved1));
    sis_store(sis + 8, segment, 2);
    sis_store(sis + 12, segment, 2);
    exec_inits = version_calls = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("the shell's own declaration prepares",
             ownership == RDCU_PREPARED && offer->result.phase == RDHO_PREPARED &&
             exec_inits == 1);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);

    test_case = "real shell without its file segment";
    fresh_offer(56);
    offer->header.mouse.offset = (RDCU_U16)mouse;
    sis_store(sis + 8, 0, 2);
    check_startup_declined(DOS_REFERENCE);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    printf("VxD control model (VMM target %04X): the built shell's declaration passed\n", RDCU_TEST_TARGET);
    return 0;
}
#endif

int synthetic_main(void);


#ifdef RDCU_REAL_TRANSFER
#include "rdcvheap.h"
#include "rdcvcpu.h"

#define TRANSFER_DMA_PHYS 0x100000UL
#define TRANSFER_DMA_LINEAR 0x200000UL
#define TRANSFER_HEAP_LINEAR 0x400000UL
#define TRANSFER_OHCI_PHYS 0xFEB00000UL
#define TRANSFER_HEAP_HANDLE 1
#define TRANSFER_PROBE_HANDLE 2

static struct {
    u32 heap_linear, map_linear, heap_pages;
    u32 command, bar_bytes;
    int cli, bar_open, prepared;
    u32 dma_linear, dma_phys, dma_bytes;
    u32 heap_requests, map_requests, ohci_maps;
    u32 probe_grants, probe_frees, heap_frees, heap_drops, publications;
    int short_heap, fail_heap, stale_map, metadata, fail_prepare, fail_clock;
    u32 free_pages, most_pages, refused;    /* Windows' free pages; the largest piece it gives */
    u32 queued;                 /* the initialisation the register window was last asked in, plus 1 */
    int stuck;                  /* what no write puts back: 1 the address, 2 the command */
    int replaced;               /* another function answers once the register is left sized */
    char e9[64];
    unsigned int e9_used, e9_at_publish;
} transfer;

void outb(u16 port, u8 value)
{
#ifndef RDCU_TEST_TRANSFER
    CHECK_ID("no debug port in the normal image", 0);
#endif
    CHECK(port == 0xE9);
    CHECK(transfer.e9_used + 1 < sizeof(transfer.e9));
    transfer.e9[transfer.e9_used++] = (char)value;
}

u32 __cdecl vmm_page_alloc(u32 pages, u32 align, u32 top, u32 flags, u32 *phys, u32 *linear)
{
    CHECK(align == 0);
    if (top) {
        CHECK(top == 0xFFFFFUL && flags == 0x0E && pages && pages <= 4096);
        if (pages > 64)
            return 0;
        ++transfer.probe_grants;
        *phys = *linear = TRANSFER_DMA_PHYS;
        return TRANSFER_PROBE_HANDLE;
    }
    if (transfer.most_pages && pages > transfer.most_pages) {
        ++transfer.refused;
        return 0;
    }
    if (transfer.short_heap && pages == RDHO_HEAP_PAGES + RDHO_HEAP_XHCI_PAGES) {
        ++transfer.heap_requests;
        return 0;
    }
    CHECK_ID("the working memory holds each controller's core", pages == transfer.heap_pages && flags == 0x08);
    ++transfer.heap_requests;
    *phys = 0;
    *linear = transfer.heap_linear;
    return transfer.fail_heap ? 0 : TRANSFER_HEAP_HANDLE;
}

u32 __cdecl rdcu_vmm_free_pages(void)
{
    return transfer.free_pages;
}

void __cdecl vmm_page_free(u32 handle)
{
    if (handle == TRANSFER_PROBE_HANDLE) {
        ++transfer.probe_frees;
    } else {
        CHECK(handle == TRANSFER_HEAP_HANDLE);
        ++transfer.heap_frees;
    }
}

u32 __cdecl vmm_map_phys(u32 phys, u32 bytes)
{
    if (phys == offer->dma_phys) {
        ++transfer.map_requests;
        if (phys != TRANSFER_DMA_PHYS || bytes != RDHO_DMA_BYTES)
            return 0xFFFFFFFFUL;
        if (transfer.stale_map)
            sis_store(0x10000UL + RDCU_LOC_ACTIVE, 0, 4);
        return transfer.map_linear;
    }
    CHECK_ID("no window is mapped outside the helpers", phys == TABLES_PHYS);
    return map_tables(phys, bytes);
}

extern u32 rdcu_window_length(u32 type, u32 bytes);

u32 cpu_save_cli(void)
{
    CHECK(!transfer.cli);
    transfer.cli = 1;
    return 0x202;
}

void cpu_restore(u32 flags)
{
    CHECK(flags == 0x202 && transfer.cli);
    CHECK_ID("the sizing puts the register and the decode back",
             transfer.stuck || (!transfer.bar_open && transfer.command == 2));
    transfer.cli = 0;
}

int rdcv_map_ahead(u32 phys, u32 bytes)
{
    CHECK(!transfer.prepared && phys == TRANSFER_OHCI_PHYS && bytes == transfer.bar_bytes);
    ++transfer.ohci_maps;
    transfer.queued = exec_inits + 1;           /* rdcv_init forgets a window not mapped */
    return 1;
}

int rdcv_prepare(void)
{
    CHECK(!transfer.metadata);
    if (transfer.fail_clock) {
        --transfer.fail_clock;
        return RDCV_ERR_CLOCK;
    }
    transfer.prepared = 1;
    return transfer.fail_prepare ? RDCV_ERR_NOPOOL : RDCV_OK;
}

u32 rdcv_pci_read(u8 bus, u8 dev, u8 fn, u32 offset, int size)
{
    (void)bus; (void)dev; (void)fn;
    CHECK(offset == 4 && size == 2);
    return transfer.command;
}

void rdcv_pci_write(u8 bus, u8 dev, u8 fn, u32 offset, u32 value, int size)
{
    u32 bar = tables.pci[1].bar[0];

    CHECK((bus << 8 | dev << 3 | fn) == tables.pci[1].bdf && transfer.cli);
    if (offset == 4 && size == 2) {
        if (transfer.stuck != 2 || !(value & 3))
            transfer.command = value;
        return;
    }
    CHECK(offset == 0x10 && size == 4);
    CHECK_ID("the register holds the pattern with the decode off", !(transfer.command & 3));
    CHECK(value == 0xFFFFFFFFUL || value == bar);
    if (transfer.stuck != 1 || value != bar)
        transfer.bar_open = value != bar;
}

int rdcu_run_prepare(volatile RDHO_BLOCK *block, const volatile u32 *resident, u32 linear)
{
    CHECK(block == offer && *resident == offer->header.generation);
    CHECK(transfer.metadata && transfer.prepared && linear == transfer.map_linear);
    CHECK_ID("the register window is asked for again after each new initialisation",
             !transfer.ohci_maps || transfer.queued == exec_inits + 1);
    ++transfer.publications;
    transfer.e9_at_publish = transfer.e9_used;
    return 1;
}

/* the NVMe part (rdcuvnvm.h), none of it here */
#include "rdcuvnvm.h"
static void nv_prepare(const volatile RDHO_BLOCK *block) { (void)block; }
static void nv_nothing(void) {}
static int nv_busy(void) { return 0; }
static int nv_stopped(void) { return 1; }
static struct blkdev *nv_disk(unsigned i) { (void)i; return 0; }
static const struct rdcu_vnvm_part nv_none = { nv_prepare, nv_nothing, nv_busy, nv_disk, nv_stopped, nv_nothing };
const struct rdcu_vnvm_part *rdcu_vnvm_get(void) { return &nv_none; }

void rdcu_exec_dma_range(u32 linear, u32 phys, u32 bytes)
{
    transfer.dma_linear = linear;
    transfer.dma_phys = phys;
    transfer.dma_bytes = bytes;
}

int rdcv_dma_shape(void)
{
    return transfer.dma_linear && !(transfer.dma_linear & 4095) &&
           transfer.dma_phys == TRANSFER_DMA_PHYS && transfer.dma_bytes == RDHO_DMA_BYTES;
}

int rdcv_dma_overlaps(u32 linear, u32 bytes)
{
    return linear < transfer.dma_linear + transfer.dma_bytes &&
           transfer.dma_linear < linear + bytes;
}

int rdcv_dma_init(u32 linear, u32 bytes)
{
    CHECK(linear == transfer.heap_linear && bytes == transfer.heap_pages * 4096UL);
    transfer.metadata = 1;
    return 1;
}

void rdcv_heap_drop(void)
{
    ++transfer.heap_drops;
    transfer.metadata = 0;
}

int rdcv_pci_probe(void)
{
    return 1;
}

u32 rdcv_pci_raw(u32 bus, u32 dev, u32 fn, u32 offset)
{
    unsigned int i;

    for (i = 0; i < offer->header.pci_count; ++i) {
        const RDHO_PCI *row = &tables.pci[i];

        if (row->bdf != (bus << 8 | dev << 3 | fn))
            continue;
        switch (offset) {
        case 0:
            if (transfer.replaced && transfer.bar_open) return 0x55551234UL;
            return (u32)row->device << 16 | row->vendor;
        case 8:
            return RDHO_PCI_CLASS(row->type) << 8 | row->revision;
        case 0x2C:
            return (u32)row->subsystem_device << 16 | row->subsystem_vendor;
        default:
            if (transfer.bar_open && offset == 0x10)
                return ~(transfer.bar_bytes - 1);
            CHECK(offset >= 0x10 && offset < 0x28 && !(offset & 3));
            return row->bar[(offset - 0x10) / 4];
        }
    }
    CHECK_ID("PCI read addresses a fixture row", 0);
    return 0;
}

static void transfer_offer(const char *name)
{
    test_case = name;
    memset(&transfer, 0, sizeof(transfer));
    last_log = "";
    startup_reference = DOS_REFERENCE;
    transfer.map_linear = TRANSFER_DMA_LINEAR;
    transfer.heap_linear = TRANSFER_HEAP_LINEAR;
    transfer.command = 2;
    transfer.bar_bytes = 4096;
    transfer.heap_pages = RDHO_HEAP_PAGES;
    fresh_offer(55);
    offer_pci();
    offer->header.pci_count = 2;
    memset(&tables.pci[2], 0, 2 * sizeof(tables.pci[0]));
    tables.pci[0].disposition = RDHO_RELEASED;
    offer->eligible = 1 << 0 | 1 << 1;
    rdcu_offered = tables;
    offer->dma_phys = TRANSFER_DMA_PHYS;
    offer->dma_bytes = RDHO_DMA_BYTES;
}

static void transfer_start(void)
{
    fake_vmm_version = RDCU_TEST_TARGET;
    version_calls = exec_inits = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
}

static int transfer_released(void)
{
    return transfer.heap_frees == 1 && transfer.heap_drops == 1 &&
           !transfer.metadata && !transfer.dma_linear && !transfer.dma_phys &&
           !transfer.dma_bytes && transfer.probe_grants == transfer.probe_frees &&
#ifdef RDCU_TEST_TRANSFER
           transfer.probe_grants;
#else
           !transfer.probe_grants;
#endif
}

static void real_dma_offers(void)
{
    transfer_offer("real DMA size");
    offer->dma_bytes -= 4096;
    CHECK_ID("size rejected before allocation",
             !rdcu_transfer_prepare(offer) && !transfer.heap_requests && !transfer.probe_grants);

    transfer_offer("real DMA alignment");
    ++offer->dma_phys;
    CHECK_ID("unaligned address rejected before allocation",
             !rdcu_transfer_prepare(offer) && !transfer.heap_requests && !transfer.probe_grants);

    transfer_offer("real DMA heap failure");
    transfer.fail_heap = 1;
    CHECK_ID("failed heap allocation bypasses mapping",
             !rdcu_transfer_prepare(offer) && transfer.heap_requests == 1 &&
             !transfer.map_requests && !transfer.heap_frees && !transfer.publications);

    transfer_offer("real DMA drop on decline");
    transfer.fail_prepare = 1;
    CHECK(!rdcu_transfer_prepare(offer) && transfer.ohci_maps == 1 &&
          !transfer.publications);
    rdcu_transfer_drop();
    CHECK_ID("decline releases the fixed heap and range once", transfer_released());

    transfer_offer("real clock check failed twice");
    transfer.fail_clock = 2;
    exec_inits = 0;
    version_calls = 1;                                  /* as in Device_Init */
    CHECK_ID("a clock check failed twice is made a third time",
             rdcu_transfer_prepare(offer) == 1 && exec_inits == 2);
    rdcu_transfer_drop();
    transfer_offer("real clock check failed for good");
    transfer.fail_clock = 4;
    exec_inits = 0;
    version_calls = 1;
    CHECK_ID("and no further", !rdcu_transfer_prepare(offer) && exec_inits == 2 && transfer.fail_clock == 1);
    rdcu_transfer_drop();

    transfer_offer("real address register lost");
    transfer.stuck = 1;
    CHECK_ID("an address register that is not put back is told",
             rdcu_transfer_prepare(offer) == -1 && !transfer.ohci_maps && !transfer.publications);
    CHECK(transfer_released());
    transfer_offer("real command register lost");
    transfer.stuck = 2;
    CHECK_ID("a command register that is not put back is told",
             rdcu_transfer_prepare(offer) == -1 && !transfer.ohci_maps && !transfer.publications);
    CHECK(transfer_released());

    transfer_offer("real DMA map failure");
    transfer.map_linear = 0xFFFFFFFFUL;
    CHECK_ID("failed DMA map is declined",
             !rdcu_transfer_prepare(offer) && transfer.map_requests == 1 && !transfer.publications);
    CHECK(transfer_released());
    CHECK_ID("failed DMA map has no success marker", !strstr(last_log, "DMA OK"));

    transfer_offer("real DMA overlap");
    transfer.map_linear = TRANSFER_HEAP_LINEAR - 4096;
    CHECK_ID("DMA alias overlapping the heap is declined",
             !rdcu_transfer_prepare(offer) && transfer.map_requests == 1 && !transfer.publications);
    CHECK(transfer_released());

    transfer_offer("real OHCI BAR rejection");
    tables.pci[1].bar[0] |= 1;
    rdcu_offered = tables;
    CHECK_ID("OHCI I/O BAR is rejected before MMIO mapping",
             !rdcu_transfer_prepare(offer) && !transfer.ohci_maps && !transfer.publications);
    CHECK(transfer_released());

    transfer_offer("real window size");
    transfer.bar_bytes = 128;
    CHECK_ID("a window smaller than the registers is rejected",
             !rdcu_transfer_prepare(offer) && !transfer.ohci_maps && !transfer.publications);
    CHECK(rdcu_window_length(3, 0x40000UL) == 0x10000UL && rdcu_window_length(3, 0x4000) == 0x4000);
    CHECK(rdcu_window_length(2, 1024) == 1024 && !rdcu_window_length(2, 128) && !rdcu_window_length(0, 4096));
    CHECK(rdcu_window_length(1, 0x10000UL) == 4096 && rdcu_window_length(1, 256) == 256 &&
          !rdcu_window_length(1, 128) && !rdcu_window_length(3, 0x3000));

    transfer_offer("real 64-bit window above 4 GB");
    tables.pci[1].bar[0] |= 4;
    tables.pci[1].bar[1] = 1;
    rdcu_offered = tables;
    CHECK_ID("a window above 4 GB is rejected",
             !rdcu_transfer_prepare(offer) && !transfer.ohci_maps && !transfer.publications);

    transfer_offer("real UHCI BAR rejection");
    tables.pci[0].bar[4] &= ~1UL;
    rdcu_offered = tables;
    CHECK_ID("UHCI memory BAR is rejected",
             !rdcu_transfer_prepare(offer) && !transfer.ohci_maps && !transfer.publications);
    CHECK(transfer_released());

    transfer_offer("real xHCI memory");
    tables.pci[1].type = 3;
    rdcu_offered = tables;
    transfer.heap_pages = RDHO_HEAP_PAGES + RDHO_HEAP_XHCI_PAGES;
    CHECK(rdcu_transfer_prepare(offer) && transfer.publications == 1);
    rdcu_transfer_drop();

    {
        static const struct {
            const char *name;
            u32 free_pages, ownership, most, want, refused;
            int xhci;
        } sizes[] = {
            { "heap small machine", RDHO_HEAP_ROOM_PAGES - 1, 0, 0, RDHO_HEAP_PAGES, 0, 0 },
            { "heap with camera", RDHO_HEAP_ROOM_PAGES, 0, 0, RDHO_HEAP_CAM_PAGES, 0, 0 },
            { "heap camera left out", RDHO_HEAP_ROOM_PAGES, RDHO_SW_NOCAM, 0, RDHO_HEAP_BIG_PAGES, 0, 0 },
            { "heap step down once", RDHO_HEAP_ROOM_PAGES, 0, RDHO_HEAP_BIG_PAGES, RDHO_HEAP_BIG_PAGES, 1, 0 },
            { "heap step down twice", RDHO_HEAP_ROOM_PAGES, 0, RDHO_HEAP_PAGES, RDHO_HEAP_PAGES, 2, 0 },
            { "heap step down without camera", RDHO_HEAP_ROOM_PAGES, RDHO_SW_NOCAM, RDHO_HEAP_PAGES,
              RDHO_HEAP_PAGES, 1, 0 },
            { "heap with xHCI", RDHO_HEAP_ROOM_PAGES, 0, 0, RDHO_HEAP_CAM_PAGES + RDHO_HEAP_XHCI_PAGES, 0, 1 },
            { "heap xHCI step down", RDHO_HEAP_ROOM_PAGES, 0, RDHO_HEAP_PAGES + RDHO_HEAP_XHCI_PAGES,
              RDHO_HEAP_PAGES + RDHO_HEAP_XHCI_PAGES, 2, 1 },
        };
        unsigned i;

        for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
            transfer_offer(sizes[i].name);
            if (sizes[i].xhci)
                tables.pci[1].type = 3;
            tables.settings.ownership = sizes[i].ownership | RDHO_SW_WIN;
            rdcu_offered = tables;
            transfer.free_pages = sizes[i].free_pages;
            transfer.most_pages = sizes[i].most;
            transfer.heap_pages = sizes[i].want;
            CHECK_ID("the working memory's size on this machine",
                     rdcu_transfer_prepare(offer) && transfer.refused == sizes[i].refused &&
                     transfer.heap_requests == 1);
            rdcu_transfer_drop();
        }
        tables.settings.ownership = 0;
    }
    transfer_offer("real dock xHCI does not fit");
    tables.pci[1].type = 3;
    tables.pci[1].reserved[1] = RDHO_ROW_PLUGGED;
    rdcu_offered = tables;
    transfer.short_heap = 1;
    CHECK_ID("the computer's own go on without the dock's memory",
             rdcu_transfer_prepare(offer) && transfer.heap_requests == 2 &&
             (rdcu_offered.pci[1].reserved[1] & 0x80) && transfer.publications == 1);
    CHECK_ID("nothing of a dock left without memory is sized", !transfer.ohci_maps);
    rdcu_transfer_drop();

    transfer_offer("real dock registers not put back");
    tables.pci[1].reserved[1] = RDHO_ROW_PLUGGED;
    rdcu_offered = tables;
    transfer.stuck = 1;
    CHECK_ID("a dock's controller is left out alone, its memory access ended",
             rdcu_transfer_prepare(offer) && transfer.publications == 1 && !transfer.ohci_maps &&
             (rdcu_offered.pci[1].reserved[1] & 0x80) && !(transfer.command & 6));
    rdcu_transfer_drop();

    transfer_offer("real dock replaced while sized");
    tables.pci[1].reserved[1] = RDHO_ROW_PLUGGED;
    rdcu_offered = tables;
    transfer.stuck = 1;
    transfer.replaced = 1;
    CHECK_ID("another function at its place is not written to",
             rdcu_transfer_prepare(offer) && (transfer.command & 6));
    rdcu_transfer_drop();

    transfer_offer("real xHCI left out");       /* Windows does not start it: no memory for it */
    tables.pci[1].type = 3;
    rdcu_offered = tables;
    offer->eligible = 1 << 0;
    CHECK(rdcu_transfer_prepare(offer));
    rdcu_transfer_drop();

    transfer_offer("real DMA probe success");
    transfer_start();
    CHECK_ID("real 3.1 probe publishes and reaches Prepared",
             exec_inits == 1 && transfer.publications == 1 && transfer.ohci_maps == 1 &&
             !transfer.heap_frees && offer->result.phase == RDHO_PREPARED &&
             ownership == RDCU_PREPARED);
#ifdef RDCU_TEST_TRANSFER
    CHECK_ID("DMA success marker follows publication",
             transfer.e9_at_publish > 0 &&
             transfer.e9_used == transfer.e9_at_publish && !strcmp(last_log, "DMA OK\r\n"));
#else
    CHECK_ID("the normal image writes nothing to the debug port", !transfer.e9_used);
#endif
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    CHECK(transfer_released());

    transfer_offer("real DMA failed stale probe");
    transfer.stale_map = 1;
    transfer.map_linear = 0xFFFFFFFFUL;
    transfer_start();
    CHECK_ID("failed stale probe leaves offer Pending",
             transfer.map_requests == 1 && transfer_released() && !transfer.publications &&
             offer->result.phase == RDHO_PENDING && ownership == RDCU_OFF);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
}
#endif

#if defined(RDCU_POLL_CLASSES) && !defined(RDCU_REAL_TRANSFER)
/* The Windows 3.1x image from the offer to its end. */
static void live_offers(void)
{
    test_case = "controllers not prepared";
    fresh_offer(55);
    version_calls = exec_inits = transfer_probes = disk_prepares = inputs = 0;
    run_opens = disk_opens = class_ticks = 0;
    transfer_refused = 1;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("failed preparation declines",
             transfer_probes == 1 && offer->result.phase == RDHO_DECLINED &&
             ownership == RDCU_OFF && !inputs && !disk_prepares);
    CHECK(!offer->result.reason);
    rdcu_vxd_control(INIT_COMPLETE, 0, 0);
    CHECK(!run_opens && !disk_opens && !class_ticks);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);

    test_case = "PCI registers lost in the preparation";
    fresh_offer(55);
    version_calls = exec_inits = transfer_probes = 0;
    transfer_refused = 2;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("the lost registers are told to DOS",
             offer->result.phase == RDHO_DECLINED && offer->result.reason == RDCU_E_FAILED);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    transfer_refused = 0;

    test_case = "stale generation during the preparation";
    fresh_offer(55);
    version_calls = exec_inits = transfer_probes = transfer_drops = 0;
    transfer_stale = 1;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("stale preparation leaves Pending and drops the pool",
             transfer_probes == 1 && transfer_drops == 1 &&
             offer->result.phase == RDHO_PENDING && ownership == RDCU_OFF);
    transfer_stale = 0;
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);

    test_case = "Windows session";
    fresh_offer(55);
    offer_pci();
    offer_units();
    offer_bios();
    version_calls = exec_inits = table_maps = 0;
    ordered_stops = fatal_stops = input_stops = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("input and disks prepared once",
             ownership == RDCU_PREPARED && inputs == 1 && disk_prepares == 1);
    CHECK(prepared_block == offer && disk_block == offer);
    CHECK_ID("the rows are taken from the address the offer gives",
             table_maps == 1 && table_phys == TABLES_PHYS &&
             memcmp(&rdcu_offered, &tables, sizeof(tables)) == 0);
    CHECK(!rdcu_vxd_offer_running());
    offer->result.phase = RDHO_RUNNING;
    CHECK(rdcu_vxd_offer_running());
    rdcu_vxd_control(INIT_COMPLETE, 0, 0);
    CHECK_ID("controllers, disks and input start at Init_Complete",
             run_opens == 1 && disk_opens == 1 && class_ticks == 1);
    rdcu_vxd_control(VM_NOT_EXECUTEABLE, 0, 0x1234);
    CHECK_ID("an ended VM is named to the disks", gone_vm == 0x1234);
    rdcu_vxd_control(SYS_VM_TERMINATE, 0, 0);
    CHECK_ID("the ordered end stops input first",
             ordered_stops == 1 && !fatal_stops && input_stops == 1 && !input_order);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    CHECK_ID("the last message stops at once", ordered_stops == 1 && fatal_stops == 1);
}
#endif

int main(int argc, char **argv)
{
#ifdef RDCU_REAL_SHELL
    CHECK_ID("shell image arguments", argc == 4);
    return real_shell(argv[1], strtoul(argv[2], 0, 0), strtoul(argv[3], 0, 0));
#else
#ifdef RDCU_POLL_CLASSES
    if (argc == 2) {
        FILE *file = fopen(argv[1], "rb");
        CHECK_ID("open DOS settings snapshot", file != NULL);
        fresh_offer(55);
        offer->header.pci_mechanism = 1;
        offer->header.last_bus = 7;
        CHECK_ID("read DOS settings snapshot",
                 fread(&tables.settings, sizeof(tables.settings), 1, file) == 1);
        CHECK_ID("DOS settings snapshot length", fgetc(file) == EOF && !ferror(file));
        fclose(file);
        CHECK_ID("DOS settings snapshot accepted", settings_accepted());
        if (tables.settings.opts & 0x0020u)
            CHECK_ID("real DOS /D overrides the file", tables.settings.log_level == 3);
        return 0;
    }
#endif
    (void)argv;
    CHECK_ID("synthetic model arguments", argc == 1);
#ifdef RDCU_REAL_TRANSFER
    real_dma_offers();
    return 0;
#else
    return synthetic_main();
#endif
#endif
}

int synthetic_main(void)
{
    static const struct {
        unsigned int version;
        unsigned int prepared_on;
    } cases[] = {
        { 0x0000, 0 },
        { 0x02FF, 0 },
        { 0x0300, 0x0300 },
        { 0x0301, 0 },
        { 0x0309, 0 },
        { 0x030A, 0x030A },
        { 0x030B, 0x030A },
        { 0x030C, 0 },
        { 0x0400, 0 }
    };
    unsigned int i, expected, exit_message;
    RDHO_BLOCK expected_offer;

#ifdef RDCU_POLL_CLASSES
    test_case = "PCI eligibility";
    CHECK(pci_eligible(RDHO_RELEASED));
    CHECK(pci_eligible(RDHO_CANDIDATE));
    CHECK(!pci_eligible(RDHO_EXCLUDED));
    CHECK(!pci_eligible(RDHO_LEFT_OFF));
    CHECK(!pci_eligible(RDHO_CANDIDATE + 1));
#endif
    test_case = "VMM version";
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fake_vmm_version = cases[i].version;
        version_calls = 0;
        exec_inits = 0;
        fresh_offer(i + 1);
        if (i % 2 == 0) {
            offer_pci();
            offer_units();
            offer_bios();
        }
        memcpy(&expected_offer, offer, sizeof(expected_offer));
        CHECK(version_matches(fake_vmm_version) == (cases[i].prepared_on == RDCU_TEST_TARGET));
        expected = cases[i].prepared_on == RDCU_TEST_TARGET ? RDCU_PREPARED : RDCU_OFF;
        expected_offer.result.phase = expected == RDCU_PREPARED ? RDHO_PREPARED : RDHO_DECLINED;
        ownership = POISON;
        rdcu_vxd_control(DEVICE_INIT, DOS_REFERENCE, 0);
        rdcu_vxd_control(INIT_COMPLETE, 0, 0);
        rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
        rdcu_vxd_control(SYS_VM_TERMINATE, 0, 0);
        rdcu_vxd_control(0xFF, 0, 0);
        CHECK(ownership == POISON && version_calls == 0);

        rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
        CHECK(ownership == RDCU_OFF && version_calls == 0);
        rdcu_vxd_control(DEVICE_INIT, 0, 0);
        CHECK_ID("device init checks version", ownership == expected && version_calls == 1);
        rdcu_vxd_control(DEVICE_INIT, DOS_REFERENCE, 0);
        rdcu_vxd_control(INIT_COMPLETE, 0, 0);
        CHECK_ID("repeated init keeps version", ownership == expected && version_calls == 1);
        CHECK(exec_inits == (expected == RDCU_PREPARED));
        CHECK_ID("the answer is the phase alone", memcmp(offer, &expected_offer, sizeof(*offer)) == 0);

        exit_message = i % 2 ? SYS_VM_TERMINATE : SYSTEM_EXIT;
        rdcu_vxd_control(exit_message, 0, 0);
        rdcu_vxd_control(exit_message, 0, 0);
        rdcu_vxd_control(DEVICE_INIT, DOS_REFERENCE, 0);
        CHECK(ownership == RDCU_OFF && version_calls == 1);
    }
    test_case = "wrong image for offer";
    version_calls = 0;
    fresh_offer(55);
    offer->header.target ^= 3;
    fake_vmm_version = RDCU_TEST_TARGET;
    memcpy(&expected_offer, offer, sizeof(expected_offer));
    expected_offer.result.phase = RDHO_DECLINED;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("only phase changes on wrong target",
             ownership == RDCU_OFF && memcmp(offer, &expected_offer, sizeof(*offer)) == 0);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    {
        RDCU_MOUSE_OFFER candidate = {0};
        test_case = "mouse span boundaries";
        fresh_offer(55);
        offer->header.mouse.segment = 0;
        offer->header.mouse.offset = RDHO_LOW;
        CHECK_ID("mouse at low limit", rdcu_mouse_offer_prepare(&candidate, offer->header.mouse.segment,
                                          offer->header.mouse.offset, offer->header.mouse_size,
                                          DOS_LINEAR, RDHO_SIZE, (RDCU_UPTR)dos_memory,
                                          offer->header.generation, RDHO_LOW, RDHO_HIGH));
        offer->header.mouse.segment = 0x9000;
        offer->header.mouse.offset = 0xFFF0;
        CHECK_ID("mouse at high limit", rdcu_mouse_offer_prepare(&candidate, offer->header.mouse.segment,
                                          offer->header.mouse.offset, offer->header.mouse_size,
                                          DOS_LINEAR, RDHO_SIZE, (RDCU_UPTR)dos_memory,
                                          offer->header.generation, RDHO_LOW, RDHO_HIGH));
        offer->header.mouse.segment = 0x1000;
        offer->header.mouse.offset = (DOS_REFERENCE & 0xFFFF) - RDHO_MOUSE_SIZE;
        CHECK_ID("mouse ends at offer start", rdcu_mouse_offer_prepare(&candidate, offer->header.mouse.segment,
                                          offer->header.mouse.offset, offer->header.mouse_size,
                                          DOS_LINEAR, RDHO_SIZE, (RDCU_UPTR)dos_memory,
                                          offer->header.generation, RDHO_LOW, RDHO_HIGH));
        offer->header.mouse.offset = (DOS_REFERENCE & 0xFFFF) + RDHO_SIZE;
        CHECK_ID("mouse starts at offer end", rdcu_mouse_offer_prepare(&candidate, offer->header.mouse.segment,
                                          offer->header.mouse.offset, offer->header.mouse_size,
                                          DOS_LINEAR, RDHO_SIZE, (RDCU_UPTR)dos_memory,
                                          offer->header.generation, RDHO_LOW, RDHO_HIGH));
    }

    for (i = 0; i < 2; ++i) {
        unsigned int withdrawal = i ? SYSTEM_EXIT : SYS_VM_TERMINATE;
        RDCU_MOUSE_BLOCK *resident = (RDCU_MOUSE_BLOCK *)(dos_memory + 0x10100);

        test_case = "Device_Init retains the validated mouse alias and generation";
        fresh_offer(55);
        version_calls = 0;
        resident->dx = 5;
        rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
        rdcu_vxd_control(DEVICE_INIT, 0, 0);
        rdcu_vxd_control(INIT_COMPLETE, 0, 0);
        CHECK(mouse_offer.phase == OFFER_PREPARED && mouse_offer.resident == resident &&
              mouse_offer.generation == 55 && !mouse_offer.route.block && resident->dx == 5);

        /* The production startup gate only reaches Prepared in this build. */
        rdcu_mouse_offer_run(&mouse_offer);
        CHECK(mouse_offer.route.block == resident && mouse_offer.route.generation == 55);
        resident->dx = 10;
        test_case = i ? "System exit revokes the mouse offer" : "System VM withdrawal revokes the mouse offer";
        rdcu_vxd_control(withdrawal, 0, 0);
        CHECK(mouse_offer.phase == OFFER_PENDING && !mouse_offer.resident &&
              !mouse_offer.generation && !mouse_offer.route.block &&
              !mouse_offer.route.generation && !resident->dx);
    }
    invalid_offers();
#ifdef RDCU_POLL_CLASSES
    merged_settings();
#endif

    test_case = "wrong resident segment";
    fresh_offer(55);
    CHECK(!valid_resident_extent(offer, DOS_REFERENCE + 0x10000UL, DOS_LINEAR));

    test_case = "extent beyond 1 MB";
    fresh_offer(55);
    offer->resident_segment = 0xFFFF;
    offer->header.mouse.segment = 0xFFFF;
    offer->header.mouse.offset = RDHO_SIZE;
    CHECK(!valid_resident_extent(offer, 0xFFFF0000UL, 0xFFFF0UL));

    /* Another layout's result may be elsewhere: nothing of it is written. */
    test_case = "earlier layout";
    fresh_offer(55);
    --offer->header.version;
    check_invalid(DOS_REFERENCE, 1);

    test_case = "stale package declined";
    version_calls = 0;
    fresh_offer(55);
    offer->header.package[RDHO_PACKAGE_SIZE - 1] ^= 1;
    memcpy(&expected_offer, offer, sizeof(expected_offer));
    expected_offer.result.phase = RDHO_DECLINED;
    exec_inits = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("only phase changes on stale package",
             ownership == RDCU_OFF && exec_inits == 0 &&
             memcmp(offer, &expected_offer, sizeof(*offer)) == 0);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);

    test_case = "complete settings with an excluded row preserved";
    fresh_offer(55);
    offer_pci();
    tables.settings.opts |= RDHO_OPT_NOUHCI >> 1;
    tables.settings.entries[RDCU_SET_OHCI_OUT_PACKETS].state = RDHO_SETTING_EXCLUDED;
    tables.pci[1].disposition = RDHO_EXCLUDED;
    offer->eligible = 1 << 3;
    memcpy(&expected_offer, offer, sizeof(expected_offer));
    expected_offer.result.phase = RDHO_PREPARED;
    version_calls = exec_inits = 0;
    rdcu_vxd_control(SYS_CRITICAL_INIT, DOS_REFERENCE, 0);
    rdcu_vxd_control(DEVICE_INIT, 0, 0);
    CHECK_ID("a valid offer prepares and starts the executor", ownership == RDCU_PREPARED && exec_inits == 1);
    CHECK(memcmp(offer, &expected_offer, sizeof(*offer)) == 0);
    rdcu_vxd_control(SYSTEM_EXIT, 0, 0);
    startup_declarations();
#if defined(RDCU_POLL_CLASSES) && !defined(RDCU_REAL_TRANSFER)
    live_offers();
#endif
#ifdef RDCU_WIN386_INPUT
    mouse_pm_lifetime();
#endif
    printf("VxD control model (VMM target %04X): %u versions and invalid offers passed\n",
           RDCU_TEST_TARGET, (unsigned)(sizeof(cases) / sizeof(cases[0])));
    return 0;
}
