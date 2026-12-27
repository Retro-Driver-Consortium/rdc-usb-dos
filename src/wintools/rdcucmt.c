/* rdcucmt.c - Win16 COMM comparison probe (design record 0016, step 7f). */
#define WINVER 0x030A
#include <windows.h>
#include <conio.h>
#include <string.h>
#include "../comm/rdcucsv.h"
#include "rdcutitl.h"

#define NO_ERROR_SAMPLE 65536L
#define BYTE_COUNT 64
#define CLOSE_TIMEOUT (-2)
#define PROBE_SAFE 1
#define PROBE_NOMODEM 2
#define PROBE_SWITCH 4
#define PROBE_EXITOPEN 8
#define PROBE_DRAIN 16
#define PROBE_TWO 32
#define PROBE_TWOB 64
#define PROBE_PEERLOG 128
#define PROBE_DBOX 256
#define PROBE_NOBADID 512
#define PROBE_GUEST (PROBE_SWITCH | PROBE_EXITOPEN | PROBE_DRAIN | PROBE_TWO | PROBE_TWOB | PROBE_DBOX)

#define GUEST_IO_MS 5000UL
#define GUEST_TX_MS 20000UL
#define GUEST_WAIT_MS 60000UL
#define DBOX_WAIT_MS 300000UL
#define DRAIN_COUNT 768
#define GUEST_DIR "C:\\RDCU\\"

#define PHASE_MS 500UL
#define MAX_MESSAGES 256

/* Windows 3.1 DDK CCOM.ASM and IBMSETUP.ASM, Pascal argument order.
   Both queues stay resident in the probe until the direct port closes. */
#pragma pack(push, 1)
struct queue_pair {
    char FAR *rx;
    WORD rxsize;
    char FAR *tx;
    WORD txsize;
};
#pragma pack(pop)
typedef char queue_pair_size[sizeof(struct queue_pair) == 12 ? 1 : -1];

typedef int (WINAPI *init_fn)(const DCB FAR *);
typedef int (WINAPI *queues_fn)(BYTE, const struct queue_pair FAR *);
typedef int (WINAPI *port_fn)(BYTE);
typedef int (WINAPI *byte_fn)(BYTE, BYTE);
typedef int (WINAPI *flush_fn)(BYTE, BYTE);
typedef DWORD (WINAPI *escape_fn)(BYTE, int);
typedef UINT (WINAPI *status_fn)(BYTE, COMSTAT FAR *);

static init_fn inicom;
static queues_fn setque;
static port_fn reccom, trmcom;
static byte_fn sndcom, ctx;
static flush_fn cflush;
static escape_fn cextfcn;
static status_fn stacom;
static int cleanup_failed;

static const char title[] = RDCU_TITLE_COMM;
static HWND receiver;
static int notify_id = -1;
static unsigned rx_posts, tx_posts, event_posts, other_posts;
static int pump_failed;
static int peerlog;
static const char *peer_phase, *peer_instruction;
static HWND (WINAPI *peer_active_window)(void);
static int (WINAPI *peer_window_text)(HWND, LPSTR, int);
static UINT (WINAPI *peer_set_timer)(HWND, UINT, UINT, TIMERPROC);
static BOOL (WINAPI *peer_kill_timer)(HWND, UINT);

typedef BOOL (WINAPI *notify_fn)(int, HWND, int, int);
typedef BOOL (WINAPI *enable_fn)(BYTE, HWND, UINT, UINT);
typedef void (WINAPI *switch_fn)(void);
typedef unsigned (WINAPI *write_string_fn)(BYTE, const char FAR *, UINT);
typedef unsigned (WINAPI *read_string_fn)(BYTE, char FAR *, UINT);

static HFILE answers;
static int write_failed;
static notify_fn notify;
static enable_fn enable;
static switch_fn suspend_ports, reactivate_ports;
static write_string_fn write_string;
static read_string_fn read_string;

static void commit_answer_file(HFILE file);
#pragma aux commit_answer_file = "mov ah,68h" "int 21h" \
                                 "mov ah,0Dh" "int 21h" parm [bx] modify [ax];

static void answer(const char *call, const char *args, const char *result,
                   long error, const char *output)
{
    char line[448], word[5];
    UINT length;

    if (error == NO_ERROR_SAMPLE)
        strcpy(word, "-");
    else
        wsprintf(word, "%04X", (unsigned)error);
    length = wsprintf(line, "%s\t%s\t%s\t%s\t%s\r\n",
                      call, args, result, word, output);
    if (write_failed)
        return;
    if (_lwrite(answers, line, length) == length)
        commit_answer_file(answers);
    else
        write_failed = 1;
}

static void number(char *out, long value)
{
    wsprintf(out, "%ld", value);
}

static void status_answer(const char *args, int error, const COMSTAT *status)
{
    char result[16], output[48];

    number(result, error);
    if (status)
        wsprintf(output, "status=%02X,in=%u,out=%u", (unsigned)status->status,
                status->cbInQue, status->cbOutQue);
    answer("GetCommError", args, result, error, status ? output : "-");
}

static void value(const char *call, const char *args, long result)
{
    char text[16];

    number(text, result);
    answer(call, args, text, NO_ERROR_SAMPLE, "-");
}

static void sample(int id, const char *args, COMSTAT *status)
{
    int error;

    memset(status, 0xA5, sizeof(*status));
    error = GetCommError(id, status);
    status_answer(args, error, status);
}

static void dcb_text(char *text, const DCB *d)
{
    /* List fields explicitly so compiler padding never becomes an answer. */
    wsprintf(text, "id=%u,baud=%u,bits=%u,parity=%u,stop=%u,rls=%u,cts=%u,dsr=%u,"
            "flags=%u%u%u%u%u%u%u%u%u%u%u%u%u%u%u,"
            "xon=%u,xoff=%u,xonlim=%u,xofflim=%u,pe=%u,eof=%u,evt=%u,delay=%u",
            (unsigned)d->Id, d->BaudRate, (unsigned)d->ByteSize,
            (unsigned)d->Parity, (unsigned)d->StopBits, d->RlsTimeout,
            d->CtsTimeout, d->DsrTimeout, (unsigned)d->fBinary,
            (unsigned)d->fRtsDisable, (unsigned)d->fParity,
            (unsigned)d->fOutxCtsFlow, (unsigned)d->fOutxDsrFlow,
            (unsigned)d->fDummy, (unsigned)d->fDtrDisable, (unsigned)d->fOutX,
            (unsigned)d->fInX, (unsigned)d->fPeChar, (unsigned)d->fNull,
            (unsigned)d->fChEvt, (unsigned)d->fDtrflow, (unsigned)d->fRtsflow,
            (unsigned)d->fDummy2, (unsigned)(unsigned char)d->XonChar,
            (unsigned)(unsigned char)d->XoffChar, d->XonLim, d->XoffLim,
            (unsigned)(unsigned char)d->PeChar, (unsigned)(unsigned char)d->EofChar,
            (unsigned)(unsigned char)d->EvtChar, d->TxDelay);
}

static void get_state(int id, const char *args, DCB *d)
{
    int rc;
    char result[16], output[192];

    memset(d, 0xA5, sizeof(*d));
    rc = GetCommState(id, d);
    number(result, rc);
    dcb_text(output, d);
    answer("GetCommState", args, result, NO_ERROR_SAMPLE, output);
}

static void build_states(const char *port)
{
    static const char *settings[] = {
        "", " 9600,n,8,1", ":9600,n,8,1", ":110,e,5,1.5",
        ":19200,o,7,2", ":9600,m,8,1", ":9600,s,8,1",
        ":0,n,8,1", ":9600,z,8,1", ":9600,n,4,1",
        ":9600,n,9,1", ":9600,n,8,3", ":9600,n,8,1,x"
    };
    char spec[40], args[64], result[16], output[192];
    unsigned i;
    int rc;
    DCB d;

    for (i = 0; i <= sizeof(settings) / sizeof(settings[0]); i++) {
        if (i == sizeof(settings) / sizeof(settings[0])) {
            strcpy(spec, "BAD:9600,n,8,1");
            strcpy(args, "spec=BAD:9600,n,8,1");
        } else {
            wsprintf(spec, "%s%s", port, settings[i]);
            wsprintf(args, "spec=target%s", settings[i]);
        }
        memset(&d, 0xA5, sizeof(d));
        rc = BuildCommDCB(spec, &d);
        number(result, rc);
        dcb_text(output, &d);
        answer("BuildCommDCB", args, result, NO_ERROR_SAMPLE, output);
    }
}

