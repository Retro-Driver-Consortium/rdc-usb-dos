/* bsmodel.c - DOS INIT's conventional BIOS buffer (record 0002, section 4.49). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "rdcucpu.h"
#include "rdcutest.h"

static char line[256], prior[256];
static unsigned logs, checks, failures;

static void kprintf(const char *fmt, ...)
{
    va_list args;
    strcpy(prior, line);
    va_start(args, fmt);
    vsprintf(line, fmt, args);
    va_end(args);
    ++logs;
}

#include <rdcubscr.c>

static u8 low[0x110000UL];
static struct rdcu_biosin in;
static unsigned ss, sp, ip, cs, bx, packet;

static void check(int ok, const char *name)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", name);
    }
}

static void word(u32 addr, unsigned val)
{
    low[addr] = (u8)val;
    low[addr + 1] = (u8)(val >> 8);
}

static void mcb(unsigned at, unsigned mark, unsigned owner, unsigned len)
{
    u32 addr = (u32)at << 4;
    low[addr] = (u8)mark;
    word(addr + 1, owner);
    word(addr + 3, len);
}

static void block(unsigned at, unsigned mark, unsigned owner, unsigned end)
{
    mcb(at, mark, owner, end - at - 1);
}

static void vec(unsigned n, unsigned seg, unsigned off)
{
    word(n * 4, off);
    word(n * 4 + 2, seg);
}

static void setup(void)
{
    memset(low, 0, sizeof low);
    memset(&in, 0, sizeof in);
    logs = 0;
    line[0] = 0;
    sp = ip = bx = 0;
    in.scratch_ss_slot = 0x10;
    in.scratch_sp_slot = 0x12;
    in.scratch_req_slot = 0x14;
    in.scratch_op = RDCU_BS_HIGH;
    in.scratch_first = 0x100;
    ss = 0x9700;
    cs = 0x9800;
    packet = 0x9900;
}

static void freedos(void)
{
    setup();
    block(0x100, 'M', 0x60, 0x401);
    block(0x401, 'M', 8, 0x901);
    block(0x901, 'M', 0, 0xA000);
    vec(0x10, 0xC000, 3);
    vec(0x13, 0xF000, 0xE000);
    vec(0x1C, 0x70, 0x123);
    vec(0x21, 0x60, 0x456);
}

static void msdos(void)
{
    setup();
    in.scratch_first = 0x25B;
    ss = 0x8E81;
    cs = 0x935F;
    packet = 0x8EB7;
    block(0x25B, 'M', 0x8E71, 0x9FFF);
    block(0x9FFF, 'M', 8, 0xD000);
}

static unsigned run_scratch(void)
{
    u32 shell = 0xA0000UL, frame = (u32)ss << 4;
    if (in.scratch_op == RDCU_BS_HIGH) {
        word(shell + in.scratch_ss_slot, ss);
        word(shell + in.scratch_sp_slot, sp);
        word(shell + in.scratch_req_slot, bx);
        word(shell + in.scratch_req_slot + 2, packet);
        word(frame + (u16)(sp + 2), ip);
        word(frame + (u16)(sp + 4), cs);
    }
    return bios_scratch(&in, low, shell);
}

static void expect(unsigned seg, const char *reason, const char *name)
{
    char want[128];
    unsigned result = run_scratch();
    if (reason) {
        sprintf(want, "BIOS sector buffer own (%s)\n", reason);
        check(result == seg && logs == 1 && strcmp(line, want) == 0, name);
    } else {
        check(result == seg && logs == 0, name);
    }
}

static void no_room(const char *details, const char *blocks, const char *name)
{
    char want[256];
    unsigned result = run_scratch();
    sprintf(want, "BIOS sector buffer own (no room) %s\n", details);
    check(result == 0 && logs == 2 && strcmp(prior, want) == 0, name);
    sprintf(want, "BIOS sector buffer MCBs%s\n", blocks);
    check(strcmp(line, want) == 0, "no room MCB dump");
}

static const char free_blocks[] = " 0100:0401:1 0401:0901:1 0901:a000:0";

int main(void)
{
    unsigned n;
    freedos();
    expect(0x95E0, 0, "FreeDOS MCB link at A000h with DOS and BIOS vectors");
    freedos();
    block(0x901, 'M', 0, 0x9FBF);
    block(0x9FBF, 'M', 8, 0xD000);
    expect(0x95E0, 0, "FreeDOS linked UMBs preserve the conventional candidate");
    logs = 0;
    block(0x9FBF, 'Z', 8, 0xD000);
    expect(0, "MCB chain: past top at 9fbf", "terminal block cannot bridge to upper memory");

    freedos();
    ss = cs = packet = 0;
    /* Leave room below A000h for an erroneous candidate in the link. */
    block(0x901, 'M', 0, 0x9E00);
    block(0x9E00, 'M', 0, 0xD000);
    expect(0x9DE0, 0, "owner-zero link cannot supply a candidate");

    setup();
    in.scratch_first = 0x200;
    block(0x200, 'M', 8, 0x700);
    block(0x700, 'M', 8, 0x1900);
    block(0x1900, 'Z', 0, 0x9F00);
    expect(0x95E0, 0, "MS-DOS terminal MCB");

    freedos();
    vec(0x30, 0x1C10, 0xD09A); /* CALL FAR opcode at 0000:00C0 */
    vec(0x31, 0x95F0, 0x001C);
    expect(0x95E0, 0, "CP/M slots leave the free candidate unchanged");

    freedos();
    expect(0x95E0, 0, "selection before late CP/M bytes in the free case");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(0x30, 0x1C10, 0xD09A);
    vec(0x31, 0x95F0, 0x001C);
    check(run_scratch() == 0x95E0 && logs == 1 &&
          strcmp(line, "BIOS sector buffer conv at 95e0\n") == 0,
          "CP/M slots leave the free recheck unchanged");

    msdos();
    vec(0x30, 0x1C10, 0xD09A);
    vec(0x31, 0x8000, 0x001C);
    expect(0x8D61, 0, "CP/M slots leave the tail candidate unchanged");

    msdos();
    expect(0x8D61, 0, "selection before late CP/M bytes in the tail case");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(0x30, 0x1C10, 0xD09A);
    vec(0x31, 0x8000, 0x001C);
    check(run_scratch() == 0x8D61 && logs == 1 &&
          strcmp(line, "BIOS sector buffer conv at 8d61 (tail) ivt=100@0000:0000 owner=8e71 ownerok=1\n") == 0,
          "CP/M slots leave the tail recheck unchanged");

    msdos();
    vec(8, 0x1C10, 1);
    expect(0x8D61, 0, "MS-DOS 6.22 tail stays above the low handler");
    in.scratch_op = RDCU_BS_RECHECK;
    check(run_scratch() == 0x8D61 && logs == 1 &&
          strcmp(line, "BIOS sector buffer conv at 8d61 (tail) ivt=08@1c10:0001 owner=8e71 ownerok=1\n") == 0,
          "tail limiting vector logged on accepted recheck");
    vec(9, 0x7D60, 0xF);
    check(run_scratch() == 0x8D61 && logs == 1, "new vector outside tail reach");
    logs = 0;
    vec(255, 0x8D70, 1);
    expect(0, "vector changed", "new vector in the sector retires the candidate");
    vec(255, 0, 0);
    check(run_scratch() == 0 && logs == 1, "tail recheck refusal retires candidate");

    msdos();
    packet = 0x1320;
    vec(8, 0x300, 0);
    no_room("mcb=025b n=1 ss=8e81 ret=935f pkt=1320 ceil=1320/1220/1220 ivt=08@0300:0000"
            " owner=8e71 ownerok=1 tail=025b:9fff why=gap<1000h tried=1 targets=1 below=08@0300:0000 gap=f000 bytes",
            " 025b:9fff:1", "bottom guard vector within 64 KB refuses the tail");

    msdos();
    packet = 0x1320;
    expect(0x1200, 0, "selection before bottom guard hook");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(8, 0x300, 0);
    expect(0, "vector changed", "new bottom guard vector retires the candidate");
    vec(8, 0, 0);
    check(run_scratch() == 0 && logs == 1, "bottom guard refusal keeps candidate retired");

    msdos();
    vec(8, 0x7D61, 1);
    expect(0x8D61, 0, "existing vector exactly 64 KB below tail candidate");
    in.scratch_op = RDCU_BS_RECHECK;
    check(run_scratch() == 0x8D61, "unchanged 64 KB boundary vector is accepted");
    logs = 0;
    vec(8, 0x7D60, 0x11);
    expect(0, "vector changed", "changed target at the 64 KB boundary retires the candidate");

    msdos();
    expect(0x8D61, 0, "selection before low tail hook");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(13, 0x7D60, 0x20);
    expect(0, "vector changed", "new vector reaches near tail from a lower segment");

    msdos();
    expect(0x8D61, 0, "selection before loader hook");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(0x13, 0x8D60, 0x210);
    expect(0, "vector changed", "new loader-side handler segment covers sector");

    msdos();
    vec(7, 0x7000, 1);
    vec(8, 0x7D62, 1);
    vec(9, 0x7D63, 0);
    no_room("mcb=025b n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8d81 ivt=08@7d62:0001"
            " owner=8e71 ownerok=1 tail=025b:9fff why=gap<1000h tried=1 targets=3 below=09@7d63:0000 gap=ffe0 bytes",
            " 025b:9fff:1", "low vector within 64 KB refuses the tail");

    msdos();
    in.scratch_first = 0x8C61;
    block(0x8C61, 'M', 0x8E71, 0x9FFF);
    no_room("mcb=8c61 n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8d81 ivt=100@0000:0000"
            " owner=8e71 ownerok=1 tail=8c61:9fff why=ceiling tried=1 targets=0 below=100@0000:0000 gap=0 bytes",
            " 8c61:9fff:1", "owned tail one paragraph short of the bottom guard and sector");

    msdos();
    in.scratch_first = 0x7E00;
    block(0x7E00, 'M', 0x8E71, 0x9FFF);
    vec(0x13, 0x7E00, 0xF620);
    no_room("mcb=7e00 n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/7e00 ivt=13@7e00:f620"
            " owner=8e71 ownerok=1 tail=7e00:9fff why=ivt-ceiling tried=1 targets=1 below=100@0000:0000 gap=0 bytes",
            " 7e00:9fff:1", "tail vector lowers ceiling below the bottom guard and sector");

    msdos();
    vec(0x13, 0x8C80, 0x1000);
    expect(0x8C60, 0, "loader vector lowers ceiling to handler segment");
    in.scratch_op = RDCU_BS_RECHECK;
    check(run_scratch() == 0x8C60 && logs == 1 &&
          strcmp(line, "BIOS sector buffer conv at 8c60 (tail) ivt=13@8c80:1000 owner=8e71 ownerok=1\n") == 0,
          "lowering vector logged on tail success");

    msdos();
    vec(0x13, 0x8C80, 0x1000);
    vec(8, 0x7D00, 1);
    no_room("mcb=025b n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8c80 ivt=08@7d00:0001"
            " owner=8e71 ownerok=1 tail=025b:9fff why=gap<1000h tried=1 targets=2 below=08@7d00:0001 gap=f5ff bytes",
            " 025b:9fff:1", "low vector distance is checked against the lowered candidate");

    msdos();
    ss = 0xA200;
    cs = packet = 0;
    block(0x25B, 'M', 0xA1F0, 0x9FFF);
    expect(0x9FDF, 0, "tail candidate capped at block end");

    msdos();
    block(0x25B, 'M', 8, 0x9FFF);
    no_room("mcb=025b n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8d81 ivt=100@0000:0000"
            " owner=0008 ownerok=0 tail=025b:9fff why=owner tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 025b:9fff:1", "DOS owner 0008h alone is insufficient");

    msdos();
    block(0x25B, 'M', 0x8D80, 0x9FFF);
    no_room("mcb=025b n=1 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8d81 ivt=100@0000:0000"
            " owner=8d80 ownerok=0 tail=025b:9fff why=owner tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 025b:9fff:1", "owner more than 100h below INIT SS refuses tail");
    msdos();
    block(0x25B, 'M', 0x8E82, 0x9FFF);
    check(run_scratch() == 0, "owner above INIT SS refuses tail");
    msdos();
    block(0x25B, 'M', 0x8D81, 0x9FFF);
    expect(0x8D61, 0, "owner exactly 100h below INIT SS");
    msdos();
    block(0x25B, 'M', 0x8E81, 0x9FFF);
    expect(0x8D61, 0, "owner equal to INIT SS");

    msdos();
    ss = 0x70;
    block(0x25B, 'M', 0x9350, 0x9FFF);
    no_room("mcb=025b n=1 ss=0000 ret=935f pkt=8eb7 ceil=8eb7/8db7/8db7 ivt=100@0000:0000"
            " owner=9350 ownerok=0 tail=025b:9fff why=owner tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 025b:9fff:1", "low INIT SS refuses tail even with return near the owner");
    msdos();
    ss = 0x70;
    sp = 0xE010;
    block(0x25B, 'M', 0x9350, 0x9FFF);
    check(run_scratch() == 0, "low INIT SS refuses tail even with SP in the arena");
    msdos();
    ss = cs = 0x240;
    block(0x25B, 'M', 0x230, 0x9FFF);
    check(run_scratch() == 0, "SS and return below first MCB refuse tail");

    msdos();
    block(0x25B, 'M', 0x8E71, 0x1000);
    block(0x1000, 'M', 0x8E71, 0x9FFF);
    no_room("mcb=025b n=2 ss=8e81 ret=935f pkt=8eb7 ceil=8e81/8d81/8d81 ivt=100@0000:0000"
            " owner=8e71 ownerok=0 tail=1000:9fff why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 025b:1000:1 1000:9fff:1", "two owned blocks refuse tail fallback");

    msdos();
    block(0x25B, 'M', 0, 0x2000);
    block(0x2000, 'M', 8, 0x9FFF);
    vec(0x13, 0x3200, 1);
    expect(0x1FE0, 0, "free block takes precedence over the owned tail");

    freedos(); ss = 0x7200;
    expect(0x70E0, 0, "stack and loader guard");
    freedos(); cs = 0x7300;
    expect(0x71E0, 0, "far return CS through conventional top");
    freedos(); packet = 0x7400;
    expect(0x72E0, 0, "request packet segment");
    freedos(); cs = 0x70;
    expect(0x95E0, 0, "FreeDOS low far return");
    freedos(); cs = 0xFFFF; ss = 0x70;
    expect(0x97E0, 0, "FreeDOS HMA far return with a low stack");
    freedos(); packet = 0x70;
    expect(0x95E0, 0, "low request packet");
    freedos(); vec(8, 0x70, 0xA000);
    no_room("mcb=0100 n=3 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/0100 ivt=08@0070:a000"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "vector from below the first MCB enters free memory");
    check(scratch_vectors(low, in.scratch_first, 0x9600, 0, 0, 0) == in.scratch_first,
          "vector from below the first MCB clamps the ceiling to the first MCB");
    freedos(); vec(8, 0x850, 0x3000);
    no_room("mcb=0100 n=3 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/0850 ivt=08@0850:3000"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "vector from owned payload enters free memory");
    freedos(); vec(0x13, 0x9000, 0x0800);
    expect(0x8FE0, 0, "INT 13h in free memory keeps its whole segment clear");
    freedos(); ss = 0x7200; sp = 0x1000;
    expect(0x70E0, 0, "whole stack segment below SP");
    freedos(); ss = 0x70; sp = 0x4000;
    no_room("mcb=0100 n=3 ss=0470 ret=9800 pkt=9900 ceil=0470/0370/0370 ivt=100@0000:0000"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "low SS with SP in the arena");
    freedos(); cs = 0x70; ip = 0x4000;
    no_room("mcb=0100 n=3 ss=9700 ret=0470 pkt=9900 ceil=0470/0370/0370 ivt=100@0000:0000"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "low CS with IP in the arena");
    freedos(); packet = 0x70; bx = 0x4000;
    no_room("mcb=0100 n=3 ss=9700 ret=9800 pkt=0470 ceil=0470/0370/0370 ivt=100@0000:0000"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "low ES with BX in the arena");
    freedos(); cs = 0xFFFF; ip = 0x1010;
    expect(0x95E0, 0, "return above one megabyte does not wrap");
    freedos(); vec(8, 0x500, 1);
    expect(0x95E0, 0, "vector in owned payload ignored");
    freedos(); vec(255, 0x6F00, 1);
    expect(0x6EE0, 0, "last vector in free block lowers ceiling");
    freedos(); vec(8, 0, 1);
    expect(0x95E0, 0, "segment zero with nonzero offset is below chain");
    freedos(); vec(8, 0x401, 1);
    no_room("mcb=0100 n=3 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/0401 ivt=08@0401:0001"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "MCB header is outside its owned payload");
    freedos(); vec(8, in.scratch_first, 1);
    no_room("mcb=0100 n=3 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/0100 ivt=08@0100:0001"
            " owner=0000 ownerok=0 tail=0901:a000 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "vector exactly at first MCB lowers ceiling");
    setup(); block(0x100, 'Z', 0, 0x9400); vec(19, 0x9500, 1);
    expect(0x93E0, 0, "candidate stays inside last MCB");
    check(scratch_vectors(low, in.scratch_first, 0x9600, 0, 0, 0) == 0x9500,
          "vector beyond last MCB lowers ceiling");

    setup(); block(0x100, 'Z', 0, 0x221);
    expect(0x201, 0, "4 KB low guard exact fit");
    setup(); block(0x100, 'Z', 0, 0x220);
    no_room("mcb=0100 n=1 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/9600 ivt=100@0000:0000"
            " owner=0000 ownerok=0 tail=0100:0220 why=owner tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 0100:0220:0", "4 KB low guard one paragraph short");
    setup(); block(0x100, 'M', 8, 0x9300);
    block(0x9300, 'Z', 8, 0x9700);
    no_room("mcb=0100 n=2 ss=9700 ret=9800 pkt=9900 ceil=9700/9600/9600 ivt=100@0000:0000"
            " owner=0008 ownerok=0 tail=9300:9700 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 0100:9300:1 9300:9700:1", "multiple owned blocks are ineligible");
    freedos(); cs = 0x100;
    no_room("mcb=0100 n=3 ss=9700 ret=0100 pkt=9900 ceil=0100/0000/0000 ivt=100@0000:0000"
            " owner=0000 ownerok=0 tail=0901:a000 why=ceiling tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            free_blocks, "loader guard cannot wrap");

    setup(); ss = 0xF000; in.scratch_first = 0x9000;
    for (n = 0; n < 12; ++n) mcb(0x9000 + n, 'M', 8, 0);
    block(0x900C, 'Z', 8, 0x9300);
    vec(1, 0x9500, 0x11);
    vec(255, 0x9400, 0x22);
    no_room("mcb=9000 n=d ss=0000 ret=9800 pkt=9900 ceil=9800/9700/9400 ivt=ff@9400:0022"
            " owner=0008 ownerok=0 tail=900c:9300 why=count!=1 tried=0 targets=0 below=100@0000:0000 gap=0 bytes",
            " 9001:9002:1 9002:9003:1 9003:9004:1 9004:9005:1 9005:9006:1 9006:9007:1"
            " 9007:9008:1 9008:9009:1 9009:900a:1 900a:900b:1 900b:900c:1 900c:9300:1",
            "last lowering vector and last twelve MCBs");

    setup();
    block(0x100, 'M', 0, 0x9500);
    block(0x9500, 'X', 8, 0x9600);
    block(0x9600, 'Z', 8, 0x9700);
    expect(0, "MCB chain: bad mark at 9500", "bad signature after usable space");
    freedos(); mcb(0x901, 'Z', 0, 0xFFFF);
    expect(0, "MCB chain: not increasing at 0901", "non-increasing next");
    freedos(); mcb(0x901, 'Z', 0, 0x9700);
    expect(0, "MCB chain: past top at 0901", "end above A000h");
    freedos(); mcb(0x901, 'Z', 0, 0xF6FE);
    expect(0, "MCB chain: not increasing at 0901", "end wrapped to zero");
    freedos(); mcb(0x901, 'Z', 0, 0xF700);
    expect(0, "MCB chain: not increasing at 0901", "end wrapped below header");
    freedos(); mcb(0x901, 'M', 0, 0xFFFF);
    expect(0, "MCB chain: not increasing at 0901", "non-increasing M block");

    setup(); in.scratch_first = 0x1000;
    for (n = 0; n < 512; ++n) mcb(0x1000 + n, 'M', 8, 0);
    block(0x1200, 'Z', 0, 0x9000);
    expect(0, "MCB chain: too many blocks at 1200", "513th header refused");
    logs = 0;
    block(0x1200, 'M', 8, 0xD000);
    expect(0, "MCB chain: too many blocks at 1200", "513th header refused even as a UMB link");
    logs = 0;
    block(0x11FF, 'Z', 0, 0x9000);
    expect(0x8FE0, 0, "terminal 512th header accepted");

    freedos();
    expect(0x95E0, 0, "selection before recheck");
    in.scratch_op = RDCU_BS_RECHECK;
    in.scratch_first = 0;
    vec(8, 0x500, 1);
    vec(19, 0x9600, 1);
    check(run_scratch() == 0x95E0 && logs == 1 &&
          strcmp(line, "BIOS sector buffer conv at 95e0\n") == 0,
          "borrowed buffer logged on accepted recheck");
    check(run_scratch() == 0x95E0 && logs == 1, "no repeated success log");
    vec(255, 0x95F0, 0xF0);
    check(run_scratch() == 0 && logs == 2 &&
          strcmp(line, "BIOS sector buffer own (vector changed)\n") == 0,
          "late vector in last paragraph refuses the whole sector");
    vec(255, 0, 0);
    check(run_scratch() == 0 && logs == 2, "recheck refusal retires candidate");

    freedos(); ss = 0x9170;
    expect(0x9050, 0, "selection before a late INT 13h hook");
    in.scratch_op = RDCU_BS_RECHECK;
    vec(0x13, 0x9000, 0x0800);
    expect(0, "vector changed", "late INT 13h hook covers the candidate below its entry");

    freedos();
    expect(0x95E0, 0, "selection before mapping check");
    in.scratch_op = RDCU_BS_MAPPING;
    expect(0, "VCPI mapping", "mapping refusal");
    in.scratch_op = RDCU_BS_RECHECK;
    check(run_scratch() == 0 && logs == 1, "mapping refusal retires candidate");

    freedos();
    expect(0x95E0, 0, "selection before BIOS call");
    in.scratch_op = RDCU_BS_READ;
    expect(0, "borrowed read failed", "read refusal");
    in.scratch_op = RDCU_BS_RECHECK;
    check(run_scratch() == 0 && logs == 1, "read failure retires candidate");

    printf("bsmodel: %u checks, %u failed\n", checks, failures);
    return failures != 0;
}
