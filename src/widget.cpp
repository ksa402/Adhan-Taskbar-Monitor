#include "widget.h"
#include "monitors.h"
#include "taskbar_order.h"

#include <commctrl.h>
#include <uiautomation.h>
#include <algorithm>
#include <memory>
#include <vector>

namespace {

struct BarInstance {
    HWND taskbar = nullptr;
    HWND wnd = nullptr;
    HWND tip = nullptr;
    HWND rebar = nullptr;
    bool isPrimary = false;
    bool hover = false;
    bool dragging = false;
    int lastW = -1;
    int lastDpi = 0;
    int lastLeft = -1;
    SIZE size{};
    RECT lastTray{};
    RECT lastBar{};
    RECT lastWidgets{};
    RECT lastBattery{};
};

HINSTANCE g_inst = nullptr;
HWND g_notify = nullptr;
UINT g_clickMsg = 0;
bool g_light = false;       // what the widget is drawn for
bool g_systemLight = false; // the Windows taskbar's theme
unsigned g_lookRevision = 0;
bool g_background = false;
bool g_moveMode = false;
bool g_updateDot = false;
wchar_t g_iconGlyph = 0xE823;
std::wstring g_label;
std::wstring g_timeText;
bool g_accent = false;
COLORREF g_boxColor = 0;
int g_boxAlpha = 0;
std::wstring g_tipText;
std::vector<std::unique_ptr<BarInstance>> g_bars;

const wchar_t* kClass = L"AdhanTaskbarWidget";

int DpiFor(HWND taskbar) {
    UINT d = taskbar ? GetDpiForWindow(taskbar) : 0;
    return d ? static_cast<int>(d) : 96;
}
int Px(HWND taskbar, int v) { return MulDiv(v, DpiFor(taskbar), 96); }

// Background UI Automation lookup for Windows 11 Widgets button and XAML system tray icons.
SRWLOCK g_wbLock = SRWLOCK_INIT;
RECT g_wbRect{};
RECT g_xamlTrayRect{};
HWND g_wbRectBar = nullptr;
HWND g_wbTaskbar = nullptr;
HANDLE g_wbWake = nullptr;

bool IsWindows11() {
    static const bool is11 = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        auto fn = nt ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(nt, "RtlGetVersion")) : nullptr;
        OSVERSIONINFOW v{ sizeof(v) };
        return !fn || fn(&v) != 0 || v.dwBuildNumber >= 22000;
    }();
    return is11;
}

// Finds the Widgets button and the bounds of the tray icons (Update icon, Chevron ^, Clock, Quick Settings, etc.).
// Walking the taskbar's elements is expensive, both here and in Explorer, so everything is found in one walk.
void ScanXamlTaskbar(IUIAutomation* uia, HWND bar, RECT& button, RECT& tray) {
    struct Target { PROPERTYID prop; const wchar_t* value; };
    static const Target kTargets[] = {
        { UIA_AutomationIdPropertyId, L"WidgetsButton" },
        { UIA_AutomationIdPropertyId, L"SystemTrayIcon" },
        { UIA_ClassNamePropertyId, L"SystemTray.NotifyIconView" },
        { UIA_ClassNamePropertyId, L"SystemTray.ChevronIconView" },
    };
    RECT br{};
    if (!GetWindowRect(bar, &br) || br.right <= br.left) return;

    IUIAutomationCondition* any = nullptr;
    for (const Target& t : kTargets) {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString(t.value);
        IUIAutomationCondition* one = nullptr;
        uia->CreatePropertyCondition(t.prop, v, &one);
        VariantClear(&v);
        if (!one) continue;
        if (!any) { any = one; continue; }
        IUIAutomationCondition* both = nullptr;
        uia->CreateOrCondition(any, one, &both);
        one->Release();
        if (both) { any->Release(); any = both; }
    }

    IUIAutomationElement* root = nullptr;
    IUIAutomationCacheRequest* req = nullptr;
    IUIAutomationElementArray* all = nullptr;
    int n = 0;
    if (any && SUCCEEDED(uia->ElementFromHandle(bar, &root)) && root &&
        SUCCEEDED(uia->CreateCacheRequest(&req)) && req &&
        SUCCEEDED(req->AddProperty(UIA_BoundingRectanglePropertyId)) &&
        SUCCEEDED(req->AddProperty(UIA_AutomationIdPropertyId)) &&
        SUCCEEDED(root->FindAllBuildCache(TreeScope_Descendants, any, req, &all)) && all &&
        SUCCEEDED(all->get_Length(&n))) {
        bool haveButton = false;
        for (int i = 0; i < n; i++) {
            IUIAutomationElement* el = nullptr;
            if (FAILED(all->GetElement(i, &el)) || !el) continue;
            RECT er{};
            BSTR id = nullptr;
            const bool hasRect = SUCCEEDED(el->get_CachedBoundingRectangle(&er));
            el->get_CachedAutomationId(&id);
            const bool isButton = id && wcscmp(id, L"WidgetsButton") == 0;
            SysFreeString(id);
            el->Release();
            if (!hasRect) continue;
            if (isButton) {
                if (!haveButton) button = er;
                haveButton = true;
            } else if (er.right > er.left && er.bottom > er.top && er.left >= br.left && er.right <= br.right &&
                       er.top >= br.top - 4 && er.bottom <= br.bottom + 4) {
                if (tray.right <= tray.left) {
                    tray = er;
                } else {
                    tray.left = std::min(tray.left, er.left);
                    tray.top = std::min(tray.top, er.top);
                    tray.right = std::max(tray.right, er.right);
                    tray.bottom = std::max(tray.bottom, er.bottom);
                }
            }
        }
    }
    if (all) all->Release();
    if (req) req->Release();
    if (root) root->Release();
    if (any) any->Release();
}