static void dcb_cases(int id, const DCB *base)
{
    static const unsigned baud[] = {
        0, 2, 3, 110, 9600, 19200, 57600, 0xFF0F,
        0xFF10, 0xFF11, 0xFF12, 0xFF13, 0xFF14, 0xFF15, 0xFF16,
        0xFF17, 0xFF18, 0xFF19, 0xFF1B, 0xFF1F, 0xFF20, 0xFFFF
    };
    static const unsigned bytes[] = { 0, 4, 5, 6, 7, 8, 9, 255 };
    static const unsigned framing[] = { 0, 1, 2, 3, 4, 5, 255 };
    static const unsigned words[] = { 0, 1, 0xFFFE, 0xFFFF };
    static const unsigned octets[] = { 0, 1, 127, 128, 255 };
    static const unsigned bits[] = { 0, 1 };
    static const unsigned dummy[] = { 0, 3 };
    static const unsigned ids[] = { 0, 3, 4, 0x7F, 0x80, 0x82, 0x83, 0xFF };
    char args[96];
    DCB d, returned;
    unsigned i;

    /* Each mutation starts from the same baseline. Read back even on error
       to see whether a rejected change disturbed the previous DCB. */
#define FIELD(member, values, setup) \
    for (i = 0; i < sizeof(values) / sizeof((values)[0]); i++) { \
        d = *base; \
        setup; \
        d.member = (values)[i]; \
        wsprintf(args, "target,field=" #member ",setup=" #setup ",value=%u", \
                (values)[i]); \
        value("SetCommState", args, SetCommState(&d)); \
        get_state(id, args, &returned); \
        value("SetCommState", strcat(args, ",restore"), SetCommState(base)); \
    }

    FIELD(Id, ids, (void)0)
    FIELD(BaudRate, baud, (void)0)
    FIELD(ByteSize, bytes, d.StopBits = 0)
    FIELD(Parity, framing, d.fParity = 1)
    FIELD(StopBits, framing, d.ByteSize = 5)
    FIELD(StopBits, framing, d.ByteSize = 8)
    FIELD(RlsTimeout, words, (void)0)
    FIELD(CtsTimeout, words, (void)0)
    FIELD(DsrTimeout, words, (void)0)
    FIELD(fBinary, bits, (void)0)
    FIELD(fRtsDisable, bits, (void)0)
    FIELD(fParity, bits, d.Parity = 2)
    FIELD(fOutxCtsFlow, bits, (void)0)
    FIELD(fOutxDsrFlow, bits, (void)0)
    FIELD(fDummy, dummy, (void)0)
    FIELD(fDtrDisable, bits, (void)0)
    FIELD(fOutX, bits, (void)0)
    FIELD(fInX, bits, (void)0)
    FIELD(fPeChar, bits, (void)0)
    FIELD(fNull, bits, (void)0)
    FIELD(fChEvt, bits, (void)0)
    FIELD(fDtrflow, bits, (void)0)
    FIELD(fRtsflow, bits, (void)0)
    FIELD(fDummy2, bits, (void)0)
    FIELD(XonChar, octets, (void)0)
    FIELD(XoffChar, octets, (void)0)
    FIELD(XonLim, words, (void)0)
    FIELD(XoffLim, words, (void)0)
    FIELD(PeChar, octets, (void)0)
    FIELD(EofChar, octets, (void)0)
    FIELD(EvtChar, octets, (void)0)
    FIELD(TxDelay, words, (void)0)
#undef FIELD
}

static void bytes_out(char *out, const char *bytes, unsigned count)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned i, b;

    for (i = 0; i < count; i++) {
        b = (unsigned char)bytes[i];
        *out++ = hex[b >> 4];
        *out++ = hex[b & 15];
    }
    *out = '\0';
}

static void read_answer(const char *call, const char *args, int rc,
                        const char *bytes, unsigned count)
{
    char result[16], output[2 * BYTE_COUNT + 1];

    number(result, rc);
    bytes_out(output, bytes, count);
    answer(call, args, result, NO_ERROR_SAMPLE, count ? output : "-");
}

static void event_text(char *out, const UINT FAR *events)
{
    /* Design record 0016, section 5.2, DDK IBMCOM.INC MSRShadow. */
    const volatile BYTE FAR *block = (const volatile BYTE FAR *)events;

    wsprintf(out, "event=%04X,modem=%02X", *(const volatile UINT FAR *)events,
             (unsigned)block[35]);
}

static void peerlog_ready(void);

