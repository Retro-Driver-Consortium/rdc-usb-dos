/* rdcucomm.c - Windows 3.x COMM entry points (design record 0016, step 7e).
   Written new in rdc-usb-dos using the Windows 3.1 DDK COMM interface
   and the retail driver's entry points. */
#ifndef RDCU_COMM_HOST
#include <windows.h>
#include <conio.h>
#include "rdcucomd.h"
#include "rdcucsv.h"

WORD WINAPI CreateSystemTimer(WORD ms, FARPROC proc);
WORD WINAPI KillSystemTimer(WORD id);

void __far rdcu_comm_timer(void);
unsigned __far rdcu_comm_bios(void);
int __far rdcu_comm_ps2(void);
int __far rdcu_com_install(unsigned irq, struct rdcu_ur __far *ur, unsigned probe_mask);
int __far rdcu_com_remove(unsigned irq, struct rdcu_ur __far *ur);
void __far rdcu_com_detach_all(void);
#pragma aux rdcu_comm_timer "rdcu_comm_timer"
#pragma aux rdcu_comm_bios "rdcu_comm_bios" value [ax] modify exact [ax]
#pragma aux rdcu_comm_ps2 "rdcu_comm_ps2" value [ax] modify exact [ax]
#pragma aux rdcu_com_install "rdcu_com_install" parm [ax] [dx bx] [cx] value [ax] modify exact [ax]
#pragma aux rdcu_com_remove "rdcu_com_remove" parm [ax] [dx bx] value [ax] modify exact [ax]

#pragma aux rdcu_com_detach_all "rdcu_com_detach_all" modify exact [ax]

static unsigned char com_in(unsigned port);
static void com_out(unsigned port, unsigned char value);
static unsigned com_cli(void);
#pragma aux com_in = "in al,dx" parm [dx] value [al] modify exact [al]
#pragma aux com_out = "out dx,al" parm [dx] [al] modify exact []
#pragma aux com_cli = "pushf" "pop ax" "cli" value [ax] modify exact [ax]
static void com_on(void);
static void com_off(void);
#pragma aux com_on = "sti" modify exact []
#pragma aux com_off = "cli" modify exact []
/* IF as com_cli found it. Not by POPF, which does not set IF in protected mode;
   off is set too, since the printer call below enables interrupts inside. */
static void com_flags(unsigned flags)
{
    if (flags & 0x200)
        com_on();
    else
        com_off();
}

/* INT 17h is a task-side call. Preserve COMM's segments across the
   live chain, which may include a DOS redirector. Design record 0016, 14.6. */
static unsigned printer_int17(unsigned ax, unsigned dx);
#pragma aux printer_int17 = \
    "pushf" "push ds" "push es" "push bp" "push si" "push di" \
    "push bx" "push cx" "push dx" "sti" "int 17h" "pop dx" "pop cx" "pop bx" \
    "pop di" "pop si" "pop bp" "pop es" "pop ds" "popf" \
    parm [ax] [dx] value [ax] modify exact [ax]

/* DPMI 0.9 function 0300h: BL is the vector, BH and CX are zero,
   and ES:DI addresses the protected-mode register image. */
static int printer_simulate(unsigned frame_offset);
#pragma aux printer_simulate = \
    "push bp" "push ds" "push es" "push ds" "pop es" \
    "mov ax,0300h" "mov bx,0017h" "xor cx,cx" "sti" "int 31h" "sbb ax,ax" \
    "pop es" "pop ds" "pop bp" \
    parm [di] value [ax] modify exact [ax bx cx dx si di]

/* Design record 0016, section 14.5. The real-mode INT 2Fh bridge uses
   the low words of the DPMI 0.9 register image in fixed DGROUP. */
typedef char usb_int2f_frame_offsets[
    offsetof(struct rdcu_comd_rm, di) == 0 &&
    offsetof(struct rdcu_comd_rm, bx) == 0x10 &&
    offsetof(struct rdcu_comd_rm, dx) == 0x14 &&
    offsetof(struct rdcu_comd_rm, cx) == 0x18 &&
    offsetof(struct rdcu_comd_rm, ax) == 0x1c &&
    offsetof(struct rdcu_comd_rm, es) == 0x22 ? 1 : -1];