DWORD WINAPI WidgetsButtonThread(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IUIAutomation* uia = nullptr;
    HWND bar = nullptr;
    for (;;) {
        WaitForSingleObject(g_wbWake, bar ? 3000 : INFINITE);
        AcquireSRWLockShared(&g_wbLock);
        bar = g_wbTaskbar;
        ReleaseSRWLockShared(&g_wbLock);
        RECT r{};
        RECT xtr{};
        if (bar && IsWindow(bar)) {
            if (!uia)
                CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), (void**)&uia);
            if (uia) ScanXamlTaskbar(uia, bar, r, xtr);
        }
        AcquireSRWLockExclusive(&g_wbLock);
        if (bar && g_wbTaskbar == bar) {
            g_wbRect = r;
            g_xamlTrayRect = xtr;
            g_wbRectBar = bar;
        }
        ReleaseSRWLockExclusive(&g_wbLock);
    }
}

void WatchWidgetsButton(HWND taskbar) {
    if (!IsWindows11()) return;  // the Windows 10 taskbar has none of these elements
    AcquireSRWLockExclusive(&g_wbLock);
    g_wbTaskbar = taskbar;
    ReleaseSRWLockExclusive(&g_wbLock);
    if (!g_wbWake) {
        g_wbWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE t = g_wbWake ? CreateThread(nullptr, 0, WidgetsButtonThread, nullptr, 0, nullptr) : nullptr;
        if (t) CloseHandle(t);
    }
    if (g_wbWake) SetEvent(g_wbWake);
}

RECT WidgetsButtonRect(HWND taskbar) {
    AcquireSRWLockShared(&g_wbLock);
    RECT r = (g_wbRectBar && g_wbRectBar == taskbar) ? g_wbRect : RECT{};
    ReleaseSRWLockShared(&g_wbLock);
    return r;
}

RECT XamlTrayRect(HWND taskbar) {
    AcquireSRWLockShared(&g_wbLock);
    RECT r = (g_wbRectBar && g_wbRectBar == taskbar) ? g_xamlTrayRect : RECT{};
    ReleaseSRWLockShared(&g_wbLock);
    return r;
}

void ApplyTipTheme(HWND tip) {
    if (!tip) return;
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    static auto setTheme = ux ? (SetWindowThemeFn)GetProcAddress(ux, "SetWindowTheme") : nullptr;
    if (setTheme) {
        setTheme(tip, g_light ? L"Explorer" : L"DarkMode_Explorer", nullptr);
        SendMessageW(tip, WM_THEMECHANGED, 0, 0);
    }
}

HFONT MakeFont(int px, int weight, const wchar_t* face, const wchar_t* fallback, int fallbackPx = 0) {
    for (const wchar_t* f : { face, fallback }) {
        int h_px = (f == fallback && fallbackPx > 0) ? fallbackPx : px;
        HFONT h = CreateFontW(-h_px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH, f);
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ o = SelectObject(dc, h);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, o);
        DeleteDC(dc);
        if (!_wcsicmp(got, f) || f == fallback) return h;
        DeleteObject(h);
    }
    return nullptr;
}

struct Mask {
    int w = 0, h = 0;
    std::vector<BYTE> a;
};