LRESULT CALLBACK __export receiver_proc(HWND hwnd, UINT msg,
                                                WPARAM port, LPARAM flags)
{
    if (msg == WM_TIMER && port == 1) {
        peerlog_ready();
        return 0;
    }
    if (msg == WM_COMMNOTIFY) {
        if ((int)port != notify_id || HIWORD(flags) || (LOWORD(flags) & ~7u))
            ++other_posts;
        else {
            if (LOWORD(flags) & CN_RECEIVE)
                ++rx_posts;
            if (LOWORD(flags) & CN_TRANSMIT)
                ++tx_posts;
            if (LOWORD(flags) & CN_EVENT)
                ++event_posts;
            if (!LOWORD(flags))
                ++other_posts;
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, port, flags);
}

static void pump(void)
{
    DWORD start = GetCurrentTime();
    unsigned count = 0;
    unsigned turns = 0;
    MSG msg;

    do {
        if (PeekMessage(&msg, receiver, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT || ++count == MAX_MESSAGES) {
                pump_failed = 1;
                return;
            }
            DispatchMessage(&msg);
        } else {
            Yield();
        }
    } while (++turns != 0 && GetCurrentTime() - start < PHASE_MS);
    if (!turns)
        pump_failed = 1;
}

static void peerlog_text(const char *text)
{
    while (*text)
        outp(0xE9, (unsigned char)*text++);
}

static void peerlog_ready(void)
{
    char caption[32];
    HWND active;

    if (!peer_phase)
        return;
    active = peer_active_window();
    if (!active || active == receiver ||
        !peer_window_text(active, caption, sizeof(caption)) || strcmp(caption, title))
        return;
    peerlog_text("RDCUPEER ");
    peerlog_text(peer_phase);
    outp(0xE9, '|');
    peerlog_text(peer_instruction);
    outp(0xE9, '\n');
    peer_phase = NULL;
}

static int peer(const char *phase, const char *instructions)
{
    UINT timer = 0;
    int ok;

    if (peerlog) {
        peer_phase = phase;
        peer_instruction = instructions;
        timer = peer_set_timer(receiver, 1, 50, NULL);
        if (!timer) {
            peer_phase = NULL;
            return 0;
        }
    }
    ok = MessageBox(peerlog ? receiver : NULL, instructions, title, MB_OKCANCEL) == IDOK;
    if (timer) {
        peer_kill_timer(receiver, timer);
        peer_phase = NULL;
    }

    answer("Peer", phase, ok ? "ready" : "cancel", NO_ERROR_SAMPLE, "-");
    if (ok)
        pump();
    return ok && !pump_failed;
}

static int require(const char *phase, int ok)
{
    answer("Prerequisite", phase, ok ? "1" : "0", NO_ERROR_SAMPLE, "-");
    return ok;
}

static void io_cases(int id, const char *phase)
{
    static const int counts[] = { 0, 1, 8, BYTE_COUNT };
    static const unsigned masks[] = { 0, EV_RXCHAR, EV_TXEMPTY | EV_ERR, 0x3FFF, 0xFFFF };
    static const int escapes[] = {
        0, SETXOFF, SETXON, SETRTS, CLRRTS, SETDTR, CLRDTR,
        RESETDEV, GETMAXLPT, GETMAXCOM, GETBASEIRQ, 11, 0x7FFF, -1
    };
    UINT FAR *events;
    char args[72], output[32], data[BYTE_COUNT];
    char tx[BYTE_COUNT];
    unsigned i;
    int rc;

    memset(tx, 'A', sizeof(tx));
    for (i = 0; i < sizeof(masks) / sizeof(masks[0]); i++) {
        wsprintf(args, "%s,mask=%04X", phase, masks[i]);
        events = SetCommEventMask(id, masks[i]);
        if (events)
            event_text(output, events);
        answer("SetCommEventMask", args, events ? "pointer" : "null",
               NO_ERROR_SAMPLE, events ? output : "-");
        value("GetCommEventMask", args, GetCommEventMask(id, masks[i]));
    }
    for (i = 0; i < sizeof(escapes) / sizeof(escapes[0]); i++) {
        wsprintf(args, "%s,function=%d", phase, escapes[i]);
        value("EscapeCommFunction", args, EscapeCommFunction(id, escapes[i]));
    }
    for (rc = -1; rc <= 2; rc++) {
        wsprintf(args, "%s,queue=%d", phase, rc);
        value("FlushComm", args, FlushComm(id, rc));
    }
    value("SetCommBreak", phase, SetCommBreak(id));
    value("ClearCommBreak", phase, ClearCommBreak(id));
    for (i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
        wsprintf(args, "%s,count=%d,data=41-repeat", phase, counts[i]);
        value("WriteComm", args, WriteComm(id, tx, counts[i]));
    }
    wsprintf(args, "%s,char=128", phase);
    value("TransmitCommChar", args, TransmitCommChar(id, (char)128));
    wsprintf(args, "%s,char=255", phase);
    value("TransmitCommChar", args, TransmitCommChar(id, (char)255));
    wsprintf(args, "%s,char=0", phase);
    value("UngetCommChar", args, UngetCommChar(id, 0));
    wsprintf(args, "%s,char=255", phase);
    value("UngetCommChar", args, UngetCommChar(id, (char)255));
    for (i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
        wsprintf(args, "%s,count=%d", phase, counts[i]);
        memset(data, 0xA5, sizeof(data));
        rc = ReadComm(id, data, counts[i]);
        read_answer("ReadComm", args, rc, data, counts[i]);
    }
    if (id >= 0 && id <= 255) {
        /* USER may use its character path on older systems. Probe the
           optional block exports explicitly as well as the USER calls. */
        for (i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
            if (write_string) {
                wsprintf(args, "%s,count=%d,data=41-repeat", phase, counts[i]);
                value("CommWriteString", args, write_string((BYTE)id, tx, counts[i]));
            }
            if (read_string) {
                wsprintf(args, "%s,count=%d", phase, counts[i]);
                memset(data, 0xA5, sizeof(data));
                rc = read_string((BYTE)id, data, counts[i]);
                read_answer("ReadCommString", args, rc, data, counts[i]);
            }
        }
    }
    wsprintf(args, "%s,status=null", phase);
    rc = GetCommError(id, NULL);
    status_answer(args, rc, NULL);
    if (notify) {
        wsprintf(args, "%s,window=null,in=-1,out=-1", phase);
        value("EnableCommNotification", args, notify(id, NULL, -1, -1));
    }
    if (enable && id >= 0 && id <= 255) {
        wsprintf(args, "%s,window=null,in=65535,out=65535", phase);
        value("EnableNotification", args, enable((BYTE)id, NULL, 0xFFFF, 0xFFFF));
    }
}

static int close_port(int id, const char *args)
{
    int rc = CloseComm(id);
    char retry[80];

    value("CloseComm", args, rc);
    /* A transmit timeout releases the port. The target reopen checks it. */
    if (rc == 0 || rc == CLOSE_TIMEOUT)
        return 1;

    /* Release the probe's software hold and discard pending output before
       one retry. Keep the original close answer for the comparison. */
    value("EscapeCommFunction", args, EscapeCommFunction(id, SETXON));
    value("FlushComm", args, FlushComm(id, 0));
    rc = CloseComm(id);
    wsprintf(retry, "%s,retry", args);
    value("CloseComm", retry, rc);
    if (rc != 0 && rc != CLOSE_TIMEOUT) {
        cleanup_failed = 1;
        /* USER may have dropped its bookkeeping after the first close.
           Try the driver as well, but the USER close stays unconfirmed. */
        if (trmcom && id >= 0 && id < 0x80) {
            value("cextfcn", retry, cextfcn((BYTE)id, SETXON));
            value("cflush", retry, cflush((BYTE)id, 0));
            value("trmcom", retry, trmcom((BYTE)id));
        }
    }
    return rc == 0 || rc == CLOSE_TIMEOUT;
}

static void switch_case(const char *phase)
{
    if (suspend_ports && reactivate_ports) {
        suspend_ports();
        answer("SuspendOpenCommPorts", phase, "void", NO_ERROR_SAMPLE, "-");
        reactivate_ports();
        answer("ReactivateOpenCommPorts", phase, "void", NO_ERROR_SAMPLE, "-");
    }
}

static void notification_cases(int id, HWND window)
{
    static const int thresholds[][2] = {
        { -1, -1 }, { 0, 0 }, { 1, 1 }, { 16, 16 },
        { 17, 17 }, { 32767, 32767 }, { -1, 1 }, { 1, -1 }
    };
    char args[64];
    unsigned i;

    if (enable && window) {
        value("EnableNotification", "target,window=hidden,in=1,out=1",
              enable((BYTE)id, window, 1, 1));
        value("EnableNotification", "target,disable,window=null,in=0,out=0",
              enable((BYTE)id, NULL, 0, 0));
    }
    if (!notify)
        return;
    if (!window) {
        answer("EnableCommNotification", "target,window=hidden", "unavailable",
               NO_ERROR_SAMPLE, "-");
        return;
    }
    for (i = 0; i < sizeof(thresholds) / sizeof(thresholds[0]); i++) {
        wsprintf(args, "target,window=hidden,in=%d,out=%d",
                thresholds[i][0], thresholds[i][1]);
        value("EnableCommNotification", args,
              notify(id, window, thresholds[i][0], thresholds[i][1]));
    }
    value("EnableCommNotification", "target,disable,window=null,in=0,out=0",
          notify(id, NULL, 0, 0));
}

static int open_port(const char *name, const char *phase, UINT rx, UINT tx)
{
    char args[64];
    int id = OpenComm(name, rx, tx);

    wsprintf(args, "port=%s,rx=%u,tx=%u", phase, rx, tx);
    value("OpenComm", args, id);
    return id;
}

static int open_cases(const char *port)
{
    static const unsigned queues[][2] = {
        { 0, 0 }, { 0, 16 }, { 16, 0 }, { 1, 1 }, { 256, 256 },
        { 0xFFFF, 1 }, { 1, 0xFFFF }
    };
    static const char *bad_names[] = { "", "BAD", "COM0", "COM10", "LPT0", "LPT4" };
    unsigned i;
    int id;
    char args[64];

    for (i = 0; i < sizeof(bad_names) / sizeof(bad_names[0]); i++) {
        const char *label = *bad_names[i] ? bad_names[i] : "<empty>";

        id = open_port(bad_names[i], label, 16, 16);
        if (id >= 0) {
            wsprintf(args, "port=%s", label);
            if (!close_port(id, args))
                return 0;
        }
    }
    for (i = 0; i < sizeof(queues) / sizeof(queues[0]); i++) {
        id = open_port(port, "queue-test", queues[i][0], queues[i][1]);
        if (id >= 0) {
            wsprintf(args, "queue-test,rx=%u,tx=%u", queues[i][0], queues[i][1]);
            if (!close_port(id, args))
                return 0;
        }
    }
    return 1;
}

static FARPROC optional(HMODULE module, const char *module_name,
                        const char *export_name, unsigned ordinal)
{
    /* Some versions have private entries at these ordinals. Look up the
       exported names so private code is never used as a test entry. */
    FARPROC proc = module ? GetProcAddress(module, export_name) : NULL;
    char args[72];

    wsprintf(args, "%s,name=%s,ordinal=%u", module_name, export_name, ordinal);
    answer("GetProcAddress", args, proc ? "pointer" : "null", NO_ERROR_SAMPLE, "-");
    return proc;
}

static FARPROC ordinal(HMODULE driver, unsigned ord)
{
    return GetProcAddress(driver, MAKEINTRESOURCE(ord));
}

static int capture_header(HMODULE driver, const char *port)
{
    char path[128], data[128], args[80];
    const char *name;
    DWORD hash = 2166136261UL;
    DWORD flags = GetWinFlags();
    DWORD version = GetVersion();
    UINT i, count;
    HFILE file;

    count = GetModuleFileName(driver, path, sizeof(path));
    if (!count || count >= sizeof(path) - 1)
        return 0;
    name = strrchr(path, '\\');
    name = name ? name + 1 : path;
    if (lstrcmpi(name, "COMM.DRV") && lstrcmpi(name, "RDCUCOMM.DRV"))
        return 0;
    file = _lopen(path, OF_READ | OF_SHARE_DENY_NONE);
    if (file == HFILE_ERROR)
        return 0;
    do {
        count = _lread(file, data, sizeof(data));
        if (count == (UINT)HFILE_ERROR)
            break;
        for (i = 0; i < count; ++i)
            hash = (hash ^ (BYTE)data[i]) * 16777619UL;
    } while (count);
    if (_lclose(file) == HFILE_ERROR || count != 0)
        return 0;
    wsprintf(args, "version=%u.%02u,mode=%s,port=%s",
             (UINT)LOBYTE(LOWORD(version)), (UINT)HIBYTE(LOWORD(version)),
             (flags & WF_ENHANCED) ? "enhanced" :
             (flags & WF_STANDARD) ? "standard" : "real", port);
    wsprintf(data, "file=%s,fnv1a=%08lX", name, hash);
    answer("Capture", args, "2", NO_ERROR_SAMPLE, data);
    return 1;
}

static void baseline_dcb(DCB *dcb, BYTE id)
{
    memset(dcb, 0, sizeof(*dcb));
    dcb->Id = id;
    dcb->BaudRate = 9600;
    dcb->ByteSize = 8;
    dcb->fBinary = 1;
    dcb->XonChar = 0x11;
    dcb->XoffChar = 0x13;
    dcb->XonLim = dcb->XoffLim = 4;
}

static int direct_close(BYTE id, const char *phase)
{
    int rc = trmcom(id);
    char retry[80];

    value("trmcom", phase, rc);
    if (rc == 0 || rc == CLOSE_TIMEOUT)
        return 1;
    value("cextfcn", phase, cextfcn(id, SETXON));
    value("cflush", phase, cflush(id, 0));
    rc = trmcom(id);
    wsprintf(retry, "%s,retry", phase);
    value("trmcom", retry, rc);
    if (rc != 0 && rc != CLOSE_TIMEOUT)
        cleanup_failed = 1;
    return rc == 0 || rc == CLOSE_TIMEOUT;
}

static void direct_sample(BYTE id, const char *phase, COMSTAT *status)
{
    UINT error;

    memset(status, 0xA5, sizeof(*status));
    error = stacom(id, status);
    status_answer(phase, error, status);
}

/* Try these on a closed port, so IE_OPEN cannot mask DCB validation.
   A driver that accepts one still has its result and cleanup recorded. */
static int init_case(const char *phase, const DCB *dcb,
                     const struct queue_pair *queues, int keep_open)
{
    int rc;
    char result[16], data[192];

    /* A previous accepted case may have cleared its queues on close. */
    if (queues) {
        rc = setque(dcb->Id, queues);
        value("setque", phase, rc);
        if (rc != 0)
            return 0;
    }
    rc = inicom(dcb);
    number(result, rc);
    dcb_text(data, dcb);
    answer("inicom", phase, result, NO_ERROR_SAMPLE, data);
    if (keep_open)
        return rc == 0;
    return rc != 0 || direct_close(dcb->Id, phase);
}

static int direct_cases(BYTE id, const DCB *base, char FAR *queues, unsigned flags)
{
    struct queue_pair original, replacement;

    COMSTAT status;
    DCB dcb;
    char data[40];
    int ok;

    dcb = *base;
    dcb.Id = 0x7F;
    /* The stock Windows 3.1 standard-mode driver faults here: its capture
       skips the case, and RDC's still measures it. */
    if (flags & PROBE_NOBADID)
        answer("Skipped", "bad-id", "nobadid", NO_ERROR_SAMPLE, "-");
    else if (!init_case("bad-id", &dcb, NULL, 0))
        return 0;
    if (flags & PROBE_SAFE)
        answer("Skipped", "no-queues", "safe", NO_ERROR_SAMPLE, "-");
    else if (!init_case("no-queues", base, NULL, 0))
        return 0;
    memset(queues, 0xA5, 48);
    original.rx = queues;
    original.rxsize = original.txsize = 16;
    original.tx = queues + 16;
    replacement.rx = queues + 32;
    replacement.rxsize = replacement.txsize = 8;
    replacement.tx = queues + 40;
    dcb = *base;
    dcb.BaudRate = 0;
    if (!init_case("baud", &dcb, &original, 0))
        return 0;
    dcb = *base;
    dcb.ByteSize = 4;
    if (!init_case("byte-size", &dcb, &original, 0))
        return 0;
    dcb = *base;
    dcb.StopBits = 1;
    if (!init_case("framing", &dcb, &original, 0))
        return 0;
    if (!init_case("valid", base, &original, 1))
        return 0;
    init_case("already-open", base, NULL, 1);
    value("cextfcn", "replace-hold", cextfcn(id, SETXOFF));
    value("sndcom", "replace-old-tx", sndcom(id, 'T'));
    ok = peer("replace-old", "Peer: send ASCII O once, then click OK.");
    if (ok) {
        direct_sample(id, "replace-before", &status);
        ok = require("replace-old-queued", status.cbInQue == 1 && status.cbOutQue == 1);
    }
    if (ok) {
        value("setque", "open,rx=8,tx=8", setque(id, &replacement));
        direct_sample(id, "replace-after", &status);
        value("reccom", "replace-old-data", reccom(id));
        ok = peer("replace-new", "Peer: send ASCII N once, then click OK.");
        if (ok) {
            value("reccom", "replace-new-data", reccom(id));
            value("reccom", "replace-empty", reccom(id));
            value("sndcom", "replace-new-tx", sndcom(id, 'V'));
            wsprintf(data, "oldrx=%02X,newrx=%02X,oldtx=%02X,newtx=%02X",
                     (UINT)(BYTE)original.rx[0], (UINT)(BYTE)replacement.rx[0],
                     (UINT)(BYTE)original.tx[0], (UINT)(BYTE)replacement.tx[0]);
            answer("QueueBuffers", "replacement", "sample", NO_ERROR_SAMPLE, data);
        }
    }
    value("cflush", "replace-release,queue=0", cflush(id, 0));
    value("cextfcn", "replace-release", cextfcn(id, SETXON));
    return direct_close(id, "direct") && ok;
}

static int queued_sweep(int id, const DCB *base)
{
    COMSTAT status;
    char data[1];
    int rc;

    sample(id, "before-unget", &status);
    if (!require("unget-empty", status.cbInQue == 0))
        return 0;
    value("reccom", "before-unget", reccom((BYTE)id));
    value("UngetCommChar", "empty,byte=85", UngetCommChar(id, 'U'));
    value("UngetCommChar", "occupied,byte=86", UngetCommChar(id, 'V'));
    value("reccom", "while-user-unget-pending", reccom((BYTE)id));
    data[0] = (char)0xA5;
    rc = ReadComm(id, data, sizeof(data));
    read_answer("ReadComm", "unget-user-byte", rc, data, sizeof(data));

    if (!peer("dcb-data", "Peer: send ASCII Q once, then click OK. Leave RX idle through the sweep."))
        return 0;
    sample(id, "before-dcb-sweep", &status);
    if (!require("dcb-queued", status.cbInQue == 1))
        return 0;
    dcb_cases(id, base);
    sample(id, "after-dcb-sweep", &status);
    value("reccom", "dcb-retained-data", reccom((BYTE)id));
    return 1;
}

static int fullness_cases(int id)
{
    COMSTAT status;
    unsigned i;
    char args[40];

    value("EscapeCommFunction", "fill,SETXOFF", EscapeCommFunction(id, SETXOFF));
    for (i = 0; i < 16; ++i) {
        wsprintf(args, "fill,index=%u,byte=84", i);
        value("sndcom", args, sndcom((BYTE)id, 'T'));
    }
    sample(id, "tx-full-held", &status);
    if (!require("tx-full-held", status.cbOutQue == 16 && (status.status & CSTF_XOFFHOLD)))
        return 0;
    value("ctx", "held,byte=33", ctx((BYTE)id, '!'));
    value("ctx", "held,byte=63", ctx((BYTE)id, '?'));
    value("sndcom", "overflow,byte=84", sndcom((BYTE)id, 'T'));
    sample(id, "tx-overflow", &status);
    sample(id, "tx-error-cleared", &status);
    value("FlushComm", "held,queue=0", FlushComm(id, 0));
    value("EscapeCommFunction", "fill,SETXON", EscapeCommFunction(id, SETXON));
    return 1;
}

static int receive_full(int id)
{
    COMSTAT status;

    if (!peer("rx-fill", "Peer: send 16 ASCII F bytes at 9600 8N1, then click OK."))
        return 0;
    sample(id, "rx-full", &status);
    if (!require("rx-full", status.cbInQue == 16))
        return 0;
    if (!peer("rx-overflow", "Peer: send 4 ASCII X bytes, then click OK."))
        return 0;
    sample(id, "rx-overflow", &status);
    sample(id, "rx-error-cleared", &status);
    value("reccom", "rx-oldest-after-overflow", reccom((BYTE)id));
    value("FlushComm", "rx-overflow,queue=1", FlushComm(id, 1));
    return 1;
}

static int suspend_case(int id)
{
    COMSTAT status;
    int ok;

    if (!suspend_ports || !reactivate_ports)
        return 1;
    if (!peer("suspend-retained", "Peer: send ASCII S once, then click OK."))
        return 0;
    sample(id, "before-suspend", &status);
    if (!require("suspend-queued", status.cbInQue == 1))
        return 0;
    suspend_ports();
    answer("SuspendOpenCommPorts", "one-open-port", "void", NO_ERROR_SAMPLE, "-");
    ok = peer("suspend-overrun", "While suspended, send 32 ASCII X bytes, then click OK.");
    reactivate_ports();
    answer("ReactivateOpenCommPorts", "one-open-port", "void", NO_ERROR_SAMPLE, "-");
    if (!ok)
        return 0;
    pump();
    sample(id, "after-reactivate", &status);
    value("reccom", "suspend-retained-data", reccom((BYTE)id));
    sample(id, "reactivate-error-cleared", &status);
    value("FlushComm", "after-reactivate,queue=1", FlushComm(id, 1));
    return !pump_failed;
}

static void reset_posts(void)
{
    rx_posts = tx_posts = event_posts = other_posts = 0;
}

static void posts(const char *phase, const char *sample)
{
    char args[48], output[64];

    pump();
    wsprintf(args, "%s,%s", phase, sample);
    wsprintf(output, "rx=%u,tx=%u,event=%u,other=%u",
             rx_posts, tx_posts, event_posts, other_posts);
    answer("WM_COMMNOTIFY", args, "sample", NO_ERROR_SAMPLE, output);
}

static int modem(int id, UINT FAR *events, const char *phase, int high, int delivery,
                 unsigned flags)
{
    char data[32];
    const volatile BYTE FAR *block = (const volatile BYTE FAR *)events;
    int state;

    if (flags & PROBE_NOMODEM) {
        answer("Skipped", phase, "nomodem", NO_ERROR_SAMPLE, "-");
        return 1;
    }
    if (!peer(phase, high ? "Peer: assert CTS, DSR and DCD, then click OK."
                          : "Peer: deassert CTS, DSR and DCD, then click OK."))
        return 0;
    event_text(data, events);
    state = block[35] & 0xB0;
    answer("EventBlock", phase, "pointer", NO_ERROR_SAMPLE, data);
    /* Sample the block before clearing its event word. */
    if (delivery)
        posts(phase, "idle");
    value("GetCommEventMask", phase, GetCommEventMask(id, 0xFFFF));
    if (delivery)
        posts(phase, "after-call");
    return require(phase, state == (high ? 0xB0 : 0));
}

static int delivery_cases(int id, unsigned flags)
{
    static const char *rx_phase[] = { "receive", "receive-rearm" };
    static const char *tx_phase[] = { "transmit", "transmit-rearm" };
    static const char *event_phase[] = { "event-low", "event-high" };
    UINT FAR *events;
    COMSTAT status;
    unsigned i;
    char args[40];
    int ok = 1;

    notify_id = id;
    events = SetCommEventMask(id, EV_CTS | EV_DSR | EV_RLSD);
    answer("SetCommEventMask", "peer-modem", events ? "pointer" : "null",
           NO_ERROR_SAMPLE, "-");
    if (!events)
        return 0;

    if (!modem(id, events, "modem-low", 0, 0, flags) ||
        !modem(id, events, "modem-high", 1, 0, flags))
        return 0;
    if (!notify && !enable)
        return 1;

    /* The receive bytes supply the event stimulus when the peer cannot drive lines. */
    SetCommEventMask(id, (flags & PROBE_NOMODEM) ? EV_RXCHAR : 0);
    if (notify)
        value("EnableCommNotification", "delivery,rx=1,tx=1", notify(id, receiver, 1, 1));
    else
        value("EnableNotification", "delivery,rx=1,tx=1", enable((BYTE)id, receiver, 1, 1));

    pump();
    for (i = 0; i < 2 && ok; ++i) {
        reset_posts();
        ok = peer(rx_phase[i], "Peer: send ASCII R once, then click OK.");
        if (ok) {
            posts(rx_phase[i], "idle");
            sample(id, rx_phase[i], &status);
            ok = require(rx_phase[i], status.cbInQue == 1);
            value("reccom", rx_phase[i], reccom((BYTE)id));
            posts(rx_phase[i], "after-call");
            if (flags & PROBE_NOMODEM)
                GetCommEventMask(id, EV_RXCHAR);
        }
        if (ok) {
            value("EscapeCommFunction", tx_phase[i], EscapeCommFunction(id, SETXOFF));
            /* The first send after release must leave one byte queued. */
            value("sndcom", tx_phase[i], sndcom((BYTE)id, 'T'));
            wsprintf(args, "%s,second", tx_phase[i]);
            value("sndcom", args, sndcom((BYTE)id, 'T'));
            sample(id, tx_phase[i], &status);
            ok = require(tx_phase[i], status.cbOutQue == 2 && (status.status & CSTF_XOFFHOLD));
            pump();
            reset_posts();
            wsprintf(args, "%s,release", tx_phase[i]);
            value("EscapeCommFunction", args, EscapeCommFunction(id, SETXON));
            posts(tx_phase[i], "idle");
            sample(id, args, &status);
            posts(tx_phase[i], "after-call");
            ok = require(args, status.cbOutQue == 0 && !(status.status & CSTF_XOFFHOLD)) && ok;
        }
    }
    if (ok) {
        if (!(flags & PROBE_NOMODEM)) {
            events = SetCommEventMask(id, EV_CTS | EV_DSR | EV_RLSD);
            ok = events != NULL;
        }
        pump();
        for (i = 0; i < 2 && ok; ++i) {
            reset_posts();
            ok = modem(id, events, event_phase[i], i != 0, 1, flags);
        }
    }
    if (notify)
        value("EnableCommNotification", "delivery,disable", notify(id, NULL, 0, 0));
    else
        value("EnableNotification", "delivery,disable", enable((BYTE)id, NULL, 0, 0));
    notify_id = -1;
    return ok && !pump_failed;
}

static int run_direct(const DCB *base, unsigned flags)
{
    HGLOBAL memory = GlobalAlloc(GMEM_FIXED | GMEM_SHARE, 48);
    char FAR *queues;
    int ok;

    if (!memory)
        return 0;
    queues = GlobalLock(memory);
    ok = queues && direct_cases(base->Id, base, queues, flags);
    if (!cleanup_failed) {
        if (queues)
            GlobalUnlock(memory);
        GlobalFree(memory);
    }
    return ok;
}

static int run_cases(const char *port, HMODULE driver, unsigned flags)
{
    static const int bad_ids[] = { -1, 0x7F, 0x83, 0xFF, 0x100 };
    HMODULE user = GetModuleHandle("USER");
    int serial = port[0] == 'C';
    int id, duplicate, ok, closed;
    unsigned i;
    DCB base, d;
    COMSTAT status;
    char args[48];

    if (!capture_header(driver, port))
        return 0;
    suspend_ports = (switch_fn)optional(driver, "COMM", "SUSPENDOPENCOMMPORTS", 17);
    reactivate_ports = (switch_fn)optional(driver, "COMM", "REACTIVATEOPENCOMMPORTS", 18);
    write_string = (write_string_fn)optional(driver, "COMM", "COMMWRITESTRING", 19);
    read_string = (read_string_fn)optional(driver, "COMM", "READCOMMSTRING", 20);
    enable = (enable_fn)optional(driver, "COMM", "ENABLENOTIFICATION", 100);
    notify = (notify_fn)optional(user, "USER", "ENABLECOMMNOTIFICATION", 245);

    if (serial) {
        inicom = (init_fn)ordinal(driver, 1);
        setque = (queues_fn)ordinal(driver, 3);
        reccom = (port_fn)ordinal(driver, 4);
        sndcom = (byte_fn)ordinal(driver, 5);
        ctx = (byte_fn)ordinal(driver, 6);
        trmcom = (port_fn)ordinal(driver, 7);
        stacom = (status_fn)ordinal(driver, 8);
        cextfcn = (escape_fn)ordinal(driver, 9);
        cflush = (flush_fn)ordinal(driver, 10);
        if (!require("ddk-entries", inicom && setque && reccom && sndcom &&
                     ctx && trmcom && stacom && cextfcn && cflush))
            return 0;
        if (!peer("serial-ready", (flags & PROBE_NOMODEM)
                  ? "Isolate the target. Set the peer to 9600 8N1, "
                    "flow control off, and stop sending. Click OK when ready."
                  : "Isolate the target. Set the peer to 9600 8N1, "
                    "flow control off, CTS/DSR/DCD asserted, and stop sending. Click OK when ready."))
            return 0;
        baseline_dcb(&base, (BYTE)(port[3] - '1'));
        if (!run_direct(&base, flags))
            return 0;
    }

    build_states(port);
    if (!open_cases(port))
        return 0;
    switch_case("no-open-port");
    id = open_port(port, "target", 16, 16);
    if (id < 0)
        return 0;
    if (id != port[3] - '1' + (serial ? 0 : 0x80)) {
        close_port(id, "target");
        return 0;
    }
    duplicate = open_port(port, "duplicate", 16, 16);
    ok = duplicate < 0 || duplicate == id || close_port(duplicate, "duplicate");
    get_state(id, "target,initial", &d);
    if (ok && serial) {
        baseline_dcb(&base, (BYTE)id);
        closed = SetCommState(&base);
        value("SetCommState", "target,baseline", closed);
        ok = require("baseline-installed", closed == 0)
            && queued_sweep(id, &base) && fullness_cases(id)
            && receive_full(id) && suspend_case(id);
        if (ok) {
            notification_cases(id, receiver);
            ok = delivery_cases(id, flags);
        }
    }
    if (ok) {
        io_cases(id, "target");
        sample(id, "target,before-close", &status);
    }
    closed = close_port(id, "target");
    if (!closed || !ok || pump_failed)
        return 0;
    duplicate = open_port(port, "verify-close", 16, 16);
    if (duplicate < 0)
        return 0;
    closed = close_port(duplicate, "verify-close");
    if (!require("cleanup", closed && duplicate == id))
        return 0;
    get_state(id, "closed-target", &d);
    io_cases(id, "closed-target");
    value("CloseComm", "closed-target", CloseComm(id));
    for (i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); ++i) {
        wsprintf(args, "bad-id=%d", bad_ids[i]);
        get_state(bad_ids[i], args, &d);
        io_cases(bad_ids[i], args);
        value("CloseComm", args, CloseComm(bad_ids[i]));
    }
    status_answer("final,id=256,status=null", GetCommError(256, NULL), NULL);
    return 1;
}

