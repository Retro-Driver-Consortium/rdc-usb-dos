/* rdcucsv.c - hidden COMM service task (design record 0016, section 14.5).
   Written new in rdc-usb-dos. */
#ifndef RDCU_CSV_HOST
#include <windows.h>
#endif
#include "rdcucsv.h"

#define RDCU_CSV_TIMER_ID 1
#define RDCU_CSV_TIMER_MS 500

typedef BOOL (WINAPI *task_entry_fn)(HWND, DWORD, WORD);
typedef int (WINAPI *filename_fn)(HINSTANCE, LPSTR, int);
typedef HINSTANCE (WINAPI *load_fn)(LPCSTR);
typedef void (WINAPI *free_fn)(HINSTANCE);
typedef BOOL (WINAPI *post_fn)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL (WINAPI *get_fn)(LPMSG, HWND, UINT, UINT);
typedef LRESULT (WINAPI *dispatch_fn)(const MSG __far *);
typedef LRESULT (WINAPI *default_fn)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL (WINAPI *destroy_fn)(HWND);
typedef void (WINAPI *yield_fn)(void);
typedef UINT (WINAPI *num_tasks_fn)(void);
typedef UINT (WINAPI *set_timer_fn)(HWND, UINT, UINT, TIMERPROC);
typedef BOOL (WINAPI *kill_timer_fn)(HWND, UINT);
typedef ATOM (WINAPI *register_fn)(const WNDCLASS __far *);
typedef HWND (WINAPI *create_fn)(LPCSTR, LPCSTR, DWORD, int, int, int, int,
                                HWND, HMENU, HINSTANCE, void __far *);

static filename_fn module_filename;
static load_fn load_module;
static free_fn free_module;
static post_fn post;
static default_fn default_message;
static destroy_fn destroy;
static create_fn create;
static num_tasks_fn num_tasks;
static set_timer_fn set_timer;
static kill_timer_fn kill_timer;

static HINSTANCE instance;
static HWND endpoint, broker;
static HMODULE owner;
static unsigned long serial;
static int retiring, ending;

static task_entry_fn entry(unsigned module)
{
    return (task_entry_fn)GetProcAddress((HMODULE)module,
                                        MAKEINTRESOURCE(RDCU_CSV_ENTRY));
}

/* Probe, acknowledgement and loss run on this task without a loader
   call or yield between resolving the loaded module and entering it. */
static int service_control(unsigned window, unsigned module, unsigned long id,
                           unsigned action)
{
    task_entry_fn call;

    if (!module || GetModuleHandle("COMM") != (HMODULE)module)
        return 0;
    call = entry(module);
    return call && call((HWND)window, id, (WORD)action);
}

static int service_live(unsigned window, unsigned module, unsigned long id)
{
    return service_control(window, module, id, RDCU_CSV_PROBE);
}

static void service_ack(unsigned window, unsigned module, unsigned long id,
                        unsigned wake)
{
    (void)service_control(window, module, id, RDCU_CSV_ACK | wake);
}

static HINSTANCE service_acquire(unsigned module)
{
    char path[128];
    HINSTANCE ref;
    int len = module_filename((HINSTANCE)module, path, sizeof(path));

    /* Win16 tasks are cooperative. Nothing between the live probe and
       this reference pumps messages or yields. The module is loaded. */
    if (len <= 0 || len >= sizeof(path) - 1)
        return 0;
    ref = load_module(path);
    if (ref < 32)
        return 0;
    if (GetModuleHandle("COMM") != (HMODULE)module) {
        free_module(ref);
        return 0;
    }
    return ref;
}

static int service_turn(unsigned window, unsigned module, unsigned long id,
                        unsigned wake, HINSTANCE ref)
{
    task_entry_fn call = entry(ref);

    return GetModuleHandle("COMM") == (HMODULE)module &&
           call && call((HWND)window, id, (WORD)wake);
}

static void service_retire(unsigned window)
{
    (void)window;
    retiring = 1;
}

static void service_dispatch(HWND window, unsigned long posted, unsigned wake,
                             int stop)
{
    HMODULE module = owner;
    unsigned long id = serial;
    HINSTANCE ref;

    if (!id || id != posted)
        return;
    if (stop) {
        service_retire(window);
        return;
    }
    if (!service_live(window, module, id))
        return;
    ref = service_acquire(module);
    if (!ref) {
        service_ack(window, module, id, wake);
        return;
    }
    /* INT 17h can dispatch another message before this turn returns. */
    if (!service_turn(window, module, id, wake, ref))
        service_ack(window, module, id, wake);
    free_module(ref);
}

static void service_lost(void)
{
    HWND old_window = endpoint;
    HMODULE old_owner = owner;

    endpoint = 0;
    owner = 0;
    retiring = 0;
    (void)service_control(old_window, old_owner, serial, RDCU_CSV_LOST);
}

LRESULT CALLBACK __export service_window(HWND window, UINT msg,
                                          WPARAM arg, LPARAM value)
{
    switch (msg) {
    case RDCU_CSV_SERIAL:
        return window == endpoint && owner && arg == owner && !retiring && !ending
               ? serial : 0;

    case RDCU_CSV_WAKE:
    case RDCU_CSV_STOP:
        if (window == endpoint && owner && !retiring && !ending)
            service_dispatch(window, (unsigned long)value, arg,
                             msg == RDCU_CSV_STOP);
        return 0;

    case WM_NCDESTROY:
        if (window == endpoint)
            service_lost();
        break;
    }
    return default_message(window, msg, arg, value);
}