static void usb_int2f(unsigned frame_offset);
#pragma aux usb_int2f = \
    "pushf" "push es" "push bp" "push ds" "push si" \
    "mov es,[si+22h]" "mov ax,[si+1ch]" "mov bx,[si+10h]" \
    "mov cx,[si+18h]" "mov dx,[si+14h]" "mov di,[si]" "int 2fh" \
    "pop si" "pop ds" "mov [si+22h],es" "mov [si+1ch],ax" \
    "mov [si+10h],bx" "mov [si+18h],cx" "mov [si+14h],dx" \
    "mov [si],di" "pop bp" "pop es" "popf" \
    parm [si] modify exact [ax bx cx dx di]

static int usb_simulate(unsigned frame_offset);
#pragma aux usb_simulate = \
    "push bp" "push ds" "push es" "push ds" "pop es" \
    "mov ax,0300h" "mov bx,002fh" "xor cx,cx" "int 31h" "sbb ax,ax" \
    "pop es" "pop ds" "pop bp" \
    parm [di] value [ax] modify exact [ax bx cx dx si di]

/* INT 21h AH=62h, in the Windows root task during LibMain (0016, 14.5). */
static unsigned usb_psp_real(void);
#pragma aux usb_psp_real = \
    "mov ah,62h" "int 21h" value [bx] modify exact [ax bx]

static int usb_psp_simulate(unsigned frame_offset);
#pragma aux usb_psp_simulate = \
    "push bp" "push ds" "push es" "push ds" "pop es" \
    "mov ax,0300h" "mov bx,0021h" "xor cx,cx" "int 31h" "sbb ax,ax" \
    "pop es" "pop ds" "pop bp" \
    parm [di] value [ax] modify exact [ax bx cx dx si di]

static unsigned host_usb_root(unsigned mode, struct rdcu_comd_rm *regs)
{
    if (mode == RDCU_COMD_REAL)
        return usb_psp_real();
    regs->ax = 0x6200;
    if (usb_psp_simulate((unsigned)(DWORD)(void __far *)regs))
        return 0;
    return regs->bx;
}

/* DPMI 0.9 descriptor calls. Allocation takes CX=1, the shared segment
   alias takes BX, and base and limit use CX:DX. */
static unsigned usb_ldt(unsigned fn, unsigned selector, unsigned long value);
#pragma aux usb_ldt = \
    "push bp" "push ds" "push es" "push si" "mov ax,si" "or ax,ax" \
    "jnz call_dpmi" "mov cx,dx" \
    "call_dpmi:" "int 31h" "pop si" "jc bad_descriptor" \
    "or si,si" "jz descriptor_done" "cmp si,2" "je descriptor_done" \
    "mov ax,1" "jmp descriptor_done" \
    "bad_descriptor:" "xor ax,ax" \
    "descriptor_done:" "pop es" "pop ds" "pop bp" \
    parm [si] [bx] [cx dx] value [ax] modify exact [ax bx cx dx di]

static int host_usb_interrupt(void *ctx, int simulated, struct rdcu_comd_rm *regs)
{
    unsigned offset = (unsigned)(DWORD)(void __far *)regs;

    (void)ctx;
    if (simulated)
        return !usb_simulate(offset);
    usb_int2f(offset);
    return 1;
}

static unsigned host_usb_descriptor(void *ctx, unsigned fn, unsigned selector,
                                    unsigned long value)
{
    (void)ctx;
    return usb_ldt(fn, selector, value);
}

static unsigned char __far *host_usb_memory(void *ctx, unsigned address)
{
    (void)ctx;
    return (unsigned char __far *)((DWORD)address << 16);
}

#pragma pack(push, 1)
static struct {
    DWORD edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    WORD flags, es, ds, fs, gs, ip, cs, sp, ss;
} printer_frame;
#pragma pack(pop)
typedef char printer_frame_size[sizeof(printer_frame) == 50 ? 1 : -1];

#define COMM_TICK_MS 55
#define COMM_TASK_TICK_MS 20
#define COMM_NOTIFY_MSG 0x0044  /* Windows 3.1 WM_COMMNOTIFY */

typedef BOOL (WINAPI *com_post_fn)(HWND, UINT, WPARAM, LPARAM);

static struct rdcu_comd comm;
static unsigned bios_selector, timer_id;
static unsigned bios_at_load[RDCU_COMD_UARTS];
static unsigned char win31;
static volatile unsigned char stopping;
static com_post_fn post_message;