static void guest_turn(void)
{
    MSG msg;

    if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT)
            pump_failed = 1;
        else
            DispatchMessage(&msg);
    }
    Yield();
}

static int write_file(const char *path, const char *data)
{
    HFILE file = _lcreat(path, 0);
    UINT length = strlen(data);
    int ok;

    if (file == HFILE_ERROR)
        return 0;
    ok = !length || _lwrite(file, data, length) == length;
    return _lclose(file) != HFILE_ERROR && ok;
}

static int read_marker(const char *path)
{
    HFILE file = _lopen(path, OF_READ | OF_SHARE_DENY_NONE);
    char byte;
    UINT count;

    if (file == HFILE_ERROR)
        return -1;
    count = _lread(file, &byte, 1);
    if (_lclose(file) == HFILE_ERROR || count != 1)
        return -1;
    return byte;
}

static int read_signal(const char *path)
{
    int marker = read_marker(path);

    if (marker == '0' || marker == '1')
        return marker == '1';
    return -1;
}

static int wait_signal(const char *path, DWORD bound)
{
    DWORD start = GetCurrentTime();
    int signal;

    do {
        signal = read_signal(path);
        if (signal >= 0)
            return signal;
        guest_turn();
    } while (!pump_failed && GetCurrentTime() - start < bound);
    /* The DOS box can complete while Windows is frozen inside guest_turn. */
    return read_signal(path) == 1;
}

