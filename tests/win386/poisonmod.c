/* Host model of the test-only E4 probe, design record 0010, section 20.9 (task 7.9-R).
 * Includes src/win386/rdcupsn.c from the include path, so that each altered copy of it
 * is built in its place, and drives it as src/win386/rdcuent.asm's Control does: the
 * count before the BSS clear, the probe after it, the skip before each dispatch and the
 * fill after it. The E9h bytes are captured as the rig reads them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

static char port_text[1024];
static unsigned int port_bytes;
static int port_other;

static void outb(u16 port, u8 value)
{
    if (port != 0xE9) {
        port_other = 1;
        return;
    }
    if (port_bytes + 1 < sizeof(port_text))
        port_text[port_bytes++] = (char)value;
    port_text[port_bytes] = 0;
}

#define __cdecl
#define RDCU_VXD_POISON
#define RDCU_POISON_HOST
#include "rdcupsn.c"

#define BSS_DWORDS 64u
#define SYS_CRITICAL_INIT 0u
#define DEVICE_INIT 1u
#define INIT_COMPLETE 2u
#define SYS_VM_TERMINATE 4u
#define SYSTEM_EXIT 5u
#define SYS_CRITICAL_EXIT 6u

/* The linked BSS, with a guard dword on each side the probe must never touch. */
static u32 memory[BSS_DWORDS + 2];
static u32 *const bss = memory + 1;
static unsigned int dispatched[8];
static const char *test_case = "";

static void fail(const char *name, int line)
{
    fprintf(stderr, "FAIL %s\n", name);
    fprintf(stderr, "  case %s, line %d, port text: %s\n", test_case, line, port_text);
    exit(1);
}

#define CHECK(name, condition) do { if (!(condition)) fail(name, __LINE__); } while (0)

static u32 leave;                       /* what a clear that is too narrow leaves in one dword */

/* Control in src/win386/rdcuent.asm with the poison steps. */
static void control(unsigned int message)
{
    if (message == SYS_CRITICAL_INIT) {
        u32 before = rdcu_poison_count(bss, bss + BSS_DWORDS);
        unsigned int i;

        for (i = 0; i < BSS_DWORDS; ++i)
            bss[i] = 0;
        bss[5] = leave;
        rdcu_poison_probe(bss, bss + BSS_DWORDS, before);
    }
    if (rdcu_poison_skip())
        return;
    ++dispatched[message & 7];
    rdcu_poison_fill(message, bss, bss + BSS_DWORDS);
}

static void reset_port(void)
{
    port_bytes = 0;
    port_text[0] = 0;
}

/* One Windows session: the start, then the exit, as VMM sends the messages. */
static void session(void)
{
    memset(dispatched, 0, sizeof(dispatched));
    control(SYS_CRITICAL_INIT);
    control(DEVICE_INIT);
    control(INIT_COMPLETE);
    control(SYS_VM_TERMINATE);
    control(SYSTEM_EXIT);
    control(SYS_CRITICAL_EXIT);
}

static int all(u32 value)
{
    unsigned int i;

    for (i = 0; i < BSS_DWORDS; ++i)
        if (bss[i] != value)
            return 0;
    return 1;
}

static int guards(void)
{
    return memory[0] == 0xA5A5A5A5UL && memory[BSS_DWORDS + 1] == 0xA5A5A5A5UL;
}

int main(void)
{
    char expected[256];
    unsigned int i;

    memory[0] = memory[BSS_DWORDS + 1] = 0xA5A5A5A5UL;

    test_case = "first start";
    for (i = 0; i < BSS_DWORDS; ++i)
        bss[i] = 0x12345678UL;
    reset_port();
    session();
    CHECK("first start reports no pattern before the clear",
          strncmp(port_text, "RDCUVXD: Z 00000000 00000000 00000040 00000000 00000000\r\n", 57) == 0);
    CHECK("exit fills every BSS dword", all(RDCU_POISON_WORD) && guards());
    CHECK("exit reports the dwords filled",
          strcmp(port_text + 57, "RDCUVXD: F 00000040\r\n") == 0);
    CHECK("each message of the session reaches the dispatch once",
          dispatched[SYS_CRITICAL_INIT] == 1 && dispatched[DEVICE_INIT] == 1 &&
          dispatched[INIT_COMPLETE] == 1 && dispatched[SYS_VM_TERMINATE] == 1 &&
          dispatched[SYSTEM_EXIT] == 1);
    CHECK("no C dispatch after the fill", dispatched[SYS_CRITICAL_EXIT] == 0);
    CHECK("only the debug port is written", !port_other);

    test_case = "second start, initialized data from the file";
    poison_state = POISON_CLEAN;        /* the loader writes the file-backed data again */
    reset_port();
    control(SYS_CRITICAL_INIT);
    CHECK("second start reports the pattern found before the clear",
          strcmp(port_text, "RDCUVXD: Z 00000040 00000000 00000040 00000000 00000000\r\n") == 0);
    CHECK("the clear leaves no pattern", all(0) && guards());
    CHECK("the second start reaches the dispatch", dispatched[SYS_CRITICAL_INIT] == 2);
    control(SYSTEM_EXIT);

    test_case = "second start, initialized data kept";
    bss[3] = bss[7] = 0;                /* a session that changed part of its BSS late */
    reset_port();
    memset(dispatched, 0, sizeof(dispatched));
    control(SYS_CRITICAL_INIT);
    sprintf(expected, "RDCUVXD: Z %08lX 00000000 00000040 00000001 00000000\r\n", (unsigned long)(BSS_DWORDS - 2));
    CHECK("stale state is reported", strcmp(port_text, expected) == 0);
    CHECK("stale state still lets the critical init through", dispatched[SYS_CRITICAL_INIT] == 1);
    CHECK("the probe resets the state", poison_state == POISON_CLEAN && dispatched[SYS_CRITICAL_INIT] == 1);
    control(DEVICE_INIT);
    CHECK("the probe resets the state", dispatched[DEVICE_INIT] == 1);

    test_case = "a clear that leaves a part of a dword";
    leave = RDCU_POISON_WORD & 0xFFFF0000UL;
    reset_port();
    control(SYS_CRITICAL_INIT);
    CHECK("what is left of the pattern is counted",
          strcmp(port_text, "RDCUVXD: Z 00000000 00000000 00000040 00000000 00000001\r\n") == 0);
    leave = bss[5] = 0;

    test_case = "no exit";
    reset_port();
    control(SYS_VM_TERMINATE);
    control(SYS_CRITICAL_EXIT);
    CHECK("only System_Exit fills", all(0) && port_bytes == 0 && poison_state == POISON_CLEAN);

    printf("poisonmod: E4 probe model passed\n");
    return 0;
}
