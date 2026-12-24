#include "platform/window.h"

#include "core/jobs.h"
#include "render/atlas.h"
#include "ui/parts.h"
#include "ui/titlebar.h"

#include <dwmapi.h>
#include <math.h>
#include <shellapi.h>
#include <windowsx.h>

#define WM_APP_WAKE (WM_APP + 1)

static HWND hwnd;
static WindowEvents events;
static int resizable, fullscreen, tracking, painting;
static WINDOWPLACEMENT before_full;
static double last_paint;

static double seconds(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

HWND window_handle(void) { return hwnd; }
void window_wake(void) { PostMessageW(hwnd, WM_APP_WAKE, 0, 0); }
int window_is_maximized(void) { return IsZoomed(hwnd); }
int window_is_fullscreen(void) { return fullscreen; }
int window_is_resizable(void) { return resizable; }
void window_minimize(void) { ShowWindow(hwnd, SW_MINIMIZE); }
void window_close(void) { PostMessageW(hwnd, WM_CLOSE, 0, 0); }

void window_toggle_maximize(void) {
    if (resizable && !fullscreen) ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

void window_title(const char *utf8) {
    wchar_t *w = k_utf8_to_wide(utf8);
    SetWindowTextW(hwnd, w);
    k_free(w);
}

/* The compositor offers its blur on or off, with a radius of its own. */
void window_translucency(float opacity, int blur) {
    typedef struct { int state, flags; DWORD color; int animation; } Accent;
    typedef struct { int attribute; void *data; SIZE_T size; } Attribute;
    typedef BOOL(WINAPI *Set)(HWND, Attribute *);
    Set set = (Set)(void (*)(void))GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute");
    int see = opacity < 0.999f;
    /* an empty blur region is how DWM is asked to respect our alpha channel */
    HRGN none = CreateRectRgn(0, 0, -1, -1);
    DWM_BLURBEHIND b = {DWM_BB_ENABLE | DWM_BB_BLURREGION, see, none, FALSE};
    DwmEnableBlurBehindWindow(hwnd, &b);
    DeleteObject(none);
    if (set) {
        Accent a = {see && blur ? 3 /* blur behind */ : 0, 0, 0, 0};
        Attribute at = {19 /* accent policy */, &a, sizeof(a)};
        set(hwnd, &at);
    }
    ui.opacity = K_CLAMP(opacity, 0.2f, 1);
    ui_redraw();
}

/* ---- frames ---- */

static void build(float dt) {
    ui.time = seconds();
    ui.dt = K_MIN(dt, 0.1f);
    ui_begin();
    events.frame();
    ui_overlays();
    ui_end();
    /* what happened has now been seen by every widget */
    ui.pressed = ui.released = ui.right_pressed = ui.middle_pressed = ui.middle_released = 0;
    ui.wheel = ui.wheel_x = 0;
    ui.nkeys = ui.nchars = 0;
}

static void paint(void) {
    if (painting) return;
    painting = 1;
    double now = seconds();
    build((float)(now - last_paint));
    last_paint = now;
    atlas_flush();
    int animating = ui.animating;
    gfx_present(&ui.frame, animating);
    painting = 0;
    if (animating) InvalidateRect(hwnd, NULL, FALSE);
}

#define HAND_OVER 0x52494441u /* "RIDA" */
static HWND found;

/* Input is processed at once, in order, so that a quick press and release are
 * never merged; drawing waits for the next WM_PAINT. */
static void input(void) {
    if (!painting) {
        painting = 1; /* some calls to Windows deliver messages: no frame inside this one */
        build(0);
        painting = 0;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void resized(void) {
    RECT r;
    GetClientRect(hwnd, &r);
    ui.scale = (float)GetDpiForWindow(hwnd) / 96;
    ui.w = (float)r.right / ui.scale;
    ui.h = (float)r.bottom / ui.scale;
    if (r.right > 0 && r.bottom > 0) gfx_resize(r.right, r.bottom);
}

/* ---- non-client area: ours ---- */

static LRESULT hit_test(LPARAM lp) {
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    RECT r;
    ScreenToClient(hwnd, &p);
    GetClientRect(hwnd, &r);
    if (resizable && !IsZoomed(hwnd) && !fullscreen) {
        /* over the buttons the band is thin, so that it does not steal their clicks */
        float x = (float)p.x / ui.scale, y = (float)p.y / ui.scale;
        int button = y < TITLEBAR_HEIGHT && titlebar_hit(K_CLAMP(x, 0, ui.w - 1), K_MAX(y, 0)) != TITLEBAR_DRAG;
        int b = (int)((button ? 3 : 6) * ui.scale), corner = (int)(12 * ui.scale);
        int l = p.x < b, rr = p.x >= r.right - b, t = p.y < b, bt = p.y >= r.bottom - b;
        if (t || bt) {
            if (p.x < corner) return t ? HTTOPLEFT : HTBOTTOMLEFT;
            if (p.x >= r.right - corner) return t ? HTTOPRIGHT : HTBOTTOMRIGHT;
            return t ? HTTOP : HTBOTTOM;
        }
        if (l || rr) {
            if (p.y < corner) return l ? HTTOPLEFT : HTTOPRIGHT;
            if (p.y >= r.bottom - corner) return l ? HTBOTTOMLEFT : HTBOTTOMRIGHT;
            return l ? HTLEFT : HTRIGHT;
        }
    }
    switch (titlebar_hit((float)p.x / ui.scale, (float)p.y / ui.scale)) {
    case TITLEBAR_DRAG: return HTCAPTION;
    case TITLEBAR_MAXIMIZE: return HTMAXBUTTON; /* Windows 11 shows its snap layouts */
    default: return HTCLIENT;
    }
}

static void mouse(LPARAM lp, int screen) {
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (screen) ScreenToClient(hwnd, &p);
    ui.mx = (float)p.x / ui.scale;
    ui.my = (float)p.y / ui.scale;
    ui.ctrl = GetKeyState(VK_CONTROL) < 0;
    ui.shift = GetKeyState(VK_SHIFT) < 0;
    ui.alt = GetKeyState(VK_MENU) < 0;
}

static void press(LPARAM lp, int screen) {
    static DWORD last;
    static float lx, ly;
    mouse(lp, screen);
    DWORD t = (DWORD)GetMessageTime();
    ui.clicks = t - last < GetDoubleClickTime() && fabsf(ui.mx - lx) < 4 && fabsf(ui.my - ly) < 4 ? ui.clicks + 1 : 1;
    last = t;
    lx = ui.mx;
    ly = ui.my;
    ui.down = ui.pressed = 1;
    if (!screen) SetCapture(hwnd);
    input();
}

static void release(LPARAM lp, int screen) {
    int was = ui.down;
    mouse(lp, screen);
    ui.down = 0; /* first: releasing the capture sends WM_CAPTURECHANGED at once */
    if (!screen) ReleaseCapture();
    if (!was) return;
    ui.released = 1;
    input();
}

static void key(int vk) {
    if (ui.nkeys < K_COUNT(ui.keys)) {
        UiKey k = {vk, (GetKeyState(VK_CONTROL) < 0) | (GetKeyState(VK_SHIFT) < 0) << 1 | (GetKeyState(VK_MENU) < 0) << 2};
        ui.keys[ui.nkeys++] = k;
    }
    input();
}

static int pumped;

int window_pumped(int reset) {
    int r = pumped;
    if (reset) pumped = 0;
    return r;
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    static wchar_t high;
    static int exposed;
    pumped |= m == WM_ENABLE || m == WM_TIMER || m == WM_NCHITTEST || m == WM_PAINT;
    switch (m) {
    case WM_NCCALCSIZE:
        if (wp && IsZoomed(h) && !fullscreen) {
            /* a maximized window hangs over the edges of the screen */
            NCCALCSIZE_PARAMS *p = (NCCALCSIZE_PARAMS *)lp;
            MONITORINFO mi = {sizeof(mi), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
            GetMonitorInfoW(MonitorFromRect(&p->rgrc[0], MONITOR_DEFAULTTONEAREST), &mi);
            p->rgrc[0] = mi.rcWork;
            /* leave a line so that an auto-hidden taskbar can still appear */
            if (!memcmp(&mi.rcWork, &mi.rcMonitor, sizeof(RECT))) p->rgrc[0].bottom--;
        }
        return 0;
    case WM_NCHITTEST: return hit_test(lp);
    case WM_NCACTIVATE: return DefWindowProcW(h, m, wp, -1); /* -1: do not draw a caption */
    case WM_NCPAINT: return 0;
    case WM_ERASEBKGND: return 1;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *i = (MINMAXINFO *)lp;
        if (resizable) {
            i->ptMinTrackSize.x = (LONG)(560 * ui.scale);
            i->ptMinTrackSize.y = (LONG)(420 * ui.scale);
        }
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && gfx_name()[0]) {
            resized();
            paint(); /* right away: the resize loop does not wait for WM_PAINT */
            exposed = 1;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMPOWERSTATUSCHANGE) gfx_power_changed(), InvalidateRect(hwnd, NULL, FALSE);
        return TRUE;
    case WM_DISPLAYCHANGE:
        gfx_power_changed();
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        resized();
        ui_redraw();
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        /* what was drawn while Windows was changing the size may have been lost */
        if (exposed) exposed = 0, gfx_invalidate();
        paint();
        return 0;
    }
    case WM_APP_WAKE:
        ui_run_posted();
        ui_redraw();
        return 0;

    case WM_MOUSEMOVE:
        if (!tracking) {
            TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, h, 0};
            tracking = TrackMouseEvent(&t);
        }
        mouse(lp, 0);
        ui_redraw();
        return 0;
    case WM_MOUSELEAVE:
        tracking = 0;
        if (ui.down) return 0; /* dragging goes on outside */
        /* fall through */
    case WM_NCMOUSELEAVE:
        ui.mx = ui.my = -1;
        ui_redraw();
        return 0;
    case WM_NCMOUSEMOVE: {
        TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE | TME_NONCLIENT, h, 0};
        TrackMouseEvent(&t);
        mouse(lp, 1);
        ui_redraw();
        break;
    }
    case WM_NCLBUTTONDOWN:
        if (wp == HTMAXBUTTON) {
            press(lp, 1);
            return 0;
        }
        break;
    case WM_NCLBUTTONUP:
        if (wp == HTMAXBUTTON) {
            release(lp, 1);
            return 0;
        }
        break;
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTMAXBUTTON) {
            press(lp, 1);
            return 0;
        }
        if (wp == HTCAPTION && !resizable) return 0;
        break;
    case WM_LBUTTONDOWN:
        SetFocus(h);
        press(lp, 0);
        return 0;
    case WM_LBUTTONUP: release(lp, 0); return 0;
    case WM_RBUTTONDOWN:
        SetFocus(h);
        mouse(lp, 0);
        ui.right_pressed = 1;
        input();
        return 0;
    case WM_MBUTTONDOWN:
        SetFocus(h);
        mouse(lp, 0);
        ui.middle_pressed = 1;
        SetCapture(h);
        input();
        return 0;
    case WM_MBUTTONUP:
        mouse(lp, 0);
        ui.middle_released = 1;
        if (!ui.down) ReleaseCapture();
        input();
        return 0;
    case WM_XBUTTONDOWN: /* the ones at the side: back and forward */
        mouse(lp, 0);
        key(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? VK_BROWSER_BACK : VK_BROWSER_FORWARD);
        return TRUE;
    case WM_KILLFOCUS:
        ui_pan_stop();
        break;
    case WM_CAPTURECHANGED:
        if (ui.down && (HWND)lp != h) ui.down = 0, ui.active = 0;
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        mouse(lp, 1);
        float n = (float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        if (m == WM_MOUSEHWHEEL) ui.wheel_x = n;
        else if (ui.shift) ui.wheel_x = -n;
        else ui.wheel = n;
        input();
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            static const wchar_t *const ids[] = {IDC_ARROW, IDC_HAND, IDC_IBEAM, IDC_CROSS, IDC_SIZEALL};
            SetCursor(LoadCursorW(NULL, ids[ui.cursor]));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        key((int)wp);
        if (m == WM_SYSKEYDOWN) break; /* Alt+F4, Alt+Space */
        return 0;
    case WM_CHAR: {
        u32 c = (u32)wp;
        if (c >= 0xD800 && c < 0xDC00) {
            high = (wchar_t)c;
            return 0;
        }
        if (c >= 0xDC00 && c < 0xE000) c = 0x10000 + (((u32)high & 0x3FF) << 10) + (c & 0x3FF);
        if (ui.nchars < K_COUNT(ui.chars)) ui.chars[ui.nchars++] = c;
        input();
        return 0;
    }
    case WM_DROPFILES: {
        wchar_t path[1024];
        if (DragQueryFileW((HDROP)wp, 0, path, 1024) && events.drop) events.drop(path);
        DragFinish((HDROP)wp);
        ui_redraw();
        return 0;
    }
    case WM_COPYDATA: { /* another Rida.exe was asked to open something */
        const COPYDATASTRUCT *c = (const COPYDATASTRUCT *)lp;
        size_t n = c->cbData / sizeof(wchar_t);
        const wchar_t *path = c->lpData;
        if (c->dwData != HAND_OVER || (n && (!path || path[n - 1]))) return 0;
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        SetForegroundWindow(h);
        if (n > 1 && events.drop) events.drop(path);
        ui_redraw();
        return 1;
    }
    case WM_CLOSE:
        if (!events.close || events.close()) DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ---- a single window ---- */

static BOOL CALLBACK find_window(HWND h, LPARAM lp) {
    const u64 *id = (const u64 *)lp;
    wchar_t name[32];
    if (!GetClassNameW(h, name, 32) || wcscmp(name, L"RidaWindow") || GetPropW(h, L"RidaData") != (HANDLE)(ULONG_PTR)*id) return TRUE;
    found = h;
    return FALSE;
}

int window_hand_over(u64 id, const wchar_t *document) {
    found = NULL;
    EnumWindows(find_window, (LPARAM)&id);
    if (!found) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(found, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT c = {HAND_OVER, document ? (DWORD)((wcslen(document) + 1) * sizeof(wchar_t)) : 0, (void *)(ULONG_PTR)document};
    DWORD_PTR answer = 0;
    /* one that does not answer must not stop this one from opening */
    return SendMessageTimeoutW(found, WM_COPYDATA, 0, (LPARAM)&c, SMTO_ABORTIFHUNG, 3000, &answer) && answer;
}

void window_claim(u64 id) { SetPropW(hwnd, L"RidaData", (HANDLE)(ULONG_PTR)id); }

/* ---- creation ---- */

static void centered(int width, int height, RECT *out) {
    POINT p;
    GetCursorPos(&p);
    MONITORINFO mi = {sizeof(mi), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), &mi);
    int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top;
    int w = K_MIN((int)((float)width * ui.scale), ww), h = K_MIN((int)((float)height * ui.scale), wh);
    out->left = mi.rcWork.left + (ww - w) / 2;
    out->top = mi.rcWork.top + (wh - h) / 2;
    out->right = out->left + w;
    out->bottom = out->top + h;
}

/* WS_CAPTION and WS_THICKFRAME draw nothing (see WM_NCCALCSIZE) but keep the
 * shadow, snapping and the minimize animations. */
static DWORD style_for(int can_resize) {
    DWORD s = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    return can_resize ? s | WS_THICKFRAME | WS_MAXIMIZEBOX : s;
}

int window_create(const WindowEvents *ev, int width, int height, int can_resize) {
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW c;
    memset(&c, 0, sizeof(c));
    c.cbSize = sizeof(c);
    c.lpfnWndProc = proc;
    c.hInstance = inst;
    c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    c.hIconSm = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    c.lpszClassName = L"RidaWindow";
    if (!RegisterClassExW(&c)) return 0;
    events = *ev;
    resizable = can_resize;
    ui.scale = (float)GetDpiForSystem() / 96;
    ui.mx = ui.my = -1;
    ui.opacity = 1;
    RECT r;
    centered(width, height, &r);
    hwnd = CreateWindowExW(0, c.lpszClassName, L"R\x012B" L"d\x0101", style_for(resizable), r.left, r.top, r.right - r.left,
                           r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!hwnd) return 0;
    MARGINS mg = {0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(hwnd, &mg);
    DWORD corner = 2 /* round */, border = 0xFFFFFFFE /* none */;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    DragAcceptFiles(hwnd, TRUE);
    return 1;
}

int window_loop(void) {
    MSG m;
    resized();
    last_paint = seconds();
    ShowWindow(hwnd, SW_SHOW);
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return (int)m.wParam;
}

void window_reshape(int width, int height, int can_resize) {
    RECT r;
    resizable = can_resize;
    SetWindowLongPtrW(hwnd, GWL_STYLE, (LONG_PTR)(style_for(can_resize) | WS_VISIBLE));
    centered(width, height, &r);
    SetWindowPos(hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_NOZORDER);
}

void window_toggle_fullscreen(void) {
    if (!resizable) return;
    if (!fullscreen) {
        MONITORINFO mi = {sizeof(mi), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
        before_full.length = sizeof(before_full);
        GetWindowPlacement(hwnd, &before_full);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        fullscreen = 1;
        SetWindowLongPtrW(hwnd, GWL_STYLE, (LONG_PTR)(WS_POPUP | WS_VISIBLE));
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
    } else {
        fullscreen = 0;
        SetWindowLongPtrW(hwnd, GWL_STYLE, (LONG_PTR)(style_for(1) | WS_VISIBLE));
        SetWindowPlacement(hwnd, &before_full);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    }
}