static int guest_serial_setup(int id)
{
    int rc;
    DCB dcb;

    if (id == 0) {
        baseline_dcb(&dcb, (BYTE)id);
        rc = SetCommState(&dcb);
        value("SetCommState", "COM1,9600-8N1", rc);
        if (!rc)
            return id;
    }
    if (id >= 0)
        close_port(id, "COM1,setup-failed");
    return -1;
}

static int guest_serial(UINT tx)
{
    return guest_serial_setup(open_port("COM1", "COM1", 64, tx));
}

static int guest_close(int id, const char *port)
{
    int rc = CloseComm(id);

    value("CloseComm", port, rc);
    return rc == 0;
}

static int guest_echo(int id, const char *phase, const char *expected, int length,
                      int diagnose_timeout)
{
    char data[BYTE_COUNT];
    DWORD start = GetCurrentTime();
    int n, received = 0, error;
    COMSTAT status;

    do {
        n = ReadComm(id, data + received, length - received);
        if (n < 0 || n > length - received)
            break;
        received += n;
        if (received == length)
            break;
        guest_turn();
    } while (!pump_failed && GetCurrentTime() - start < GUEST_IO_MS);

    read_answer("ReadComm", phase, n < 0 ? n : received, data, received);
    if (diagnose_timeout && !n && !pump_failed) {
        HMODULE driver = GetModuleHandle("COMM");
        port_fn direct = driver ? (port_fn)ordinal(driver, 4) : NULL;

        if (direct)
            value("reccom", phase, direct((BYTE)id));
        else
            answer("reccom", phase, "unavailable", NO_ERROR_SAMPLE, "-");
    }
    memset(&status, 0, sizeof(status));
    error = GetCommError(id, &status);
    status_answer(phase, error, &status);
    return !pump_failed && !error && !status.cbInQue && received == length &&
           memcmp(data, expected, length) == 0;
}

