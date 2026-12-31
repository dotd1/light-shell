// light-shell on   stops Windows' ShellAppRuntime and takes its place: a shell window, a tiny Alt+Tab and Win+arrow snapping (about 2 MB).
//                  Also starts the app launcher from the folder next to this one.
// light-shell solo same, and also stops WinRust (taskbar, desktop, watchdogs). The launcher then shows the tray icons,
//                  and this program handles the volume keys, Win+E and Win+R.
// light-shell off  closes all of that, starts WinRust again if it was stopped, and starts ShellAppRuntime again.
// Only for a desktop where another program (WinRust) already provides the taskbar. Changes no files or settings, so
// signing out or restarting always brings the normal one back.
#include <windows.h>
#include <dwmapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <share.h>
#include <string>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>
struct Item { HWND window; HICON icon; wchar_t title[96]; };
static FILE* g_log; static UINT g_quit, g_hook; static HWND g_main, g_list; static HINSTANCE g_inst;
static std::vector<Item> g_items; static int g_pick; static HFONT g_font; static int g_row = 34;
enum { kNext = 1, kPrev = 2, kLife = 1, kAlt = 2, kShow = 3 };

static BOOL CALLBACK Add(HWND h, LPARAM) {
    if (!IsWindowVisible(h) || h == g_list) return TRUE;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (!(ex & WS_EX_APPWINDOW) && ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || GetWindow(h, GW_OWNER))) return TRUE;
    DWORD cloaked = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)); if (cloaked) return TRUE;
    wchar_t cls[32] = {}; GetClassNameW(h, cls, 32);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd")) return TRUE;
    Item it = {}; it.window = h; if (!InternalGetWindowText(h, it.title, 96)) return TRUE;
    g_items.push_back(it); return g_items.size() < 24;
}
static std::vector<HWND> g_mru;  // most recent first; minimized windows drop to the bottom of the z-order, so track it ourselves
static void Touch(HWND h) {
    if (!h) return;
    g_mru.erase(std::remove(g_mru.begin(), g_mru.end(), h), g_mru.end()); g_mru.insert(g_mru.begin(), h);
    if (g_mru.size() > 32) g_mru.pop_back();
}
static size_t Rank(HWND h) { return size_t(std::find(g_mru.begin(), g_mru.end(), h) - g_mru.begin()); }
static void LoadIcons() {
    for (Item& it : g_items) {
        DWORD_PTR r = 0;
        SendMessageTimeoutW(it.window, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 30, &r);
        if (!r) r = GetClassLongPtrW(it.window, GCLP_HICONSM);
        if (!r) r = GetClassLongPtrW(it.window, GCLP_HICON);
        it.icon = reinterpret_cast<HICON>(r);
    }
}
static void Finish(bool go) {
    KillTimer(g_main, kAlt); KillTimer(g_main, kShow);
    if (g_list) { DestroyWindow(g_list); g_list = nullptr; }
    if (go && g_pick >= 0 && g_pick < int(g_items.size())) {
        const HWND h = g_items[g_pick].window;
        if (IsIconic(h)) ShowWindowAsync(h, SW_RESTORE);
        const BOOL ok = SetForegroundWindow(h); fprintf(g_log, "switch ok=%d of %zu\n", ok, g_items.size()); fflush(g_log);
    }
    g_items.clear(); g_items.shrink_to_fit();
}
static LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc);
        SetDCBrushColor(dc, RGB(24, 24, 28)); FillRect(dc, &rc, HBRUSH(GetStockObject(DC_BRUSH)));
        HGDIOBJ old = SelectObject(dc, g_font); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(240, 240, 240));
        for (int i = 0; i < int(g_items.size()); ++i) {
            RECT r = {6, 6 + i * g_row, rc.right - 6, 6 + (i + 1) * g_row};
            if (i == g_pick) { SetDCBrushColor(dc, RGB(60, 90, 160)); FillRect(dc, &r, HBRUSH(GetStockObject(DC_BRUSH))); }
            const int s = g_row / 2; if (g_items[i].icon) DrawIconEx(dc, r.left + 8, r.top + (g_row - s) / 2, g_items[i].icon, s, s, 0, nullptr, DI_NORMAL);
            r.left += g_row + 4; DrawTextW(dc, g_items[i].title, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        SelectObject(dc, old); EndPaint(h, &ps); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void Step(int by) {
    if (g_items.empty()) {
        EnumWindows(Add, 0); if (g_items.empty()) return;
        std::stable_sort(g_items.begin(), g_items.end(), [](const Item& a, const Item& b) { return Rank(a.window) < Rank(b.window); });
        g_pick = g_items[0].window == GetForegroundWindow() ? 0 : -1;
        if (g_pick < 0 && by < 0) g_pick = 0;
        SetTimer(g_main, kAlt, 15, nullptr); SetTimer(g_main, kShow, 150, nullptr);  // a quick tap never draws the list
    }
    const int n = int(g_items.size()); g_pick = ((g_pick + by) % n + n) % n;
    if (g_list) InvalidateRect(g_list, nullptr, FALSE);
}
static bool g_solo; static UINT g_soloMsg;
constexpr const wchar_t* kLauncher = L"mini-launcher\\mini-launcher.exe";
static bool Start(const std::wstring& exe, const wchar_t* args, DWORD flags = 0) {
    std::wstring line = L"\"" + exe + L"\" " + args; const std::wstring dir = exe.substr(0, exe.rfind(L'\\'));
    STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, flags, nullptr, dir.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
}
// Starts a program from a folder next to this program's own folder.
static std::wstring Near(const wchar_t* program) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH); std::wstring p = self;
    p.resize(p.rfind(L'\\')); p.resize(p.rfind(L'\\') + 1); return p + program;
}
static bool StartNear(const wchar_t* program, const wchar_t* args) { return Start(Near(program), args); }
// WinRust's taskbar normally handles the volume keys, so solo mode does it: same 4% steps, no on-screen display.
constexpr int kVolume = 100;  // hotkey ids kVolume + 0..2 are the keys VK_VOLUME_MUTE, _DOWN, _UP
static void VolumeKeys(HWND h, bool on) {
    for (int i = 0; i < 3; ++i) { if (!on) UnregisterHotKey(h, kVolume + i); else if (!RegisterHotKey(h, kVolume + i, 0, UINT(VK_VOLUME_MUTE + i))) fprintf(g_log, "volume key %d is taken\n", i); }
}
static void ChangeVolume(int key) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
    IMMDeviceEnumerator* all = nullptr; IMMDevice* device = nullptr; IAudioEndpointVolume* volume = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) && SUCCEEDED(all->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&volume)))) {
        BOOL mute = FALSE; float level = 0;
        if (key == 0) { if (SUCCEEDED(volume->GetMute(&mute))) volume->SetMute(!mute, nullptr); }
        else if (SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level))) { level += key == 2 ? 0.04f : -0.04f; volume->SetMasterVolumeLevelScalar(level < 0 ? 0 : level > 1 ? 1 : level, nullptr); }
    }
    if (volume) volume->Release();
    if (device) device->Release();
    if (all) all->Release();
    CoUninitialize();
}
// Win+arrows, normally ShellAppRuntime's job. Windows keeps those hotkeys to itself, so a keyboard hook has to spot them.
// Nothing here ever minimizes a window. Win+Shift+Left/Right (move to the other monitor) still works by itself.
struct Snapped { HWND window; RECT before, now; int x, y; };  // x, y: 0 left/top half, 1 all of it, 2 right/bottom half
static std::vector<Snapped> g_snaps;
static void Place(HWND h, const RECT& to) {
    for (int i = 0; i < 2; ++i) {  // twice: a monitor with other scaling changes the size and the invisible border
        RECT w, f; if (!GetWindowRect(h, &w)) return;
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &f, sizeof(f)))) f = w;
        const int x = to.left + w.left - f.left, y = to.top + w.top - f.top;
        SetWindowPos(h, nullptr, x, y, to.right + w.right - f.right - x, to.bottom + w.bottom - f.bottom - y, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
static void PlaceExact(HWND h, const RECT& r) { for (int i = 0; i < 2; ++i) SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE); }
static bool Beside(const MONITORINFO& from, int by, MONITORINFO& to) {
    const RECT& r = from.rcMonitor; const HMONITOR m = MonitorFromPoint({by < 0 ? r.left - 1 : r.right, (r.top + r.bottom) / 2}, MONITOR_DEFAULTTONULL);
    return m && GetMonitorInfoW(m, &to);
}
static void Snap(int key) {
    const HWND h = GetForegroundWindow(); const LONG_PTR style = h ? GetWindowLongPtrW(h, GWL_STYLE) : 0;
    if (!(style & WS_THICKFRAME) || IsIconic(h) || IsHungAppWindow(h)) return;  // fixed size, or a borderless game
    MONITORINFO mi = {sizeof(mi)}, next = {sizeof(next)}; RECT r; if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi) || !GetWindowRect(h, &r)) return;
    if ((style & WS_CAPTION) != WS_CAPTION && !IsZoomed(h) && EqualRect(&r, &mi.rcMonitor)) return;  // borderless full screen
    std::erase_if(g_snaps, [](const Snapped& s) { return !IsWindow(s.window); });
    const int by = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0; const bool big = IsZoomed(h);
    if (big) { if (key == VK_UP) return; ShowWindow(h, SW_RESTORE); if (key == VK_DOWN || !GetWindowRect(h, &r)) return; }
    auto it = std::find_if(g_snaps.begin(), g_snaps.end(), [h](const Snapped& s) { return s.window == h; });
    if (it != g_snaps.end() && !EqualRect(&it->now, &r)) { g_snaps.erase(it); it = g_snaps.end(); }  // moved by hand since
    const bool snapped = it != g_snaps.end(); Snapped s = snapped ? *it : Snapped{h, r, r, 1, 1};
    if (by) {
        if (big || !snapped) { s.x = 1 + by; s.y = 1; }
        else if (s.x == 1 + by) { if (!Beside(mi, by, next)) return; mi = next; s.x = 1 - by; }  // on to the next monitor
        else if (s.y == 1) { const RECT back = s.before; g_snaps.erase(it); PlaceExact(h, back); return; }
        else s.x = 1 + by;
    } else if (key == VK_UP) {
        if (!snapped || s.y == 0) { if (style & WS_MAXIMIZEBOX) ShowWindow(h, SW_MAXIMIZE); return; }
        --s.y;
    } else { if (!snapped || s.y == 2) return; ++s.y; }
    RECT to = mi.rcWork; const LONG cx = (to.left + to.right) / 2, cy = (to.top + to.bottom) / 2;
    if (s.x == 0) to.right = cx; else if (s.x == 2) to.left = cx;
    if (s.y == 0) to.bottom = cy; else if (s.y == 2) to.top = cy;
    Place(h, to); GetWindowRect(h, &s.now); if (snapped) *it = s; else g_snaps.push_back(s);
}
constexpr UINT kSnap = WM_APP + 1;
// Only looks and passes every key on. It has its own thread, so a busy Alt+Tab list can never hold up typing or a game.
static LRESULT CALLBACK OnKey(int code, WPARAM w, LPARAM l) {
    static int held; const int key = code == HC_ACTION ? int(reinterpret_cast<KBDLLHOOKSTRUCT*>(l)->vkCode) : 0;
    if (key >= VK_LEFT && key <= VK_DOWN) {
        auto down = [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; };
        if (w == WM_KEYUP || w == WM_SYSKEYUP) { if (held == key) held = 0; }
        else if (held != key) {  // not auto-repeat
            held = key;
            if ((down(VK_LWIN) || down(VK_RWIN)) && !down(VK_CONTROL) && !down(VK_MENU) && !down(VK_SHIFT)) PostMessageW(g_main, kSnap, WPARAM(key), 0);
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
static DWORD WINAPI KeyThread(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    if (!SetWindowsHookExW(WH_KEYBOARD_LL, OnKey, g_inst, 0)) { fprintf(g_log, "Win+arrows: error %lu\n", GetLastError()); return 1; }
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
    return 0;
}
static std::wstring Programs(const wchar_t* tail);
constexpr int kFiles = 110, kRun = 111;  // Win+E opens a folder window, Win+R the launcher
static void SoloKeys(HWND h, bool on) {
    VolumeKeys(h, on);
    if (!on) { UnregisterHotKey(h, kFiles); UnregisterHotKey(h, kRun); return; }
    const BOOL e = RegisterHotKey(h, kFiles, MOD_WIN | MOD_NOREPEAT, 'E'), r = RegisterHotKey(h, kRun, MOD_WIN | MOD_NOREPEAT, 'R');
    if (!e || !r) fprintf(g_log, "Win+E %d, Win+R %d\n", e, r);
}
static void HoldShellHost(bool on);
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == kSnap) { Snap(int(w)); return 0; }
    if (m == WM_HOTKEY && w == kFiles) { Start(Programs(L"rust-explorer\\rust-explorer.exe"), L""); return 0; }
    if (m == WM_HOTKEY && w == kRun) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(FindWindowW(L"MiniLauncherBox", nullptr), RegisterWindowMessageW(L"MiniLauncherOpen"), 0, 0); return 0; }
    if (m == WM_HOTKEY && w >= kVolume && w < kVolume + 3) { ChangeVolume(int(w) - kVolume); return 0; }
    if (m == g_soloMsg && g_soloMsg) { if (g_solo != (w != 0)) { SoloKeys(h, w != 0); HoldShellHost(w != 0); } g_solo = w != 0; fprintf(g_log, "solo %d\n", g_solo); fflush(g_log); return 1; }
    if (m == g_quit && g_quit) { DestroyWindow(h); return 0; }
    if (m == g_hook && g_hook) { if ((w & 0x7FFF) == HSHELL_WINDOWACTIVATED) Touch(reinterpret_cast<HWND>(l)); return 0; }
    switch (m) {
        case WM_HOTKEY: Step(w == kPrev ? -1 : 1); return 0;
        case WM_TIMER:
            if (w == kLife) {
                if (g_solo && !FindWindowW(L"MiniLauncherBox", nullptr)) { fprintf(g_log, "launcher was gone; starting it again\n"); fflush(g_log); StartNear(kLauncher, L"tray"); }
                // Windows brought the original back by itself: step aside instead of competing with it.
                if (FindWindowW(L"ApplicationManager_DesktopShellWindow", nullptr)) {
                    fprintf(g_log, "the original came back; stepping aside\n"); DestroyWindow(h);
                }
            }
            else if (w == kAlt) {
                if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) Finish(false);
                else if (!(GetAsyncKeyState(VK_MENU) & 0x8000)) Finish(true);
            } else if (w == kShow) {
                KillTimer(h, kShow); if (g_items.empty()) return 0; LoadIcons();
                MONITORINFO mi = {sizeof(mi)}; GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
                const int W = 560, H = int(g_items.size()) * g_row + 12;
                g_list = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"StandInList", L"", WS_POPUP,
                    (mi.rcMonitor.left + mi.rcMonitor.right - W) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom - H) / 2, W, H, nullptr, nullptr, g_inst, nullptr);
                ShowWindow(g_list, SW_SHOWNOACTIVATE); fprintf(g_log, "list shown\n"); fflush(g_log);
            }
            return 0;
        case WM_DESTROY:
            Finish(false); UnregisterHotKey(h, kNext); UnregisterHotKey(h, kPrev); DeregisterShellHookWindow(h); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void Tell(const wchar_t* text) { MessageBoxW(nullptr, text, L"Light mode", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND); }