Mask RenderMask(const std::wstring& s, HFONT font, bool darkOnLight) {
    Mask m;
    if (s.empty()) return m;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ of = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
    int W = sz.cx + 8, H = sz.cy + 8;
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ ob = SelectObject(dc, bmp);
    memset(bits, darkOnLight ? 0xFF : 0x00, static_cast<size_t>(W) * H * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, darkOnLight ? RGB(0, 0, 0) : RGB(255, 255, 255));
    TextOutW(dc, 4, 4, s.c_str(), static_cast<int>(s.size()));
    GdiFlush();
    auto* p = static_cast<DWORD*>(bits);
    auto cover = [&](DWORD v) -> BYTE {
        int c = static_cast<int>((v & 0xFF) + ((v >> 8) & 0xFF) + ((v >> 16) & 0xFF)) / 3;
        return static_cast<BYTE>(darkOnLight ? 255 - c : c);
    };
    int x0 = W, y0 = H, x1 = -1, y1 = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (cover(p[y * W + x])) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 >= 0) {
        m.w = x1 - x0 + 1;
        m.h = y1 - y0 + 1;
        m.a.resize(static_cast<size_t>(m.w) * m.h);
        for (int y = 0; y < m.h; y++)
            for (int x = 0; x < m.w; x++) m.a[y * m.w + x] = cover(p[(y0 + y) * W + x0 + x]);
    }
    SelectObject(dc, ob);
    SelectObject(dc, of);
    DeleteObject(bmp);
    DeleteDC(dc);
    return m;
}

struct Rgb { int r, g, b; };

struct Canvas {
    int w, h;
    std::vector<DWORD> px;
    Canvas(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, 0) {}
    void Blend(int x, int y, Rgb c, int a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        DWORD d = px[y * w + x];
        int inv = 255 - a;
        int da = d >> 24, dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
        int oa = a + da * inv / 255;
        int orr = c.r * a / 255 + dr * inv / 255;
        int og = c.g * a / 255 + dg * inv / 255;
        int ob = c.b * a / 255 + db * inv / 255;
        px[y * w + x] = (static_cast<DWORD>(oa) << 24) | (static_cast<DWORD>(orr) << 16) |
                        (static_cast<DWORD>(og) << 8) | static_cast<DWORD>(ob);
    }
    void Draw(const Mask& m, int x, int y, Rgb c, int alpha) {
        for (int j = 0; j < m.h; j++)
            for (int i = 0; i < m.w; i++) Blend(x + i, y + j, c, m.a[j * m.w + i] * alpha / 255);
    }
};

struct Piece { Mask m; Rgb color; int alpha; int gapAfter; };

int FixedMinWidth(HWND taskbar, HFONT icons, HFONT text) {
    static int cachedDpi = 0;
    static bool cachedArabic = false;
    static int cachedW = 0;

    int dpi = DpiFor(taskbar);
    bool isArabic = false;
    for (wchar_t c : g_label) {
        if (c >= 0x0600 && c <= 0x06FF) { isArabic = true; break; }
    }
    if (cachedW > 0 && cachedDpi == dpi && cachedArabic == isArabic) return cachedW;

    auto px = [&](int v) { return Px(taskbar, v); };
    int iconW = RenderMask(std::wstring(1, 0xE708), icons, g_light).w;
    int maxLabelW = 0;
    if (isArabic) {
        for (const wchar_t* s : { L"الفجر", L"الظهر", L"العصر", L"المغرب", L"العشاء", L"الإقامة" }) {
            maxLabelW = std::max(maxLabelW, RenderMask(s, text, g_light).w);
        }
    } else {
        for (const wchar_t* s : { L"Fajr", L"Dhuhr", L"Asr", L"Maghrib", L"Isha", L"Iqamah" }) {
            maxLabelW = std::max(maxLabelW, RenderMask(s, text, g_light).w);
        }
    }
    int maxTimeW = RenderMask(L"88:88:88", text, g_light).w;

    cachedDpi = dpi;
    cachedArabic = isArabic;
    cachedW = px(8) * 2 + iconW + px(6) + maxLabelW + px(5) + maxTimeW;
    return cachedW;
}