static unsigned char host_in(void *ctx, unsigned port)
{
    (void)ctx;
    return com_in(port);
}

static void host_out(void *ctx, unsigned port, unsigned char value)
{
    (void)ctx;
    com_out(port, value);
}

static unsigned host_enter(void *ctx)
{
    (void)ctx;
    return com_cli();
}

static void host_leave(void *ctx, unsigned flags)
{
    (void)ctx;
    com_flags(flags);
}

#endif

/* Only fixed messages and validated numeric fields reach the debug port. */
static void comm_trace(unsigned event, unsigned value,
                       const struct rdcu_comd_settings_trace *sent)
{
    const char *message = "RDCUCOMM switch ";
    static const char hex[] = "0123456789ABCDEF";

    switch (event) {
    case 0:
        if (value == RDCU_COMD_STANDARD)
            message = "RDCUCOMM: USB serial unavailable in Windows 3.0 standard mode.";
        else
            return;
        break;
    case 'S': case 'R': case 's': case 'r':
        if (value > 1)
            return;
        break;
    case 'o':
        if ((value < 'A' || value > 'Z') && (value < 'a' || value > 'z'))
            return;
        break;
    case 'N':
        if (value > 0x0f && value != 0x10 && value != 0x20)
            return;
        break;
    case 'D':
        if (!sent || sent->baud100 > 99999UL ||
            sent->bits > 9 || sent->parity > 9 || sent->stop > 9 ||
            sent->flow > 0x7f || sent->modem > 0xff)
            return;
        break;
    case 'B': case 'b':
        if (value < 1 || value > 4)
            return;
        break;
    default:
        return;
    }
    while (*message)
        outp(0xe9, *message++);
    if (event) {
        outp(0xe9, event);
        outp(0xe9, ' ');
        if (event == 'D') {
            unsigned long divisor = 10000, baud = sent->baud100;

            while (divisor > 1 && baud < divisor)
                divisor /= 10;
            for (; divisor; divisor /= 10) {
                outp(0xe9, '0' + (unsigned)(baud / divisor));
                baud %= divisor;
            }
            outp(0xe9, ' ');
            outp(0xe9, '0' + sent->bits);
            outp(0xe9, '0' + sent->parity);
            outp(0xe9, '0' + sent->stop);
            outp(0xe9, ' ');
            outp(0xe9, hex[sent->flow >> 4]);
            outp(0xe9, hex[sent->flow & 15]);
            outp(0xe9, ' ');
            outp(0xe9, hex[sent->modem >> 4]);
            outp(0xe9, hex[sent->modem & 15]);
        } else if (event == 'N') {
            outp(0xe9, '0' + (value >> 4));
            outp(0xe9, hex[value & 15]);
        } else
            outp(0xe9, event == 'o' ? value : '0' + value);
    }
    outp(0xe9, '\r');
    outp(0xe9, '\n');
}

static void host_settings_trace(const struct rdcu_comd_settings_trace *sent)
{
    comm_trace('D', 0, sent);
}

#ifndef RDCU_COMM_HOST
static void host_switch_trace(unsigned event, unsigned value)
{
    if (event)
        comm_trace(event, value, 0);
}

/* All UART timestamps and deadlines share this clock. Its state
   and the BIOS tick count are read under interrupt exclusion. */
static unsigned long host_now(void *ctx)
{
    const volatile DWORD __far *bda_ticks =
        (const volatile DWORD __far *)(((DWORD)bios_selector << 16) | 0x6C);
    static struct rdcu_comd_clock clock;

    (void)ctx;
    return rdcu_comd_clock_update(&clock, *bda_ticks);
}

static int host_printer_bios(void *ctx, unsigned fn, unsigned byte, unsigned dx,
                            const unsigned long *deadline)
{
    unsigned ax = (fn << 8) | byte;
    volatile unsigned char *frame = (volatile unsigned char *)&printer_frame;
    int result = RDCU_COMD_BIOS_SKIPPED;
    unsigned flags, i;
    int real = comm.host.mode == RDCU_COMD_REAL;

    (void)ctx;
    if (!real) {
        /* SS:SP = 0 asks DPMI for its real-mode stack. No caller pointer
           is passed in any simulated register. */
        for (i = 0; i < sizeof(printer_frame); i++)
            frame[i] = 0;
        printer_frame.eax = ax;
        printer_frame.edx = dx;
    }

    /* Queue exclusion has already been released. Mask IRQs for the
       reservation check and final clock sample. STI's shadow covers INT. */
    flags = com_cli();
    if (rdcu_comd_printer_admit(&comm, flags, dx, deadline)) {
        if (real)
            result = printer_int17(ax, dx) >> 8;
        else if (printer_simulate((unsigned)(DWORD)(void __far *)&printer_frame))
            result = -1;
        else
            result = (unsigned short)printer_frame.eax >> 8;
    }
    com_flags(flags);
    return result;
}