#define GUEST_NONEMPTY(file) \
    GUEST_DIR "SERTEST E " GUEST_DIR file "\r\n" "IF ERRORLEVEL 1 GOTO END\r\n"
#define GUEST_REPORT(args, file) \
    GUEST_DIR "SERTEST " args " > " GUEST_DIR file "\r\n" \
    "IF ERRORLEVEL 1 GOTO END\r\n" GUEST_NONEMPTY(file)

static int prepare_dos_box(const char *batch)
{
    return require("batch-ready", write_file(GUEST_DIR "DBOX.DON", "") &&
                   write_file(GUEST_DIR "DBOX.BAT", batch));
}

static int run_dos_box(void)
{
    UINT task = WinExec(GUEST_DIR "DBOX.PIF", SW_SHOWNORMAL);

    value("WinExec", "DBOX.PIF", task);
    return require("dos-done", task >= 32 && wait_signal(GUEST_DIR "DBOX.DON", DBOX_WAIT_MS));
}

static int guest_dbox(void)
{
    static const char batch[] =
        "@ECHO OFF\r\n"
        GUEST_REPORT("W 120", "DBWAIT.TXT")
        "ECHO 1 >" GUEST_DIR "DBOX.DON\r\n"
        ":END\r\n";

    return prepare_dos_box(batch) && run_dos_box();
}