std::vector<Piece> Layout(HWND taskbar, int& width, int& contentWidth) {
    auto px = [&](int v) { return Px(taskbar, v); };
    Rgb fg = g_light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    Rgb accent = g_light ? Rgb{ 0, 120, 212 } : Rgb{ 96, 205, 255 };
    HFONT icons = MakeFont(px(16), FW_NORMAL, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    HFONT text = MakeFont(px(13), FW_NORMAL, L"Segoe UI Variable Text", L"Segoe UI", px(12));

    std::vector<Piece> out;
    Rgb tc = g_accent ? accent : fg;
    bool hasText = !g_label.empty() || !g_timeText.empty();
    out.push_back({ RenderMask(std::wstring(1, g_iconGlyph), icons, g_light), tc, 255, hasText ? px(6) : 0 });
    if (!g_label.empty()) {
        out.push_back({ RenderMask(g_label, text, g_light), tc, 255, g_timeText.empty() ? 0 : px(5) });
    }
    if (!g_timeText.empty()) {
        out.push_back({ RenderMask(g_timeText, text, g_light), tc, 255, 0 });
    }

    int minW = hasText ? FixedMinWidth(taskbar, icons, text) : 0;
    DeleteObject(icons);
    DeleteObject(text);

    contentWidth = 0;
    for (auto& p : out) contentWidth += p.m.w + p.gapAfter;
    width = std::max(px(8) * 2 + contentWidth, minW);
    return out;
}

void PaintBar(BarInstance& b) {
    if (!b.wnd || !b.taskbar) return;
    RECT bar{};
    dock_host::BarRect(b.taskbar, &bar);
    int H = bar.bottom - bar.top;
    int W = 0, contentW = 0;
    auto pieces = Layout(b.taskbar, W, contentW);
    if (W <= 0 || H <= 0) return;
    Canvas cv(W, H);
    auto px = [&](int v) { return Px(b.taskbar, v); };

    for (auto& p : cv.px) p = 0x01000000;
    auto roundRect = [&](int inset, int r, Rgb c, int a) {
        for (int y = inset; y < H - inset; y++)
            for (int x = 0; x < W; x++) {
                int dx = x < r ? r - x : (x >= W - r ? x - (W - r - 1) : 0);
                int dy = y < inset + r ? inset + r - y : (y >= H - inset - r ? y - (H - inset - r - 1) : 0);
                if (dx * dx + dy * dy <= r * r) cv.Blend(x, y, c, a);
            }
    };
    // over the desktop picture: a card of its own, like the dock's islands
    const bool dock = dock_host::IsDock(b.taskbar);
    const int boxInset = dock ? 0 : px(4);  // the whole card on the dock
    if (dock)
        dock_host::DrawCard(W, H, px(dock_host::CardLook(g_systemLight).radius), dock_host::CardLook(g_systemLight), dock_glass::Get(b.wnd),
                            [&](int x, int y, COLORREF c, int a) { cv.Blend(x, y, { GetRValue(c), GetGValue(c), GetBValue(c) }, a); });
    else if (g_background) roundRect(px(4), px(6), g_light ? Rgb{ 243, 243, 243 } : Rgb{ 32, 32, 32 }, 240);
    if (g_boxAlpha > 0) roundRect(boxInset, px(6), Rgb{ GetRValue(g_boxColor), GetGValue(g_boxColor), GetBValue(g_boxColor) }, g_boxAlpha);
    if (b.hover) roundRect(boxInset, px(4), g_light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 }, g_light ? 20 : 26);
    if (g_moveMode) {
        int inset = px(4);
        Rgb bc{ 245, 191, 36 };
        int ba = b.dragging ? 230 : 150;
        for (int x = 1; x < W - 1; x++) {
            cv.Blend(x, inset, bc, ba);
            cv.Blend(x, H - inset - 1, bc, ba);
        }
        for (int y = inset; y < H - inset; y++) {
            cv.Blend(1, y, bc, ba);
            cv.Blend(W - 2, y, bc, ba);
        }
    }

    int x = (W - contentW) / 2;
    for (auto& p : pieces) {
        cv.Draw(p.m, x, (H - p.m.h) / 2, p.color, p.alpha);
        x += p.m.w + p.gapAfter;
    }

    if (g_updateDot) {
        int r = std::max(2, px(3));
        int cx = W - px(5);
        int cy = px(7);
        Rgb dotCol{ 34, 197, 94 };
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++)
                if (dx * dx + dy * dy <= r * r) cv.Blend(cx + dx, cy + dy, dotCol, 240);
    }

    if (dock) dock_host::ClipToCard(cv.px, W, H, px(dock_host::CardLook(g_systemLight).radius));

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    memcpy(bits, cv.px.data(), static_cast<size_t>(W) * H * 4);
    HGDIOBJ ob = SelectObject(mem, bmp);
    b.size = { W, H };
    SIZE sz{ W, H };
    POINT src{ 0, 0 };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(b.wnd, screen, nullptr, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    b.lastW = -1;
}