static void service_end(HWND window)
{
    if (window == broker && !ending) {
        ending = 1;
        /* A sent session message can arrive inside GetMessage. Wake the loop. */
        (void)post(window, WM_NULL, 0, 0L);
    }
}

LRESULT CALLBACK __export service_broker(HWND window, UINT msg,
                                          WPARAM arg, LPARAM value)
{
    switch (msg) {
    case WM_TIMER:
        if (window == broker && arg == RDCU_CSV_TIMER_ID && num_tasks() == 1)
            service_end(window);
        return 0;
    case WM_QUERYENDSESSION:
        return 1;
    case WM_ENDSESSION:
        if (arg)
            service_end(window);
        return 0;
    case RDCU_CSV_CHECK:
        return window == broker && arg && arg == endpoint && owner &&
               !retiring && !ending && serial == (unsigned long)value;
    case RDCU_CSV_RETIRE:
        if (window == broker && arg == endpoint && owner &&
            serial == (unsigned long)value)
            service_retire(endpoint);
        return 0;
    case RDCU_CSV_CLAIM:
        if (window != broker || ending || !arg || GetModuleHandle("COMM") != arg)
            return 0;
        if (owner && !retiring && !service_live(endpoint, owner, serial))
            service_retire(endpoint);
        if (!endpoint || retiring) {
            /* CreateWindow runs in the helper's message loop, on its task. */
            (void)post(window, WM_NULL, 0, 0L);
            return 0;
        }
        if (owner || serial == 0xffffffffUL)
            return 0;
        owner = (HMODULE)arg;
        serial++;
        return (LRESULT)endpoint;
    case WM_NCDESTROY:
        if (window == broker)
            broker = 0;
        break;
    }
    return default_message(window, msg, arg, value);
}

static HWND hidden_window(const char __far *class_name)
{
    return create(class_name, 0, WS_POPUP, 0, 0, 0, 0, 0, 0, instance, 0);
}

static void service_maintain(void)
{
    if (ending)
        return;
    if (retiring || (owner && GetModuleHandle("COMM") != owner))
        destroy(endpoint);
    if (broker && !endpoint && !ending)
        endpoint = hidden_window(RDCU_CSV_WINDOW);
}

static void service_loop(get_fn get_message, dispatch_fn dispatch_message, yield_fn yield)
{
    MSG msg;
    unsigned burst = 0;
    UINT timer = set_timer(broker, RDCU_CSV_TIMER_ID, RDCU_CSV_TIMER_MS, 0);

    /* If the timer pool is full, WM_ENDSESSION still ends service. */
    while (broker && !ending && get_message(&msg, 0, 0, 0) > 0 && !ending) {
        (void)dispatch_message(&msg);
        service_maintain();
        if (ending)
            break;
        if (++burst == RDCU_CSV_BURST) {
            burst = 0;
            yield();
        }
    }
    ending = 1;
    if (timer && broker)
        kill_timer(broker, RDCU_CSV_TIMER_ID);
    if (endpoint) {
        HWND old_window = endpoint;

        service_lost();
        destroy(old_window);
    }
    if (broker)
        destroy(broker);
}

#ifndef RDCU_CSV_HOST
int PASCAL WinMain(HINSTANCE inst, HINSTANCE previous, LPSTR command, int show)
{
    HMODULE kernel, user;
    WNDCLASS wc = {0};
    register_fn register_class;
    get_fn get_message;
    dispatch_fn dispatch_message;
    yield_fn yield;

    (void)command;
    (void)show;
    if (previous)
        return 0;
    kernel = GetModuleHandle("KERNEL");
    user = GetModuleHandle("USER");
    if (!kernel || !user)
        return 0;
    module_filename = (filename_fn)GetProcAddress(kernel, "GetModuleFileName");
    load_module = (load_fn)GetProcAddress(kernel, "LoadLibrary");
    free_module = (free_fn)GetProcAddress(kernel, "FreeLibrary");
    post = (post_fn)GetProcAddress(user, "PostMessage");
    default_message = (default_fn)GetProcAddress(user, "DefWindowProc");
    destroy = (destroy_fn)GetProcAddress(user, "DestroyWindow");
    create = (create_fn)GetProcAddress(user, "CreateWindow");
    register_class = (register_fn)GetProcAddress(user, "RegisterClass");
    get_message = (get_fn)GetProcAddress(user, "GetMessage");
    dispatch_message = (dispatch_fn)GetProcAddress(user, "DispatchMessage");
    yield = (yield_fn)GetProcAddress(kernel, "Yield");
    num_tasks = (num_tasks_fn)GetProcAddress(kernel, "GetNumTasks");
    set_timer = (set_timer_fn)GetProcAddress(user, "SetTimer");
    kill_timer = (kill_timer_fn)GetProcAddress(user, "KillTimer");
    if (!yield || !num_tasks || !set_timer || !kill_timer ||
        !module_filename || !load_module || !free_module || !post ||
        !default_message || !destroy || !create || !register_class ||
        !get_message || !dispatch_message)
        return 0;
    instance = inst;
    wc.hInstance = inst;
    wc.lpfnWndProc = service_window;
    wc.lpszClassName = RDCU_CSV_WINDOW;
    if (!register_class(&wc))
        return 0;
    wc.lpfnWndProc = service_broker;
    wc.lpszClassName = RDCU_CSV_BROKER;
    if (!register_class(&wc))
        return 0;
    broker = hidden_window(RDCU_CSV_BROKER);
    if (!broker)
        return 0;
    endpoint = hidden_window(RDCU_CSV_WINDOW);
    service_loop(get_message, dispatch_message, yield);
    return 0;
}
#endif
