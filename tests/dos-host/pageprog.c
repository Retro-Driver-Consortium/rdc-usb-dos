/* PAGEPROG.EXE makes Windows page: it fills nearly all the memory Windows offers, swap file
   included, reads every page back for 90 seconds and at least four times, and writes the result to
   C:\RDCU\PAGE.TXT. It lets other programs run after each block, so a DOS box works meanwhile.
   Each page starts with "RDCUPAGE" and its number, which the rig looks for on the stick.
   Port E9h gets "LEG FULL" when the memory is filled, "LEG BLOCK" for each megabyte read back
   and "LEG PAGED" at the end. */
#include <windows.h>
#include <conio.h>

#define BLOCK   0x100000UL
#define PAGE    4096
#define BLOCKS  64

static HGLOBAL blocks[BLOCKS];
static char __huge *bases[BLOCKS];

static DWORD __huge *page_at(char __huge *base, DWORD at)
{
    return (DWORD __huge *)(base + at);
}

static void let_others_run(void)
{
    MSG msg;

    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessage(&msg);
}

static void say(const char *mark)
{
    while (*mark)
        outp(0xE9, *mark++);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    char line[80];
    DWORD start = GetFreeSpace(0), at, number, wrong = 0, began;
    unsigned want, got, i, turn;
    char __huge *base;
    HFILE file;

    (void)inst;
    (void)prev;
    (void)cmd;
    (void)show;
    want = start > 3 * BLOCK ? (unsigned)(start / BLOCK) - 2 : 0;
    if (want > BLOCKS)
        want = BLOCKS;
    for (got = 0; got < want; got++) {
        blocks[got] = GlobalAlloc(GMEM_MOVEABLE, BLOCK);
        if (!blocks[got])
            break;
        base = bases[got] = (char __huge *)GlobalLock(blocks[got]);
        if (!base) {
            GlobalFree(blocks[got]);
            break;
        }
        for (at = 0; at < BLOCK; at += PAGE) {
            number = got * (BLOCK / PAGE) + at / PAGE;
            page_at(base, at)[0] = 0x55434452UL;        /* RDCU */
            page_at(base, at)[1] = 0x45474150UL;        /* PAGE */
            page_at(base, at)[2] = number;
            page_at(base, at)[PAGE / 4 - 1] = ~number;
        }
        let_others_run();
    }
    say("LEG FULL\r\n");
    began = GetTickCount();
    for (turn = 0; turn < 4 || GetTickCount() - began < 90000UL; turn++)
        for (i = 0; i < got; i++) {
            base = bases[i];
            for (at = 0; at < BLOCK; at += PAGE) {
                number = i * (BLOCK / PAGE) + at / PAGE;
                if (page_at(base, at)[0] != 0x55434452UL || page_at(base, at)[1] != 0x45474150UL ||
                    page_at(base, at)[2] != number || page_at(base, at)[PAGE / 4 - 1] != ~number)
                    wrong++;
            }
            say("LEG BLOCK\r\n");
            let_others_run();
        }
    for (i = 0; i < got; i++) {
        GlobalUnlock(blocks[i]);
        GlobalFree(blocks[i]);
    }
    wsprintf(line, "PAGED %u MB of %lu KB, %u turns, wrong pages %lu\r\n", got, start / 1024, turn, wrong);
    file = _lcreat("C:\\RDCU\\PAGE.TXT", 0);
    if (file == HFILE_ERROR)
        return 1;
    _lwrite(file, line, lstrlen(line));
    _lclose(file);
    say("LEG PAGED\r\n");
    return 0;
}