bool RepositionBar(BarInstance& b) {
    if (!b.wnd || !IsWindow(b.wnd) || !b.taskbar || !IsWindow(b.taskbar)) return false;
    if (dock_host::IsDock(b.taskbar)) {
        RECT strip{};
        if (!dock_host::BarRect(b.taskbar, &strip)) {  // the islands are hidden: so is the widget, until they are back
            if (IsWindowVisible(b.wnd)) ShowWindow(b.wnd, SW_HIDE);
            return true;
        }
        const int dockDpi = DpiFor(b.taskbar);
        if (dockDpi != b.lastDpi || b.size.cy != strip.bottom - strip.top) {
            b.lastDpi = dockDpi;
            PaintBar(b);
        }
        const dock_host::Look look = dock_host::CardLook(g_systemLight);
        taskbar_order::PlaceOnDock(b.taskbar, b.wnd, kClass, b.size);
        if (dock_glass::Refresh(b.wnd, look.glass, MulDiv(8, dockDpi, 96))) PaintBar(b);
        return true;
    }
    RECT bar{};
    GetWindowRect(b.taskbar, &bar);
    if (bar.bottom - bar.top > bar.right - bar.left) return false;

    int dpi = DpiFor(b.taskbar);
    if (dpi != b.lastDpi) {
        b.lastDpi = dpi;
        PaintBar(b);
    }

    auto px = [&](int v) { return Px(b.taskbar, v); };
    bool rtl = (GetWindowLongW(b.taskbar, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;

    RECT tr{};
    int edge = rtl ? bar.left : bar.right;

    if (b.isPrimary) {
        HWND tray = FindWindowExW(b.taskbar, nullptr, L"TrayNotifyWnd", nullptr);
        if (!tray) return true;
        GetWindowRect(tray, &tr);
        edge = rtl ? tr.right : tr.left;
        RECT xtr = XamlTrayRect(b.taskbar);
        if (xtr.right > xtr.left && xtr.top < bar.bottom && xtr.bottom > bar.top) {
            int barMid = (bar.left + bar.right) / 2;
            if (rtl) { if (xtr.right > edge && xtr.right < barMid) edge = xtr.right; }
            else     { if (xtr.left < edge && xtr.left > barMid) edge = xtr.left; }
        }
    } else {
        // Secondary taskbar: check for clock/tray child windows, or reserve space for Win11 XAML clock.
        bool foundClock = false;
        for (const wchar_t* cls : { L"TrayNotifyWnd", L"ClockButton", L"TrayClockWClass" }) {
            HWND clk = FindWindowExW(b.taskbar, nullptr, cls, nullptr);
            if (clk && IsWindowVisible(clk)) {
                GetWindowRect(clk, &tr);
                if (tr.right > tr.left) {
                    edge = rtl ? tr.right : tr.left;
                    foundClock = true;
                    break;
                }
            }
        }
        if (!foundClock) {
            bool isWin11 = FindWindowExW(b.taskbar, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr) != nullptr;
            int reserve = isWin11 ? px(80) : px(8);
            edge = rtl ? (bar.left + reserve) : (bar.right - reserve);
        }
    }

    if (b.isPrimary && !rtl) {
        for (const wchar_t* cls : { L"ShellFeedsTaskbarViewWindow", L"DynamicContent2" }) {
            HWND feeds = FindWindowExW(b.taskbar, nullptr, cls, nullptr);
            if (!feeds || !IsWindowVisible(feeds)) continue;
            RECT fr{};
            GetWindowRect(feeds, &fr);
            if (fr.left < edge && fr.right > fr.left) edge = fr.left;
        }
    }

    RECT wb = b.isPrimary ? WidgetsButtonRect(b.taskbar) : RECT{};
    RECT wr{};
    // Sit right after the widget before this one in the shared order (or by the tray when it is the first).
    int dockEdge = taskbar_order::EdgeAfterPredecessors(b.taskbar, b.wnd, kClass, edge, bar, rtl);
    if (wb.right > wb.left && wb.top < bar.bottom && wb.bottom > bar.top &&
        (rtl ? (wb.left < dockEdge + b.size.cx + px(4) && wb.right > dockEdge)
             : (wb.right > dockEdge - b.size.cx - px(4) && wb.left < dockEdge)))
        dockEdge = rtl ? wb.right : wb.left;
    // On a right-to-left taskbar the client x of a window is its screen right edge, so this works for both.
    POINT dp{ dockEdge, bar.top };
    ScreenToClient(b.taskbar, &dp);
    int left = dp.x - b.size.cx - px(4);

    if (b.isPrimary) {
        DWORD customOffset = 0, sz = sizeof(customOffset);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\AdhanTaskbarMonitor", L"TaskbarOffset",
                         RRF_RT_REG_DWORD, nullptr, &customOffset, &sz) == ERROR_SUCCESS) {
            left -= px(static_cast<int>(customOffset));
        }
    }

    if (b.rebar && IsWindow(b.rebar)) {
        RECT rr{};
        GetWindowRect(b.rebar, &rr);
        POINT tl{ rtl ? rr.right : rr.left, rr.top };
        ScreenToClient(b.taskbar, &tl);
        if (tl.x + (rr.right - rr.left) > left && left > tl.x)
            MoveWindow(b.rebar, tl.x, tl.y, left - tl.x, rr.bottom - rr.top, TRUE);
    }

    bool covered = GetWindow(b.wnd, GW_HWNDPREV) != nullptr;
    if (!covered && EqualRect(&tr, &b.lastTray) && EqualRect(&bar, &b.lastBar) && EqualRect(&wb, &b.lastWidgets) &&
        EqualRect(&wr, &b.lastBattery) && b.lastW == b.size.cx && b.lastLeft == left)
        return true;

    b.lastTray = tr;
    b.lastWidgets = wb;
    b.lastBattery = wr;
    b.lastBar = bar;
    b.lastW = b.size.cx;
    b.lastLeft = left;
    RECT before{}, after{};
    GetWindowRect(b.wnd, &before);
    SetWindowPos(b.wnd, HWND_TOP, left, 0, b.size.cx, b.size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    GetWindowRect(b.wnd, &after);
    if (!EqualRect(&before, &after)) taskbar_order::BroadcastReflow();  // the widgets after this one follow at once
    return true;
}

// On the dock the widget follows RustyFiles' theme and colours, on a taskbar the Windows theme.
void FollowLook(bool repaint) {
    bool onDock = false;
    for (auto& bar : g_bars) onDock = onDock || dock_host::IsDock(bar->taskbar);
    bool light = g_systemLight;
    if (onDock) {
        const dock_host::Look look = dock_host::CardLook(g_systemLight);
        light = look.light;
        if (look.revision != g_lookRevision) repaint = true;
        g_lookRevision = look.revision;
    }
    if (light == g_light && !repaint) return;
    g_light = light;
    for (auto& bar : g_bars) {
        ApplyTipTheme(bar->tip);
        PaintBar(*bar);
    }
}

UINT_PTR g_moveIdleTimer = 0;

void CALLBACK MoveIdleTimerProc(HWND, UINT, UINT_PTR, DWORD);

// Edit mode locks itself after a minute without moving the widget.
void TouchMoveMode() {
    if (g_moveIdleTimer) { KillTimer(nullptr, g_moveIdleTimer); g_moveIdleTimer = 0; }
    if (g_moveMode) g_moveIdleTimer = SetTimer(nullptr, 0, taskbar_order::kEditIdleMs, MoveIdleTimerProc);
}

void CALLBACK MoveIdleTimerProc(HWND, UINT, UINT_PTR, DWORD) {
    for (auto& bar : g_bars) {
        if (bar->dragging) { TouchMoveMode(); return; }  // still dragging
    }
    widget::SetMoveMode(false);
}

void RepositionAll() {
    for (auto& bar : g_bars) {
        bar->lastLeft = -1;
        RepositionBar(*bar);
    }
}

LRESULT CALLBACK WidgetProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* b = reinterpret_cast<BarInstance*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == taskbar_order::ReflowMsg()) {
        RepositionAll();
        return 0;
    }
    switch (msg) {
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, g_moveMode ? IDC_SIZEALL : IDC_HAND));
                return TRUE;
            }
            return DefWindowProcW(h, msg, wp, lp);
        case WM_LBUTTONDOWN:
            if (b && g_moveMode) {
                b->dragging = true;
                SetCapture(h);
                TouchMoveMode();
                PaintBar(*b);
                return 0;
            }
            return 0;
        case WM_MOUSEMOVE:
            if (b) {
                if (b->dragging && g_moveMode) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    TouchMoveMode();
                    if (taskbar_order::ReorderAt(b->taskbar, b->wnd, kClass, pt)) {
                        RepositionAll();
                    }
                    return 0;
                }
                if (!b->hover) {
                    b->hover = true;
                    TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, h, 0 };
                    TrackMouseEvent(&t);
                    PaintBar(*b);
                    RepositionBar(*b);
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (b) {
                b->hover = false;
                PaintBar(*b);
                RepositionBar(*b);
            }
            return 0;
        case WM_LBUTTONUP:
            if (b && b->dragging) {
                b->dragging = false;
                ReleaseCapture();
                PaintBar(*b);
                return 0;
            }
            if (b && b->tip) SendMessageW(b->tip, TTM_POP, 0, 0);
            if (!g_moveMode) PostMessageW(g_notify, g_clickMsg, 0, reinterpret_cast<LPARAM>(h));
            return 0;
        case WM_CAPTURECHANGED:
            if (b && b->dragging) {
                b->dragging = false;
                PaintBar(*b);
            }
            return 0;
        case WM_RBUTTONUP:
            if (b && b->tip) SendMessageW(b->tip, TTM_POP, 0, 0);
            PostMessageW(g_notify, g_clickMsg, 1, reinterpret_cast<LPARAM>(h));
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void DestroyBar(BarInstance& b) {
    if (b.rebar && IsWindow(b.rebar) && b.taskbar && IsWindow(b.taskbar)) {
        RECT r{};
        GetClientRect(b.taskbar, &r);
        PostMessageW(b.taskbar, WM_SIZE, SIZE_RESTORED, MAKELPARAM(r.right, r.bottom));
    }
    b.rebar = nullptr;
    if (b.tip) { DestroyWindow(b.tip); b.tip = nullptr; }
    if (b.wnd) { DestroyWindow(b.wnd); b.wnd = nullptr; }
}