static int guest_switch(void)
{
    static const char before[] = "RDCU BEFORE\r\n";
    static const char after[] = "RDCU AFTER\r\n";
    static const char batch[] =
        "@ECHO OFF\r\n"
        GUEST_REPORT("O %1", "DBPRE.TXT")
        GUEST_REPORT("W 120", "DBWAIT.TXT")
        GUEST_REPORT("O %1", "DBPOST.TXT")
        "TYPE " GUEST_DIR "DBPRE.TXT > " GUEST_DIR "DBOX.TXT\r\n"
        "TYPE " GUEST_DIR "DBWAIT.TXT >> " GUEST_DIR "DBOX.TXT\r\n"
        "TYPE " GUEST_DIR "DBPOST.TXT >> " GUEST_DIR "DBOX.TXT\r\n"
        GUEST_NONEMPTY("DBOX.TXT")
        "ECHO 1 >" GUEST_DIR "DBOX.DON\r\n"
        ":END\r\n";
    int id, first, second, ok;

    if (!prepare_dos_box(batch))
        return 0;
    id = guest_serial(64);
    if (id < 0)
        return 0;
    first = WriteComm(id, before, sizeof(before) - 1);
    value("WriteComm", "COM1,before,13", first);
    if (first != sizeof(before) - 1 || !guest_echo(id, "COM1,before", before, sizeof(before) - 1, 0)) {
        guest_close(id, "COM1");
        return 0;
    }
    ok = run_dos_box();
    if (ok) {
        second = WriteComm(id, after, sizeof(after) - 1);
        value("WriteComm", "COM1,after,12", second);
        ok = guest_echo(id, "COM1,after", after, sizeof(after) - 1, 0);
        ok = ok && second == sizeof(after) - 1;
    }
    return guest_close(id, "COM1") && ok;
}

static int guest_exitopen(void)
{
    static const char serial[] = "RDCU EXITOPEN COM1\r\n";
    static const char parallel[] = "RDCU EXITOPEN LPT1\r\n";
    COMSTAT status;
    int sent, printed, error;
    int id = guest_serial(64);
    int printer = open_port("LPT1", "LPT1", 0, 64);

    if (id < 0 || printer != 0x80) {
        if (id >= 0)
            guest_close(id, "COM1");
        if (printer >= 0)
            guest_close(printer, "LPT1");
        return 0;
    }
    sent = WriteComm(id, serial, sizeof(serial) - 1);
    /* Asked with no turn for another task between: the call itself prints. */
    printed = WriteComm(printer, parallel, sizeof(parallel) - 1);
    memset(&status, 0, sizeof(status));
    error = GetCommError(printer, &status);
    value("WriteComm", "COM1,20", sent);
    value("WriteComm", "LPT1,20", printed);
    status_answer("LPT1,after-write", error, &status);

    if (sent != sizeof(serial) - 1 || printed != sizeof(parallel) - 1 ||
        pump_failed || error || status.cbOutQue || !guest_echo(id, "COM1,exit-ack", "!", 1, 0))
        return 0;

    /* Leave the ports open for Windows shutdown to run the driver's WEP. */
    return 1;
}

static int guest_drain(void)
{
    char data[DRAIN_COUNT];
    DWORD start;
    COMSTAT status, reopened;
    int i, id, remaining, sent = 0, loop_error = 0, error, closed, reopen_error, ok;
    long n;

    for (i = 0; i < sizeof(data); ++i)
        data[i] = 'A' + i % 26;
    id = guest_serial(1024);
    if (id < 0)
        return 0;
    start = GetCurrentTime();
    do {
        remaining = DRAIN_COUNT - sent;
        n = WriteComm(id, data + sent, remaining);
        if (n < remaining) {
            /* Clear a short write's latch before taking the pre-close sample. */
            loop_error = GetCommError(id, NULL);
            if (loop_error != CE_TXFULL)
                break;
        }
        /* USER in Windows 3.0 negates the accepted count on a short write. */
        if (n < 0)
            n = -n;
        if (n > remaining)
            break;
        sent += (int)n;
        if (sent == sizeof(data))
            break;
        guest_turn();
    } while (!pump_failed && GetCurrentTime() - start < GUEST_TX_MS);

    /* Save the queue reading before close and defer answer-file I/O. */
    memset(&status, 0, sizeof(status));
    error = GetCommError(id, &status);
    closed = CloseComm(id);
    value("WriteComm", "COM1,768", sent);
    status_answer("COM1,write-loop", loop_error, NULL);
    status_answer("COM1,pre-close", error, &status);
    value("CloseComm", "COM1,drain", closed);
    if (closed != 0 && closed != CLOSE_TIMEOUT)
        return 0;
    /* Let the cooperative worker retire and the peer's last echo settle. */
    start = GetCurrentTime();
    do {
        guest_turn();
    } while (!pump_failed && GetCurrentTime() - start < 1000UL);
    id = guest_serial(64);
    if (id < 0)
        return 0;
    i = WriteComm(id, "!", 1);
    value("WriteComm", "COM1,reopen,1", i);
    memset(&reopened, 0, sizeof(reopened));
    reopen_error = GetCommError(id, &reopened);
    status_answer("COM1,reopen,pre-read", reopen_error, &reopened);
    ok = guest_echo(id, "COM1,reopen", "!", 1, 1);
    return guest_close(id, "COM1,reopen") && ok && i == 1 && !reopen_error &&
           sent == sizeof(data) && (!loop_error || loop_error == CE_TXFULL) &&
           !error && status.cbOutQue > 0 && closed == 0;
}

static const char two_ready[] = GUEST_DIR "TWO.RDY";
static const char two_go[] = GUEST_DIR "TWO.GO";
static const char two_a_open[] = GUEST_DIR "TWO.AOP";
static const char two_b_open[] = GUEST_DIR "TWO.BOP";
static const char two_end[] = GUEST_DIR "TWO.END";

static int guest_brokers(void)
{
    typedef HWND (WINAPI *find_fn)(LPCSTR, LPCSTR);
    typedef HWND (WINAPI *window_fn)(HWND, UINT);
    typedef int (WINAPI *class_fn)(HWND, LPSTR, int);
    HMODULE user = GetModuleHandle("USER");
    find_fn find;
    window_fn next;
    class_fn get_class;
    HWND window;
    char name[32];
    int count = 0;

    if (!user)
        return -1;
    find = (find_fn)GetProcAddress(user, "FindWindow");
    next = (window_fn)GetProcAddress(user, "GetWindow");
    get_class = (class_fn)GetProcAddress(user, "GetClassName");
    if (!find || !next || !get_class)
        return -1;
    window = find(RDCU_CSV_BROKER, NULL);
    if (!window)
        return 0;
    for (window = next(window, GW_HWNDFIRST); window; window = next(window, GW_HWNDNEXT)) {
        if (get_class(window, name, sizeof(name)) && !lstrcmpi(name, RDCU_CSV_BROKER))
            ++count;
    }
    return count;
}

static int guest_two_a(void)
{
    static const char data[] = "RDCU TWOA\r\n";
    int id, sent, ok, brokers;
    UINT task;

    if (!require("rendezvous-reset", guest_brokers() == 0 && write_file(two_ready, "") &&
                 write_file(two_go, "") && write_file(two_end, "") &&
                 write_file(two_a_open, "") && write_file(two_b_open, "")))
        return 0;
    task = WinExec(GUEST_DIR "RDCUCMT.EXE COM1 TWOB.TXT TWOB", SW_SHOWNORMAL);
    value("WinExec", "TWOB", task);
    if (!require("child-ready", task >= 32 && wait_signal(two_ready, GUEST_WAIT_MS)))
        return 0;
    /* The first OpenComm yields to the child while starting the helper. */
    if (!write_file(two_a_open, "P") || !write_file(two_go, "1"))
        return require("go", 0);
    id = OpenComm("COM1", 64, 64);
    ok = write_file(two_a_open, id == 0 ? "1" : "0");
    require("go", 1);
    value("OpenComm", "port=COM1,rx=64,tx=64", id);
    id = guest_serial_setup(id);
    ok = require("both-open", wait_signal(two_b_open, GUEST_WAIT_MS) && ok && id == 0);
    brokers = guest_brokers();
    value("BrokerWindows", "-", brokers);
    if (id < 0) {
        wait_signal(two_end, GUEST_WAIT_MS);
        return 0;
    }
    sent = WriteComm(id, data, sizeof(data) - 1);
    value("WriteComm", "COM1,11", sent);
    ok = require("child-finished", wait_signal(two_end, GUEST_WAIT_MS)) && ok;
    return guest_close(id, "COM1") && ok && brokers == 1 && sent == sizeof(data) - 1;
}