/* FindCOMPort reads COMnBase as hexadecimal, including values like 03E8
   with no prefix. COMnIrq and COMnFIFO use the profile integer service. */
static int host_setting(void *ctx, const char *name, unsigned *value)
{
    static const char file[] = "SYSTEM.INI";
    char digits[6];
    unsigned n, i, val = 0;

    (void)ctx;
    if (name[4] == 'B') {
        switch (name[3]) {
        case '1':
            n = GetPrivateProfileString("386Enh", "COM1Base", "", digits, sizeof(digits), file);
            break;
        case '2':
            n = GetPrivateProfileString("386Enh", "COM2Base", "", digits, sizeof(digits), file);
            break;
        case '3':
            n = GetPrivateProfileString("386Enh", "COM3Base", "", digits, sizeof(digits), file);
            break;
        case '4':
            n = GetPrivateProfileString("386Enh", "COM4Base", "", digits, sizeof(digits), file);
            break;
        default:
            return 0;
        }
        if (!n || n > 4)
            return 0;
        for (i = 0; i < n; i++) {
            unsigned ch = (unsigned char)digits[i];

            if (ch >= '0' && ch <= '9')
                ch -= '0';
            else if ((ch | 0x20) >= 'a' && (ch | 0x20) <= 'f')
                ch = (ch | 0x20) - 'a' + 10;
            else
                return 0;
            val = (val << 4) | ch;
        }
    } else {
        /* A second default distinguishes a missing key from an explicit -1. */
        if (name[4] == 'I') {
            switch (name[3]) {
            case '1':
                val = GetPrivateProfileInt("386Enh", "COM1Irq", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM1Irq", 0, file) == 0)
                    return 0;
                break;
            case '2':
                val = GetPrivateProfileInt("386Enh", "COM2Irq", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM2Irq", 0, file) == 0)
                    return 0;
                break;
            case '3':
                val = GetPrivateProfileInt("386Enh", "COM3Irq", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM3Irq", 0, file) == 0)
                    return 0;
                break;
            case '4':
                val = GetPrivateProfileInt("386Enh", "COM4Irq", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM4Irq", 0, file) == 0)
                    return 0;
                break;
            default:
                return 0;
            }
        } else {
            switch (name[3]) {
            case '1':
                val = GetPrivateProfileInt("386Enh", "COM1FIFO", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM1FIFO", 0, file) == 0)
                    return 0;
                break;
            case '2':
                val = GetPrivateProfileInt("386Enh", "COM2FIFO", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM2FIFO", 0, file) == 0)
                    return 0;
                break;
            case '3':
                val = GetPrivateProfileInt("386Enh", "COM3FIFO", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM3FIFO", 0, file) == 0)
                    return 0;
                break;
            case '4':
                val = GetPrivateProfileInt("386Enh", "COM4FIFO", -1, file);
                if (val == 0xFFFFu &&
                    GetPrivateProfileInt("386Enh", "COM4FIFO", 0, file) == 0)
                    return 0;
                break;
            default:
                return 0;
            }
        }
    }
    *value = val;
    return 1;
}

static unsigned host_bios_base(void *ctx, unsigned id)
{
    const volatile unsigned __far *ports =
        (const volatile unsigned __far *)((DWORD)bios_selector << 16);

    (void)ctx;
    return ports[id];
}

/* The DDK MOUSE sample's serial_enable zeroes a matching BIOS entry.
   Protect a withdrawn base even if an INI fallback names it again. If
   the mouse had already enabled at load, dispatch still checks IER. */
static int host_uart_available(void *ctx, unsigned id, unsigned base)
{
    unsigned i;

    (void)ctx;
    (void)id;
    if (comm.host.mode == RDCU_COMD_ENHANCED)
        return 0;
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (bios_at_load[i] == base && !host_bios_base(0, i))
            return 0;
    return 1;
}

static int host_vector(void *ctx, int install, int through_dos,
                       struct rdcu_ur __far *ur, unsigned probe_mask)
{
    (void)ctx;
    (void)through_dos;               /* INT 21h works in real mode and through DOSX. */
    if (install)
        return rdcu_com_install(ur->irq, ur, probe_mask);
    return rdcu_com_remove(ur->irq, ur);
}

static void host_detach_uarts(void *ctx)
{
    (void)ctx;
    rdcu_com_detach_all();
}

static int host_notify(void *ctx, unsigned id, unsigned window, unsigned cause)
{
    (void)ctx;
    return post_message && !stopping &&
           post_message((HWND)window, COMM_NOTIFY_MSG, id, (LPARAM)cause);
}

#endif

typedef int (WINAPI *com_filename_fn)(HINSTANCE, LPSTR, int);
typedef UINT (WINAPI *com_exec_fn)(LPCSTR, UINT);
typedef HWND (WINAPI *com_find_fn)(LPCSTR, LPCSTR);
typedef LRESULT (WINAPI *com_send_fn)(HWND, UINT, WPARAM, LPARAM);
typedef void (WINAPI *com_yield_fn)(void);

static com_send_fn service_send;
static com_find_fn service_find;
static com_yield_fn service_yield;

static int resolve_post(HMODULE user)
{
    if (!post_message && user)
        post_message = (com_post_fn)GetProcAddress(user, "PostMessage");
    return post_message != 0;
}

static int start_helper(HMODULE driver, HMODULE kernel)
{
    com_filename_fn filename = (com_filename_fn)GetProcAddress(kernel, "GetModuleFileName");
    com_exec_fn exec = (com_exec_fn)GetProcAddress(kernel, "WinExec");
    char path[128];
    int end, pos;
    unsigned i;

    if (!filename || !exec)
        return 0;
    end = filename((HINSTANCE)driver, path, sizeof(path));
    if (end <= 0 || end >= sizeof(path) - 1)
        return 0;
    for (pos = end; pos && path[pos - 1] != '\\' && path[pos - 1] != ':'; pos--)
        ;
    if (pos + sizeof(RDCU_CSV_EXE) > sizeof(path))
        return 0;
    for (i = 0; i < sizeof(RDCU_CSV_EXE); i++)
        path[pos + i] = RDCU_CSV_EXE[i];
    return exec(path, SW_HIDE) >= 32;
}

static unsigned long task_now(void)
{
    unsigned flags = com_cli();
    unsigned long now = host_now(0);

    com_flags(flags);
    return now;
}

static unsigned host_task_open(void *ctx, unsigned long __far *serial)
{
    HMODULE driver = GetModuleHandle("COMM");
    HMODULE kernel = GetModuleHandle("KERNEL");
    HMODULE user = GetModuleHandle("USER");
    HWND broker, window;
    unsigned tries;
    int claim_refused = 0;
    unsigned long start;

    (void)ctx;
    if (!driver || !kernel || !resolve_post(user))
        return 0;
    service_find = (com_find_fn)GetProcAddress(user, "FindWindow");
    service_send = (com_send_fn)GetProcAddress(user, "SendMessage");
    service_yield = (com_yield_fn)GetProcAddress(kernel, "Yield");
    if (!service_find || !service_send || !service_yield)
        return 0;
    start = task_now();
    for (tries = 0; tries < RDCU_CSV_YIELDS && task_now() - start < RDCU_CSV_WAIT_MS; tries++) {
        broker = service_find(RDCU_CSV_BROKER, 0);
        /* A broker that refused a claim can exit during Yield. */
        if (!broker && !start_helper(driver, kernel))
            return 0;
        window = broker ? (HWND)service_send(broker, RDCU_CSV_CLAIM, driver, 0) : 0;
        if (window) {
            *serial = (unsigned long)service_send(window, RDCU_CSV_SERIAL, driver, 0);
            if (*serial)
                return (unsigned)window;
        } else if (broker && !claim_refused) {
            host_switch_trace('o', 'n');
            claim_refused = 1;
        }
        service_yield();
    }
    return 0;
}

#ifndef RDCU_COMM_HOST
static int host_task_check(void *ctx, unsigned window, unsigned long serial)
{
    HWND broker = service_find(RDCU_CSV_BROKER, 0);

    (void)ctx;
    return broker && service_send(broker, RDCU_CSV_CHECK, (WPARAM)window, (LPARAM)serial);
}

static void host_task_yield(void *ctx)
{
    (void)ctx;
    if (service_yield)
        service_yield();
}

static int host_task_post(void *ctx, unsigned window, unsigned long serial,
                          unsigned wake, int stop)
{
    (void)ctx;
    return post_message((HWND)window, stop ? RDCU_CSV_STOP : RDCU_CSV_WAKE,
                        (WPARAM)wake, (LPARAM)serial);
}

static void host_task_retire(void *ctx, unsigned window, unsigned long serial)
{
    HWND broker = service_find(RDCU_CSV_BROKER, 0);

    (void)ctx;
    if (broker)
        (void)service_send(broker, RDCU_CSV_RETIRE, (WPARAM)window, (LPARAM)serial);
}

BOOL WINAPI __loadds RdcCommTask(HWND window, DWORD serial, WORD action)
{
    if (stopping)
        return FALSE;
    if (action == RDCU_CSV_PROBE)
        return rdcu_comd_task_live(&comm, (unsigned)window, serial);
    if (action == RDCU_CSV_LOST)
        return rdcu_comd_task_lost(&comm, (unsigned)window, serial);
    if (action & RDCU_CSV_ACK)
        return rdcu_comd_task_ack(&comm, (unsigned)window, serial, action & RDCU_CSV_WAKE_MAX);
    return rdcu_comd_task_turn(&comm, (unsigned)window, serial, action);
}

int __far __cdecl rdcu_comm_service(struct rdcu_ur __far *ur)
{
    return rdcu_comd_service(&comm, ur);
}

void __far __cdecl rdcu_comm_tick(void)
{
    if (!stopping)
        rdcu_comd_tick(&comm);
}

int __far __cdecl rdcu_comm_start(void)
{
    static struct rdcu_comd_host host;
    DWORD flags = GetWinFlags();
    WORD version = (WORD)GetVersion();
    enum rdcu_comd_usb_limit usb_limit;
    unsigned i;

    host.mode = !(flags & WF_PMODE) ? RDCU_COMD_REAL :
                (flags & WF_ENHANCED) ? RDCU_COMD_ENHANCED : RDCU_COMD_STANDARD;
    win31 = LOBYTE(version) > 3 || (LOBYTE(version) == 3 && HIBYTE(version) >= 10);
    host.win31 = win31;
    usb_limit = rdcu_comd_usb_limit(&host);
    bios_selector = host.mode == RDCU_COMD_REAL ? 0x40 : rdcu_comm_bios();
    if (!bios_selector)
        return 0;
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        bios_at_load[i] = host_bios_base(0, i);
    host.ps2 = rdcu_comm_ps2();
    host.io.inb = host_in;
    host.io.outb = host_out;
    host.now = host_now;
    host.setting = host_setting;
    host.bios_base = host_bios_base;
    host.uart_available = host_uart_available;
    host.vector = host_vector;
    host.detach_uarts = host_detach_uarts;
    host.printer_bios = host_printer_bios;
    if (host.mode != RDCU_COMD_ENHANCED && !usb_limit) {
        host.usb_interrupt = host_usb_interrupt;
        host.usb_descriptor = host_usb_descriptor;
        host.usb_memory = host_usb_memory;
    }
    if (host.mode != RDCU_COMD_ENHANCED) {
        host.switch_trace = host_switch_trace;
        host.settings_trace = host_settings_trace;
        host.task_open = host_task_open;
        host.task_post = host_task_post;
        host.task_check = host_task_check;
        host.task_yield = host_task_yield;
        host.task_retire = host_task_retire;
        host.task_printer = rdcu_comd_printer_turn;
        host.task_notify = 1;
    }
    host.enter = host_enter;
    host.leave = host_leave;
    host.notify = host_notify;
    rdcu_comd_init(&comm, &host);
    if (host.usb_interrupt)
        comm.usb.root_psp = host_usb_root(host.mode, &comm.usb.regs);
    else if (usb_limit == RDCU_COMD_USB_NO_DPMI)
        comm_trace(0, RDCU_COMD_STANDARD, 0);
    timer_id = CreateSystemTimer(host.task_notify ? COMM_TASK_TICK_MS : COMM_TICK_MS,
                                 (FARPROC)rdcu_comm_timer);
    return timer_id != 0;
}

int WINAPI __loadds inicom(const struct rdcu_cq_dcb __far *dcb)
{
    if (!dcb)
        return RDCU_CQ_IE_DEFAULT;
    return rdcu_comd_inicom(&comm, dcb->Id, dcb);
}

int WINAPI __loadds setcom(const struct rdcu_cq_dcb __far *dcb)
{
    if (!dcb)
        return RDCU_CQ_IE_DEFAULT;
    return rdcu_comd_setcom(&comm, dcb->Id, dcb);
}

int WINAPI __loadds setque(unsigned char id, const struct rdcu_comd_queues __far *queues)
{
    return rdcu_comd_setque(&comm, id, queues);
}

int WINAPI __loadds reccom(unsigned char id)
{
    return rdcu_comd_reccom(&comm, id);
}

int WINAPI __loadds sndcom(unsigned char id, unsigned char byte)
{
    return rdcu_comd_sndcom(&comm, id, byte);
}

/* Keep the full USER stack word for dispatch to distinguish
   nonnegative byte aliases from negative IDs. */
int WINAPI __loadds ctx(int id, unsigned char byte)
{
    return rdcu_comd_ctx(&comm, (unsigned)id, byte);
}

int WINAPI __loadds trmcom(unsigned char id)
{
    return rdcu_comd_trmcom(&comm, id);
}

unsigned WINAPI __loadds stacom(int id, struct rdcu_cq_comstat __far *status)
{
    return rdcu_comd_stacom(&comm, (unsigned)id, status);
}

DWORD WINAPI __loadds cextfcn(int id, int fcn)
{
    return rdcu_comd_cextfcn(&comm, (unsigned)id, fcn);
}

int WINAPI __loadds cflush(int id, unsigned char queue)
{
    return rdcu_comd_cflush(&comm, (unsigned)id, queue);
}

unsigned short __far * WINAPI __loadds cevt(int id, unsigned mask)
{
    struct rdcu_comd_events __far *events = rdcu_comd_cevt(&comm, (unsigned)id, mask);

    return events ? &events->word : 0;
}

unsigned WINAPI __loadds cevtGet(int id, unsigned mask)
{
    return rdcu_comd_cevtget(&comm, (unsigned)id, mask);
}

int WINAPI __loadds csetbrk(int id)
{
    return rdcu_comd_csetbrk(&comm, (unsigned)id);
}

int WINAPI __loadds cclrbrk(int id)
{
    return rdcu_comd_cclrbrk(&comm, (unsigned)id);
}

struct rdcu_cq_dcb __far * WINAPI __loadds getdcb(unsigned char id)
{
    return rdcu_comd_getdcb(&comm, id);
}

int WINAPI __loadds WEP(int reason)
{
    stopping = 1;
    if (timer_id) {
        (void)KillSystemTimer(timer_id);
        timer_id = 0;
    }
    if (comm.host.detach_uarts)
        rdcu_comd_shutdown(&comm, reason == WEP_SYSTEM_EXIT);
    return 1;
}

int WINAPI __loadds SuspendOpenCommPorts(void)
{
    return rdcu_comd_suspend(&comm);
}

void WINAPI __loadds ReactivateOpenCommPorts(void)
{
    (void)rdcu_comd_reactivate(&comm);
}

unsigned WINAPI __loadds CommWriteString(unsigned char id, const char __far *bytes,
                                          unsigned count)
{
    return win31 ? rdcu_comd_write(&comm, id, bytes, count) : 0;
}

unsigned WINAPI __loadds ReadCommString(unsigned char id, char __far *bytes,
                                         unsigned count)
{
    return win31 ? rdcu_comd_read(&comm, id, bytes, count) : 0;
}

BOOL WINAPI __loadds EnableNotification(unsigned char id, HWND window,
                                         unsigned in_trigger, unsigned out_trigger)
{
    if (!win31)
        return FALSE;
    if (window && !post_message && !resolve_post(GetModuleHandle("USER")))
        return FALSE;
    return rdcu_comd_enable(&comm, id, (unsigned)window, in_trigger, out_trigger);
}
#endif