static void RealPath(wchar_t (&path)[MAX_PATH]) { GetSystemDirectoryW(path, MAX_PATH); wcscat_s(path, L"\\ShellAppRuntime.exe"); }
// The original in this sign-in session, checked by its full path. The caller closes the handle.
static HANDLE FindReal() {
    wchar_t want[MAX_PATH]; RealPath(want);
    DWORD mine = 0; ProcessIdToSessionId(GetCurrentProcessId(), &mine);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), found = nullptr;
    if (snap == INVALID_HANDLE_VALUE) return nullptr;
    PROCESSENTRY32W e = {sizeof(e)};
    for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e)) {
        DWORD session = 0;
        if (_wcsicmp(e.szExeFile, L"ShellAppRuntime.exe") || !ProcessIdToSessionId(e.th32ProcessID, &session) || session != mine) continue;
        HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        wchar_t path[MAX_PATH]; DWORD n = MAX_PATH;
        if (p && QueryFullProcessImageNameW(p, 0, path, &n) && !_wcsicmp(path, want) && WaitForSingleObject(p, 0) == WAIT_TIMEOUT) found = p;
        else if (p) CloseHandle(p);
    }
    CloseHandle(snap); return found;
}
// Ready means its desktop window exists. A copy started while the stand-in held the shell window quits by itself, so
// a process alone proves nothing: keep looking, and start a new one whenever none is left.
static bool StartReal() {
    wchar_t path[MAX_PATH]; RealPath(path);
    for (int i = 0; i < 150; ++i) {
        if (FindWindowW(L"ApplicationManager_DesktopShellWindow", nullptr)) return true;
        if (HANDLE p = FindReal()) CloseHandle(p);
        else {
            STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi = {};
            if (!CreateProcessW(path, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess); Sleep(400);
        }
        Sleep(100);
    }
    return false;
}
// WinRust's parts, found by full path. For rust-explorer only the process that draws the desktop, not folder windows.
static std::wstring Programs(const wchar_t* tail) { wchar_t d[MAX_PATH]; GetEnvironmentVariableW(L"ProgramFiles", d, MAX_PATH); return std::wstring(d) + L"\\" + tail; }
static bool IsPath(HANDLE p, const std::wstring& want) { wchar_t path[MAX_PATH]; DWORD n = MAX_PATH; return QueryFullProcessImageNameW(p, 0, path, &n) && !_wcsicmp(path, want.c_str()); }
static bool OwnedBy(const wchar_t* cls, const std::wstring& exe) {
    DWORD pid = 0; if (HWND h = FindWindowW(cls, nullptr)) GetWindowThreadProcessId(h, &pid);
    HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr; const bool yes = p && IsPath(p, exe); if (p) CloseHandle(p); return yes;
}
static bool HasTaskbar() { return OwnedBy(L"Shell_TrayWnd", Programs(L"topbar\\topbar.exe")); }
// Watchdog first, and nothing waits in between, so none of them gets to restart another.
static int StopWinRust() {
    const std::wstring want[] = {Programs(L"rust-explorer\\rs-shell.exe"), Programs(L"topbar\\topbar.exe"), Programs(L"topbar\\reshell.exe"), Programs(L"rust-explorer\\rust-explorer.exe")};
    DWORD desktop = 0; if (HWND h = FindWindowW(L"Progman", nullptr)) GetWindowThreadProcessId(h, &desktop);
    std::vector<HANDLE> found[4]; HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e = {sizeof(e)};
    for (BOOL more = Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e)) for (int i = 0; i < 4; ++i) {
        const size_t slash = want[i].rfind(L'\\'); if (_wcsicmp(e.szExeFile, want[i].c_str() + slash + 1) || (i == 3 && e.th32ProcessID != desktop)) continue;
        HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (p && IsPath(p, want[i]) && WaitForSingleObject(p, 0) == WAIT_TIMEOUT) found[i].push_back(p); else if (p) CloseHandle(p);
    }
    CloseHandle(snap); int n = 0;
    for (auto& list : found) for (HANDLE p : list) n += TerminateProcess(p, 0) != 0;
    for (auto& list : found) for (HANDLE p : list) { WaitForSingleObject(p, 2000); CloseHandle(p); }
    return n;
}
static void RunTask(const wchar_t* name) { wchar_t d[MAX_PATH]; GetSystemDirectoryW(d, MAX_PATH); Start(std::wstring(d) + L"\\schtasks.exe", (std::wstring(L"/Run /TN ") + name).c_str(), CREATE_NO_WINDOW); }
static void Tray(bool on) {
    if (HWND h = FindWindowW(L"MiniLauncherBox", nullptr)) { DWORD_PTR r; SendMessageTimeoutW(h, RegisterWindowMessageW(L"MiniLauncherTray"), on, 0, SMTO_ABORTIFHUNG, 3000, &r); }
    else if (on) StartNear(kLauncher, L"tray");
}
static bool StartWinRust() {
    Tray(false); RunTask(L"topbar");
    bool bar = false; for (int i = 0; i < 150 && !(bar = HasTaskbar()); ++i) Sleep(100);
    RunTask(L"rs-overlay"); RunTask(L"reshell");
    const std::wstring files = Programs(L"rust-explorer\\rust-explorer.exe");
    bool desk = false; for (int i = 0; i < 80 && !(desk = OwnedBy(L"Progman", files)); ++i) Sleep(100);
    if (!desk) desk = Start(files, L"--desktop");
    return bar && desk;
}
// Things solo mode has no use for. Not here: Time Broker, which Windows restarts and protects, and Task Scheduler needs at boot.
static bool Shows(DWORD pid) {
    struct Look { DWORD pid; bool seen; } look = {pid, false};
    EnumWindows([](HWND h, LPARAM l) -> BOOL { auto& k = *reinterpret_cast<Look*>(l); DWORD p = 0; GetWindowThreadProcessId(h, &p); if (p == k.pid && IsWindowVisible(h)) k.seen = true; return !k.seen; }, LPARAM(&look));
    return look.seen;
}
static bool Service(const wchar_t* name, bool run) {  // false: it is busy, so it may stop if asked again
    SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), s = m ? OpenServiceW(m, name, SERVICE_START | SERVICE_STOP) : nullptr; SERVICE_STATUS st; bool ok = true;
    if (s) { if (run) StartServiceW(s, 0, nullptr); else ok = ControlService(s, SERVICE_CONTROL_STOP, &st) || GetLastError() == ERROR_SERVICE_NOT_ACTIVE; CloseServiceHandle(s); }
    if (m) CloseServiceHandle(m);
    return ok;
}
// Counts the running copies of exactly this program, and closes them if asked: never one that shows a window.
static int Copies(const std::wstring& exe, bool close) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e = {sizeof(e)}; int n = 0;
    for (BOOL more = Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e)) {
        if (_wcsicmp(e.szExeFile, exe.c_str() + exe.rfind(L'\\') + 1)) continue;
        HANDLE p = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (p && IsPath(p, exe)) { ++n; if (close && !Shows(e.th32ProcessID)) TerminateProcess(p, 0); }
        if (p) CloseHandle(p);
    }
    CloseHandle(snap); return n;
}
static std::wstring Windows(const wchar_t* tail) { wchar_t w[MAX_PATH]; GetWindowsDirectoryW(w, MAX_PATH); return std::wstring(w) + tail; }
constexpr const wchar_t* kShellHost = L"\\System32\\ShellHost.exe";  // quick settings and some pop-ups, 54 MB
// ShellHost allows one copy at a time and checks that by this name. While we hold the name, the copy Windows starts to
// replace a closed one quits by itself, and Windows doesn't try again. Changes no settings, and ends with this program.
static void HoldShellHost(bool on) {
    static HANDLE name; const wchar_t* const id = L"Local\\ShellHostMutex";
    if (!on) { if (name) CloseHandle(name); name = nullptr; return; }
    if (!name) name = OpenMutexW(SYNCHRONIZE, FALSE, id);
    if (!name) name = CreateMutexW(nullptr, FALSE, id);
    if (name) Copies(Windows(kShellHost), true); else fprintf(g_log, "ShellHost was left running: error %lu\n", GetLastError());
}
static bool ClaudeRuns() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W e = {sizeof(e)}; bool yes = false;
    for (BOOL more = Process32FirstW(snap, &e); more && !yes; more = Process32NextW(snap, &e)) yes = !_wcsicmp(e.szExeFile, L"claude.exe");
    CloseHandle(snap); return yes;
}
static void StopExtras() {
    Copies(Windows(L"\\SystemApps\\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\\CrossDeviceResume.exe"), true);  // continue from your phone
    Copies(Windows(L"\\System32\\PickerHost.exe"), true);          // left behind by closed Windows dialogs
    Service(L"StorSvc", false);                                    // storage settings; plugging in a drive starts it again
    for (int i = 0; i < 10 && !Service(L"AppXSvc", false); ++i) Sleep(1000);  // Store app installs; refuses while busy, starts again on demand
    if (!ClaudeRuns()) Service(L"CoworkVMService", false);         // Claude's helper, only while Claude is closed
}
static void StartExtras() { Service(L"StorSvc", true); Service(L"CoworkVMService", true); }  // the ones Windows starts at boot
static void StartCompanions() {
    if (!FindWindowW(L"MiniLauncherBox", nullptr)) StartNear(kLauncher, L"");
}
static int Off() {
    HWND on = FindWindowW(L"StandInShellWindow", nullptr); DWORD_PTR r; if (on) SendMessageTimeoutW(on, g_soloMsg, 0, 0, SMTO_ABORTIFHUNG, 2000, &r);
    const bool ok = HasTaskbar() || StartWinRust(); StartExtras();
    if (HWND h = FindWindowW(L"MiniLauncherBox", nullptr)) PostMessageW(h, RegisterWindowMessageW(L"MiniLauncherQuit"), 0, 0);
    if (!ok) Tell(L"WinRust didn't fully start again. Sign out and back in to bring it back.");
    if (HWND h = FindWindowW(L"StandInShellWindow", nullptr)) {
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
        HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
        PostMessageW(h, g_quit, 0, 0);
        if (p) { if (WaitForSingleObject(p, 4000) != WAIT_OBJECT_0) { TerminateProcess(p, 1); WaitForSingleObject(p, 2000); } CloseHandle(p); }
    }
    if (!Copies(Windows(kShellHost), false)) Start(Windows(kShellHost), L"");
    if (StartReal()) return 0;
    Tell(L"The normal Windows shell part didn't start. Sign out and back in to bring it back."); return 1;
}
static BOOL CALLBACK FullWorkArea(HMONITOR m, HDC, LPRECT, LPARAM) { MONITORINFO mi = {sizeof(mi)}; if (GetMonitorInfoW(m, &mi)) SystemParametersInfoW(SPI_SETWORKAREA, 0, &mi.rcMonitor, SPIF_SENDCHANGE); return TRUE; }
// Before the first solo run: how to get back. Shown until the user presses OK once; Cancel starts nothing.
static bool Explained() {
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); if (wchar_t* dot = wcsrchr(p, L'.')) *dot = 0;
    const std::wstring done = std::wstring(p) + L"-intro-done";
    if (GetFileAttributesW(done.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    if (MessageBoxW(nullptr, L"Your taskbar and desktop icons are about to disappear. That's what solo mode does.\n\n"
            L"To go back to normal:\n    1.  Press Alt+Space\n    2.  Type:  normal mode\n    3.  Press Enter\n\n"
            L"If that ever doesn't work, press Ctrl+Alt+Del and sign out, then sign in again.\n\n"
            L"Press OK to start solo mode. You won't see this message again.",
            L"Before you start solo mode", MB_OKCANCEL | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST) != IDOK) return false;
    const HANDLE f = CreateFileW(done.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return true;
}
static bool HasWinRust() { return GetFileAttributesW(Programs(L"topbar\\topbar.exe").c_str()) != INVALID_FILE_ATTRIBUTES; }
// In solo mode the launcher stands in for the taskbar, whichever folder it runs from.
static bool LauncherHasTray() {
    DWORD bar = 0, box = 0; GetWindowThreadProcessId(FindWindowW(L"Shell_TrayWnd", nullptr), &bar); GetWindowThreadProcessId(FindWindowW(L"MiniLauncherBox", nullptr), &box);
    return bar && bar == box;
}
static int Solo() {
    if (!Explained()) return 0;
    HWND h = nullptr;
    // Also when light mode is on already: that run then starts whatever is missing. Only "on" starts them, so never twice.
    { wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH); Start(self, L"on"); }
    for (int i = 0; i < 100; ++i) { h = FindWindowW(L"StandInShellWindow", nullptr); if (h && GetShellWindow() == h) break; h = nullptr; Sleep(100); }
    if (!h) { Tell(L"Light mode didn't start, so WinRust was left running."); return 1; }
    for (int i = 0; i < 50 && !FindWindowW(L"MiniLauncherBox", nullptr); ++i) Sleep(100);
    if (!FindWindowW(L"MiniLauncherBox", nullptr)) { Tell(L"The app launcher didn't start, so WinRust was left running."); return 1; }
    StopWinRust(); EnumDisplayMonitors(nullptr, nullptr, FullWorkArea, 0);
    // One that was just being started may still turn up: stop it too. After that, a taskbar coming back means this failed.
    for (int i = 0; i < 40; ++i) { Sleep(250); if (i < 12) StopWinRust(); else if (FindWindowW(L"Shell_TrayWnd", nullptr) && !LauncherHasTray()) { Off(); Tell(L"WinRust came back by itself, so normal mode was restored."); return 1; } if (i == 11) { Tray(true); PostMessageW(h, g_soloMsg, 1, 0); } }
    StopExtras(); return 0;
}
static int On() {
    HANDLE once = CreateMutexW(nullptr, TRUE, L"Local\\LightShellOn");
    if (!once || GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // already on
    if (!FindWindowW(L"Shell_TrayWnd", nullptr)) { Tell(L"No taskbar is running, so light mode was not turned on."); return 1; }
    WNDCLASSW c = {}; c.hInstance = g_inst; c.lpfnWndProc = Proc; c.lpszClassName = L"StandInShellWindow"; RegisterClassW(&c);
    c.lpfnWndProc = ListProc; c.lpszClassName = L"StandInList"; c.hCursor = LoadCursorW(nullptr, IDC_ARROW); RegisterClassW(&c);
    g_main = CreateWindowExW(WS_EX_TOOLWINDOW, L"StandInShellWindow", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_inst, nullptr);
    if (!g_main) { Tell(L"Light mode could not start. Nothing was changed."); return 1; }
    if (HANDLE p = FindReal()) {
        const bool gone = TerminateProcess(p, 0) && WaitForSingleObject(p, 5000) == WAIT_OBJECT_0; CloseHandle(p);
        if (!gone) { DestroyWindow(g_main); Tell(L"The normal shell part could not be stopped, so light mode was not turned on."); return 1; }
    }
    auto setShell = reinterpret_cast<BOOL(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetShellWindow"));
    const BOOL shell = setShell && setShell(g_main);
    const BOOL tab = RegisterHotKey(g_main, kNext, MOD_ALT, VK_TAB), back = RegisterHotKey(g_main, kPrev, MOD_ALT | MOD_SHIFT, VK_TAB);
    fprintf(g_log, "on: shell window %d, Alt+Tab %d, Alt+Shift+Tab %d\n", shell, tab, back); fflush(g_log);
    if (!shell) { DestroyWindow(g_main); StartReal(); Tell(L"Light mode could not take over, so normal mode was put back."); return 1; }
    RegisterShellHookWindow(g_main);
    g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    if (HANDLE keys = CreateThread(nullptr, 65536, KeyThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) CloseHandle(keys);
    SetTimer(g_main, kLife, 5000, nullptr); StartCompanions();
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    fprintf(g_log, "off\n"); return 0;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    g_inst = inst; SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_quit = RegisterWindowMessageW(L"StandInQuit"); g_hook = RegisterWindowMessageW(L"SHELLHOOK");
    g_soloMsg = RegisterWindowMessageW(L"StandInSolo");
    if (!HasWinRust()) { Tell(L"This needs WinRust (its taskbar replaces the Windows one), and it isn't installed. Nothing was changed."); return 1; }
    if (!_wcsicmp(args, L"off")) return Off();
    if (!_wcsicmp(args, L"solo")) return Solo();
    if (_wcsicmp(args, L"on")) { Tell(L"Use \"light-shell on\", \"light-shell solo\" or \"light-shell off\"."); return 2; }
    if (FindWindowW(L"StandInShellWindow", nullptr)) { StartCompanions(); return 0; }  // already on; leave its log alone
    wchar_t path[MAX_PATH]; GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (wchar_t* dot = wcsrchr(path, L'.')) wcscpy_s(dot, 5, L".log");
    g_log = _wfsopen(path, L"w", _SH_DENYWR); if (!g_log) _wfopen_s(&g_log, L"NUL", L"w");
    return g_log ? On() : 1;
}