std::unique_ptr<BarInstance> CreateBar(HWND taskbar, bool isPrimary) {
    if (!taskbar || !IsWindow(taskbar) || !IsWindowVisible(taskbar)) return nullptr;
    const bool dock = dock_host::IsDock(taskbar);
    RECT tb{};
    dock_host::BarRect(taskbar, &tb);
    if (tb.bottom - tb.top > tb.right - tb.left) return nullptr;
    if (isPrimary && !dock && !FindWindowExW(taskbar, nullptr, L"TrayNotifyWnd", nullptr)) return nullptr;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = WidgetProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        registered = RegisterClassExW(&wc) != 0;
    }

    auto b = std::make_unique<BarInstance>();
    b->taskbar = taskbar;
    b->isPrimary = isPrimary;
    b->rebar = (isPrimary && !dock && !FindWindowExW(taskbar, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr))
                   ? FindWindowExW(taskbar, nullptr, L"ReBarWindow32", nullptr)
                   : nullptr;

    b->wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | (dock ? WS_EX_TOPMOST | WS_EX_TOOLWINDOW : 0), kClass, L"",
                             dock ? WS_POPUP : WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1, dock ? nullptr : taskbar,
                             nullptr, g_inst, nullptr);
    if (!b->wnd) return nullptr;
    SetWindowLongPtrW(b->wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(b.get()));

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);
    b->tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                             0, 0, 0, 0, g_notify, nullptr, g_inst, nullptr);
    if (b->tip) {
        ApplyTipTheme(b->tip);
        TTTOOLINFOW ti{ sizeof(ti) };
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = g_notify;
        ti.uId = reinterpret_cast<UINT_PTR>(b->wnd);
        ti.lpszText = const_cast<wchar_t*>(g_tipText.empty() ? L"مواقيت الصلاة" : g_tipText.c_str());
        SendMessageW(b->tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        SendMessageW(b->tip, TTM_SETMAXTIPWIDTH, 0, 600);
    }

    if (isPrimary && !dock) WatchWidgetsButton(taskbar);
    b->lastDpi = DpiFor(taskbar);
    PaintBar(*b);
    b->lastW = -1;
    RepositionBar(*b);
    if (!dock) ShowWindow(b->wnd, SW_SHOWNOACTIVATE);
    return b;
}