static int guest_two_b(void)
{
    static const char data[] = "RDCU TWOB\r\n";
    int printer, duplicate, sent, overlap, ok, brokers;

    if (!require("go", write_file(two_ready, "1") && wait_signal(two_go, GUEST_WAIT_MS)))
        return 0;
    overlap = read_marker(two_a_open) == 'P';
    printer = open_port("LPT1", "LPT1", 0, 64);
    require("open-overlap", overlap);
    ok = write_file(two_b_open, printer == 0x80 ? "1" : "0");
    ok = require("both-open", wait_signal(two_a_open, GUEST_WAIT_MS) && ok && printer == 0x80);
    brokers = guest_brokers();
    value("BrokerWindows", "-", brokers);
    if (!ok) {
        if (printer >= 0)
            guest_close(printer, "LPT1");
        return 0;
    }
    duplicate = open_port("COM1", "COM1,duplicate", 64, 64);
    sent = WriteComm(printer, data, sizeof(data) - 1);
    value("WriteComm", "LPT1,11", sent);
    ok = guest_close(printer, "LPT1");
    return ok && brokers == 1 && duplicate < 0 && sent == sizeof(data) - 1;
}

static int run_guest(const char *path, int (*run)(void))
{
    int ok;

    answers = _lcreat(path, 0);
    if (answers == HFILE_ERROR)
        return 0;
    write_failed = pump_failed = 0;
    ok = run();
    value("Done", "-", ok && !write_failed);
    return _lclose(answers) != HFILE_ERROR && ok && !write_failed;
}

static int run_guests(unsigned flags)
{
    int ok = 1;

    if (flags & PROBE_TWOB) {
        ok = run_guest(GUEST_DIR "TWOB.TXT", guest_two_b);
        return write_file(two_end, ok ? "1" : "0") && ok;
    }
    if (flags & PROBE_DBOX)
        return run_guest(GUEST_DIR "DBOX-A.TXT", guest_dbox);
    if (flags & PROBE_SWITCH)
        ok = run_guest(GUEST_DIR "SWITCH.TXT", guest_switch) && ok;
    if (flags & PROBE_DRAIN)
        ok = run_guest(GUEST_DIR "DRAIN.TXT", guest_drain) && ok;
    if (flags & PROBE_TWO)
        ok = run_guest(GUEST_DIR "TWOA.TXT", guest_two_a) && ok;
    if (flags & PROBE_EXITOPEN)
        ok = run_guest(GUEST_DIR "EXITOPEN.TXT", guest_exitopen) && ok;
    return ok;
}

static void skip_spaces(const char **command)
{
    while (**command == ' ' || **command == '\t')
        ++*command;
}

static int next_word(const char **command, char *word, unsigned size)
{
    unsigned length = 0;

    skip_spaces(command);
    while (**command && **command != ' ' && **command != '\t') {
        if (length == size - 1)
            return 0;
        word[length++] = *(*command)++;
    }
    word[length] = '\0';
    return length != 0;
}

static int read_command(const char *command, char *port, char *path, unsigned *flags)
{
    char option[9];
    unsigned flag, guests;

    if (!next_word(&command, port, 6) || !next_word(&command, path, 128))
        return 0;
    *flags = 0;
    skip_spaces(&command);
    while (*command) {
        if (!next_word(&command, option, sizeof(option)))
            return 0;
        if (strcmp(option, "SAFE") == 0)
            flag = PROBE_SAFE;
        else if (strcmp(option, "NOMODEM") == 0)
            flag = PROBE_NOMODEM;
        else if (strcmp(option, "PEERLOG") == 0)
            flag = PROBE_PEERLOG;
        else if (strcmp(option, "NOBADID") == 0)
            flag = PROBE_NOBADID;
        else if (strcmp(option, "SWITCH") == 0)
            flag = PROBE_SWITCH;
        else if (strcmp(option, "DBOX") == 0)
            flag = PROBE_DBOX;
        else if (strcmp(option, "EXITOPEN") == 0)
            flag = PROBE_EXITOPEN;
        else if (strcmp(option, "DRAIN") == 0)
            flag = PROBE_DRAIN;
        else if (strcmp(option, "TWO") == 0)
            flag = PROBE_TWO;
        else if (strcmp(option, "TWOB") == 0)
            flag = PROBE_TWOB;
        else
            return 0;
        if (*flags & flag)
            return 0;
        *flags |= flag;
        skip_spaces(&command);
    }
    guests = *flags & PROBE_GUEST;
    if (guests && ((guests & (guests - 1)) || (*flags & (PROBE_SAFE | PROBE_NOMODEM | PROBE_PEERLOG | PROBE_NOBADID))))
        return 0;
    return strlen(port) == 4 &&
        ((strncmp(port, "COM", 3) == 0 && port[3] >= '1' && port[3] <= '9') ||
         (strncmp(port, "LPT", 3) == 0 && port[3] >= '1' && port[3] <= '3'));
}

static int read_command_file(char *port, char *path, unsigned *flags)
{
    char line[256], ch;
    unsigned length = 0;
    UINT count;
    int ok = 0;
    HFILE file;

    file = _lopen("C:\\RDCU\\CMT.ARG", OF_READ | OF_SHARE_DENY_NONE);
    if (file == HFILE_ERROR)
        return 0;
    for (;;) {
        count = _lread(file, &ch, 1);
        if (!count || (count == 1 && (ch == '\r' || ch == '\n' || ch == 0x1a))) {
            line[length] = '\0';
            ok = read_command(line, port, path, flags);
            break;
        }
        if (count != 1 || !ch || length == sizeof(line) - 1)
            break;
        line[length++] = ch;
    }
    return _lclose(file) != HFILE_ERROR && ok;
}

int PASCAL WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    static const char class_name[] = "RDCUCMT";
    const char *args = command;
    char port[6], path[128];
    WNDCLASS wc;
    HMODULE driver, user;
    int ok;
    unsigned flags;
    DWORD mode;

    (void)show;
    skip_spaces(&args);
    ok = *args ? read_command(command, port, path, &flags) : read_command_file(port, path, &flags);
    if (ok && (flags & PROBE_TWOB))
        return previous && *args && flags == PROBE_TWOB && strcmp(port, "COM1") == 0
               && run_guests(flags) ? 0 : 2;
    if (previous) {
        MessageBox(NULL, "A COMM capture is already running.", title, MB_OK);
        return 2;
    }
    if (ok && (flags & PROBE_GUEST))
        return strcmp(port, "COM1") == 0 && run_guests(flags) ? 0 : 1;
    if (!ok) {
        MessageBox(NULL, "RDCUCMT COM1 ANSWERS.TXT [SAFE] [NOMODEM] [PEERLOG] [NOBADID] (or LPT1)",
                   title, MB_OK);
        return 2;
    }
    if (flags & PROBE_PEERLOG) {
        mode = GetWinFlags();
        peerlog = !(mode & WF_ENHANCED) && ((mode & WF_STANDARD) || !(mode & WF_PMODE));
        if (peerlog) {
            user = GetModuleHandle("USER");
            if (!user)
                return 2;
            peer_active_window = (HWND (WINAPI *)(void))GetProcAddress(user, "GetActiveWindow");
            peer_window_text = (int (WINAPI *)(HWND, LPSTR, int))GetProcAddress(user, "GetWindowText");
            peer_set_timer = (UINT (WINAPI *)(HWND, UINT, UINT, TIMERPROC))GetProcAddress(user, "SetTimer");
            peer_kill_timer = (BOOL (WINAPI *)(HWND, UINT))GetProcAddress(user, "KillTimer");
            if (!peer_active_window || !peer_window_text || !peer_set_timer || !peer_kill_timer)
                return 2;
        }
    }
    answers = _lcreat(path, 0);
    if (answers == HFILE_ERROR) {
        MessageBox(NULL, "Cannot open the answer file.", title, MB_OK);
        return 2;
    }
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = receiver_proc;
    wc.hInstance = instance;
    wc.lpszClassName = class_name;
    if (!RegisterClass(&wc)) {
        _lclose(answers);
        return 2;
    }
    receiver = CreateWindow(class_name, "RDCU COMM Test", WS_POPUP, 0, 0, 0, 0,
                            NULL, NULL, instance, NULL);
    driver = GetModuleHandle("COMM");
    ok = receiver && driver && run_cases(port, driver, flags);
    if (receiver)
        DestroyWindow(receiver);
    if (_lclose(answers) == HFILE_ERROR || write_failed) {
        MessageBox(NULL, "Cannot finish writing the answer file.", title, MB_OK);
        return 2;
    }
    if (!ok)
        MessageBox(NULL, cleanup_failed
                   ? "Capture incomplete. Exit and restart Windows before using the port."
                   : "Capture incomplete. See the answer file.", title, MB_OK);
    return ok ? 0 : 1;
}
