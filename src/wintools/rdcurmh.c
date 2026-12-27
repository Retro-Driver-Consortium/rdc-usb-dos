/* rdcurmh.c - the C runtime's far heap stays where it is as it grows.
 *
 * Open Watcom's runtime grows a far heap segment with GlobalReAlloc, by
 * default with GMEM_MOVEABLE, and goes on with the segment it had.  In
 * Windows' real mode that flag lets Windows move even a locked block: the
 * pointers into the heap then name memory that is no longer the program's.
 * With no flag the block grows where it is, or the runtime takes another
 * segment.  In protected mode a block keeps its selector either way.
 *
 * Linked into every Windows program of this repository that links the far
 * heap (scripts/check-realheap.py).  The two variables replace the runtime
 * library's own, so the value is there before any start-up code allocates.
 */
#include <windows.h>
#include <stdlib.h>

unsigned long _WCDATA __win_alloc_flags = GMEM_MOVEABLE;    /* as the library's */
unsigned long _WCDATA __win_realloc_flags = 0;              /* the library's: GMEM_MOVEABLE */