struct EnumTaskbarsCtx {
    std::vector<std::pair<HWND, bool>> list;
};

BOOL CALLBACK EnumSecondaryProc(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<EnumTaskbarsCtx*>(lp);
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, 64) && wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 && IsWindowVisible(hwnd)) {
        ctx->list.push_back({ hwnd, false });
    }
    return TRUE;
}

std::vector<std::pair<HWND, bool>> FindAllTaskbars() {
    EnumTaskbarsCtx ctx;
    HWND primary = dock_host::PrimaryTaskbar();
    if (primary && IsWindowVisible(primary)) {
        ctx.list.push_back({ primary, true });
    }
    EnumWindows(EnumSecondaryProc, reinterpret_cast<LPARAM>(&ctx));
    dock_host::AddDocks(ctx.list);
    monitors::Filter(ctx.list);  // only the screen the user picked, if any
    return ctx.list;
}

}  // namespace

namespace widget {

bool Create(HINSTANCE inst, HWND notifyWnd, UINT clickMsg, bool lightTheme) {
    Destroy();
    g_inst = inst;
    g_notify = notifyWnd;
    g_clickMsg = clickMsg;
    g_systemLight = g_light = lightTheme;
    return Reposition();
}

void Destroy() {
    if (g_wbWake) WatchWidgetsButton(nullptr);
    for (auto& b : g_bars) DestroyBar(*b);
    g_bars.clear();
}

bool Alive() {
    if (g_bars.empty()) return false;
    for (const auto& b : g_bars) {
        if (b->wnd && IsWindow(b->wnd) && b->taskbar && IsWindow(b->taskbar)) return true;
    }
    return false;
}

RECT ScreenRect(HWND widgetWnd) {
    RECT r{};
    if (widgetWnd && IsWindow(widgetWnd)) {
        GetWindowRect(widgetWnd, &r);
        return r;
    }
    if (!g_bars.empty() && g_bars[0]->wnd && IsWindow(g_bars[0]->wnd)) {
        GetWindowRect(g_bars[0]->wnd, &r);
    }
    return r;
}

void SetDisplay(wchar_t iconGlyph, const std::wstring& label, const std::wstring& timeText,
                bool accent, COLORREF boxColor, int boxAlpha, const std::wstring& tooltip) {
    bool visualChanged = (iconGlyph != g_iconGlyph || label != g_label || timeText != g_timeText ||
                          accent != g_accent || boxColor != g_boxColor || boxAlpha != g_boxAlpha);
    g_iconGlyph = iconGlyph;
    g_label = label;
    g_timeText = timeText;
    g_accent = accent;
    g_boxColor = boxColor;
    g_boxAlpha = boxAlpha;

    if (tooltip != g_tipText) {
        g_tipText = tooltip;
        for (auto& b : g_bars) {
            if (!b->tip) continue;
            TTTOOLINFOW ti{ sizeof(ti) };
            ti.hwnd = g_notify;
            ti.uId = reinterpret_cast<UINT_PTR>(b->wnd);
            ti.lpszText = const_cast<wchar_t*>(g_tipText.c_str());
            SendMessageW(b->tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        }
    }
    if (visualChanged) {
        for (auto& b : g_bars) {
            PaintBar(*b);
            RepositionBar(*b);
        }
    }
}

void SetLightTheme(bool light) {
    g_systemLight = light;
    FollowLook(true);
}

void SetUpdateAvailable(bool on) {
    if (g_updateDot != on) {
        g_updateDot = on;
        for (auto& b : g_bars) PaintBar(*b);
    }
}

void SetBackground(bool on) {
    g_background = on;
    for (auto& b : g_bars) PaintBar(*b);
}

void SetMoveMode(bool on) {
    g_moveMode = on;
    for (auto& b : g_bars) {
        if (b->dragging && GetCapture() == b->wnd) ReleaseCapture();
        b->dragging = false;
        PaintBar(*b);
    }
    TouchMoveMode();
}

bool IsMoveMode() { return g_moveMode; }

bool Reposition() {
    dock_host::Watch([] { Reposition(); });
    auto found = FindAllTaskbars();

    // Remove bars whose taskbar disappeared or became invalid.
    for (auto it = g_bars.begin(); it != g_bars.end();) {
        bool keep = false;
        for (const auto& f : found) {
            if (f.first == (*it)->taskbar && f.second == (*it)->isPrimary) {
                keep = true;
                break;
            }
        }
        if (!keep || !(*it)->wnd || !IsWindow((*it)->wnd)) {
            DestroyBar(**it);
            it = g_bars.erase(it);
        } else {
            ++it;
        }
    }

    // Add bars for newly connected monitors/taskbars.
    for (const auto& f : found) {
        bool exists = false;
        for (const auto& b : g_bars) {
            if (b->taskbar == f.first) { exists = true; break; }
        }
        if (!exists) {
            auto nb = CreateBar(f.first, f.second);
            if (nb) g_bars.push_back(std::move(nb));
        }
    }

    // Reposition all active bars.
    for (auto it = g_bars.begin(); it != g_bars.end();) {
        if (!RepositionBar(**it)) {
            DestroyBar(**it);
            it = g_bars.erase(it);
        } else {
            ++it;
        }
    }

    FollowLook(false);
    return !g_bars.empty();
}

}  // namespace widget
