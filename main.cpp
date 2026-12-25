
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <dxgi.h>
#include <commdlg.h>

#include <string>
#include <vector>
#include <sstream>
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <cwchar>
#include <memory>
#include <iterator>
#include <utility>

namespace
{
    constexpr wchar_t APP_CLASS[] = L"VICEBooster26";
    constexpr wchar_t APP_TITLE[] = L"VICE BOOSTER";

    constexpr int ID_SCAN = 100;
    constexpr int ID_GAME = 101;
    constexpr int ID_PID = 102;
    constexpr int ID_OPTIMIZE = 103;
    constexpr int ID_RESTORE = 104;
    constexpr int ID_PROFILE = 105;
    constexpr int ID_SHOW_PROFILE = 106;
    constexpr int ID_SETTINGS_PATH = 107;
    constexpr int ID_BROWSE = 108;
    constexpr int ID_CONFIRM = 109;
    constexpr int ID_MODE = 110;

    constexpr UINT WM_SCAN_COMPLETE = WM_APP + 10;
    constexpr UINT TIMER_ID = 1;

    constexpr int CONTENT_HEIGHT = 1450;
    constexpr int MIN_WINDOW_WIDTH = 850;
    constexpr int MIN_WINDOW_HEIGHT = 620;

    const COLORREF BG = RGB(12, 9, 23);
    const COLORREF PANEL = RGB(24, 18, 40);
    const COLORREF PANEL_LIGHT = RGB(37, 28, 59);
    const COLORREF PURPLE = RGB(153, 85, 255);
    const COLORREF PINK = RGB(255, 70, 185);
    const COLORREF UI_TEXT = RGB(240, 235, 255);
    const COLORREF MUTED = RGB(170, 158, 195);
    const COLORREF GREEN = RGB(90, 225, 155);
    const COLORREF RED = RGB(255, 105, 125);
    const COLORREF YELLOW = RGB(255, 205, 100);

    // Use VICE-specific names to avoid Windows SDK macro conflicts.
    constexpr int VICE_POWER_INFORMATION_CLASS = 4;
    constexpr ULONG VICE_POWER_STATE_VERSION = 1;
    constexpr ULONG VICE_POWER_EXECUTION_SPEED = 0x1;

    struct VICE_PROCESS_POWER_THROTTLING_STATE
    {
        ULONG Version;
        ULONG ControlMask;
        ULONG StateMask;
    };

    using GetProcessInformationFunction =
        BOOL(WINAPI*)(HANDLE, int, LPVOID, DWORD);

    using SetProcessInformationFunction =
        BOOL(WINAPI*)(HANDLE, int, const VOID*, DWORD);

    struct GameEntry
    {
        std::wstring name;
        DWORD pid = 0;
    };

    struct LayoutItem
    {
        HWND hwnd = nullptr;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int rightMargin = 0;
        bool anchorRight = false;
        bool stretchWidth = false;
    };

    HWND g_main = nullptr;

    HWND g_title = nullptr;
    HWND g_subtitle = nullptr;

    HWND g_scanButton = nullptr;
    HWND g_optimizeButton = nullptr;
    HWND g_restoreButton = nullptr;

    HWND g_gameCombo = nullptr;
    HWND g_pidEdit = nullptr;
    HWND g_progress = nullptr;
    HWND g_modeCombo = nullptr;

    HWND g_status = nullptr;
    HWND g_stats = nullptr;
    HWND g_scanInfo = nullptr;
    HWND g_optimizeInfo = nullptr;
    HWND g_modeWarning = nullptr;

    HWND g_profileCombo = nullptr;
    HWND g_profileText = nullptr;

    HWND g_settingsEdit = nullptr;
    HWND g_settingsStatus = nullptr;

    HFONT g_font = nullptr;
    HFONT g_smallFont = nullptr;
    HFONT g_titleFont = nullptr;

    HBRUSH g_backgroundBrush = nullptr;
    HBRUSH g_panelBrush = nullptr;

    std::vector<LayoutItem> g_layout;
    std::vector<GameEntry> g_games;

    int g_scrollPosition = 0;
    bool g_scanRunning = false;

    DWORD g_savedPid = 0;
    DWORD g_savedPriority = NORMAL_PRIORITY_CLASS;
    bool g_hasSavedPriority = false;

    VICE_PROCESS_POWER_THROTTLING_STATE g_savedPowerState{};
    bool g_hasSavedPowerState = false;

    ULONGLONG g_previousIdle = 0;
    ULONGLONG g_previousKernel = 0;
    ULONGLONG g_previousUser = 0;

    bool g_hasCpuSample = false;
    double g_cpuUsage = 0.0;

    std::wstring g_gpuText = L"GPU VRAM: checking...";
    std::wstring g_statusText = L"Ready. Scan for a GTA process.";

    COLORREF g_statusColor = MUTED;
    COLORREF g_optimizeColor = MUTED;

    unsigned int g_statsTick = 0;

    void UpdateStats();

    int MaxInt(int a, int b)
    {
        return a > b ? a : b;
    }

    int ClampInt(int value, int low, int high)
    {
        return MaxInt(low, value < high ? value : high);
    }

    ULONGLONG ToUInt64(const FILETIME& ft)
    {
        ULARGE_INTEGER value{};
        value.LowPart = ft.dwLowDateTime;
        value.HighPart = ft.dwHighDateTime;
        return value.QuadPart;
    }

    std::wstring Lower(std::wstring value)
    {
        std::transform(
            value.begin(),
            value.end(),
            value.begin(),
            [](wchar_t c)
            {
                return static_cast<wchar_t>(towlower(c));
            }
        );

        return value;
    }

    void SetStatus(
        const std::wstring& message,
        COLORREF color = MUTED)
    {
        g_statusText = message;
        g_statusColor = color;

        if (g_status)
        {
            SetWindowTextW(g_status, message.c_str());
            InvalidateRect(g_status, nullptr, TRUE);
        }
    }

    void SetOptimizeInfo(
        const std::wstring& message,
        COLORREF color = MUTED)
    {
        g_optimizeColor = color;

        if (g_optimizeInfo)
        {
            SetWindowTextW(g_optimizeInfo, message.c_str());
            InvalidateRect(g_optimizeInfo, nullptr, TRUE);
        }
    }

    bool IsBlockedProcess(const std::wstring& processName)
    {
        const std::wstring name = Lower(processName);

        return
            name.find(L"gamesdk") != std::wstring::npos ||
            name.find(L"game_sdk") != std::wstring::npos ||
            name.find(L"game-sdk") != std::wstring::npos;
    }

    bool IsGameCandidate(const std::wstring& processName)
    {
        const std::wstring name = Lower(processName);

        if (IsBlockedProcess(name))
            return false;

        return
            name.find(L"gta") != std::wstring::npos ||
            name.find(L"grandtheftauto") != std::wstring::npos ||
            name.find(L"grand theft auto") != std::wstring::npos ||
            name.find(L"vodka") != std::wstring::npos ||
            name.find(L"darner") != std::wstring::npos ||
            name.find(L"vigilante") != std::wstring::npos;
    }

    GetProcessInformationFunction GetPowerGetFunction()
    {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");

        if (!kernel)
            return nullptr;

        return reinterpret_cast<GetProcessInformationFunction>(
            GetProcAddress(kernel, "GetProcessInformation")
            );
    }

    SetProcessInformationFunction GetPowerSetFunction()
    {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");

        if (!kernel)
            return nullptr;

        return reinterpret_cast<SetProcessInformationFunction>(
            GetProcAddress(kernel, "SetProcessInformation")
            );
    }

    bool ReadPowerThrottlingState(
        HANDLE process,
        VICE_PROCESS_POWER_THROTTLING_STATE& state)
    {
        const auto getFunction = GetPowerGetFunction();

        if (!getFunction)
            return false;

        state = {};

        if (!getFunction(
            process,
            VICE_POWER_INFORMATION_CLASS,
            &state,
            sizeof(state)))
        {
            return false;
        }

        return true;
    }

    bool WritePowerThrottlingState(
        HANDLE process,
        const VICE_PROCESS_POWER_THROTTLING_STATE& state)
    {
        const auto setFunction = GetPowerSetFunction();

        if (!setFunction)
            return false;

        return setFunction(
            process,
            VICE_POWER_INFORMATION_CLASS,
            &state,
            sizeof(state)
        ) != FALSE;
    }

    bool ApplyStabilityPowerSetting(HANDLE process)
    {
        if (!g_hasSavedPowerState)
            return false;

        VICE_PROCESS_POWER_THROTTLING_STATE state =
            g_savedPowerState;

        state.ControlMask |= VICE_POWER_EXECUTION_SPEED;
        state.StateMask &= ~VICE_POWER_EXECUTION_SPEED;

        return WritePowerThrottlingState(process, state);
    }

    bool RestorePowerSetting(HANDLE process)
    {
        if (!g_hasSavedPowerState)
            return true;

        return WritePowerThrottlingState(
            process,
            g_savedPowerState
        );
    }

    void RegisterLayout(
        HWND hwnd,
        int x,
        int y,
        int width,
        int height,
        bool anchorRight = false,
        int rightMargin = 0,
        bool stretchWidth = false)
    {
        if (!hwnd)
            return;

        LayoutItem item{};

        item.hwnd = hwnd;
        item.x = x;
        item.y = y;
        item.width = width;
        item.height = height;
        item.anchorRight = anchorRight;
        item.rightMargin = rightMargin;
        item.stretchWidth = stretchWidth;

        g_layout.push_back(item);
    }

    HWND MakeControl(
        DWORD exStyle,
        const wchar_t* className,
        const wchar_t* caption,
        DWORD style,
        int x,
        int y,
        int width,
        int height,
        int id,
        bool anchorRight = false,
        int rightMargin = 0,
        bool stretchWidth = false)
    {
        HWND hwnd = CreateWindowExW(
            exStyle,
            className,
            caption,
            WS_CHILD | WS_VISIBLE | style,
            x,
            y,
            width,
            height,
            g_main,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr),
            nullptr
        );

        if (hwnd && g_font)
        {
            SendMessageW(
                hwnd,
                WM_SETFONT,
                reinterpret_cast<WPARAM>(g_font),
                TRUE
            );
        }

        RegisterLayout(
            hwnd,
            x,
            y,
            width,
            height,
            anchorRight,
            rightMargin,
            stretchWidth
        );

        return hwnd;
    }

    HWND MakeLabel(
        const wchar_t* caption,
        int x,
        int y,
        int width,
        int height,
        bool stretchWidth = false)
    {
        return MakeControl(
            0,
            L"STATIC",
            caption,
            SS_LEFT | SS_CENTERIMAGE,
            x,
            y,
            width,
            height,
            0,
            false,
            0,
            stretchWidth
        );
    }

    HWND MakeButton(
        const wchar_t* caption,
        int id,
        int x,
        int y,
        int width,
        int height,
        bool anchorRight = false,
        int rightMargin = 0)
    {
        return MakeControl(
            0,
            L"BUTTON",
            caption,
            BS_OWNERDRAW | WS_TABSTOP,
            x,
            y,
            width,
            height,
            id,
            anchorRight,
            rightMargin
        );
    }

    void ApplySmallFont(HWND hwnd)
    {
        if (hwnd && g_smallFont)
        {
            SendMessageW(
                hwnd,
                WM_SETFONT,
                reinterpret_cast<WPARAM>(g_smallFont),
                TRUE
            );
        }
    }

    void DrawButton(const DRAWITEMSTRUCT* item)
    {
        if (!item || !item->hDC)
            return;

        RECT rect = item->rcItem;

        wchar_t caption[128]{};
        GetWindowTextW(item->hwndItem, caption, 128);

        const bool pressed =
            (item->itemState & ODS_SELECTED) != 0;

        const bool disabled =
            (item->itemState & ODS_DISABLED) != 0;

        COLORREF fill = pressed
            ? RGB(70, 35, 105)
            : PANEL_LIGHT;

        COLORREF border = PURPLE;

        if (item->CtlID == ID_OPTIMIZE)
            border = PINK;
        else if (item->CtlID == ID_RESTORE)
            border = GREEN;

        if (disabled)
            fill = RGB(27, 23, 38);

        HBRUSH brush = CreateSolidBrush(fill);

        FillRect(item->hDC, &rect, brush);
        DeleteObject(brush);

        HPEN pen = CreatePen(
            PS_SOLID,
            2,
            disabled ? MUTED : border
        );

        HGDIOBJ oldPen = SelectObject(item->hDC, pen);

        HGDIOBJ oldBrush = SelectObject(
            item->hDC,
            GetStockObject(HOLLOW_BRUSH)
        );

        RoundRect(
            item->hDC,
            rect.left + 1,
            rect.top + 1,
            rect.right - 1,
            rect.bottom - 1,
            12,
            12
        );

        SelectObject(item->hDC, oldBrush);
        SelectObject(item->hDC, oldPen);

        DeleteObject(pen);

        SetBkMode(item->hDC, TRANSPARENT);

        SetTextColor(
            item->hDC,
            disabled ? MUTED : UI_TEXT
        );

        HFONT oldFont = nullptr;

        if (g_font)
        {
            oldFont = static_cast<HFONT>(
                SelectObject(item->hDC, g_font)
                );
        }

        RECT textRect = rect;

        DrawTextW(
            item->hDC,
            caption,
            -1,
            &textRect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE
        );

        if (oldFont)
            SelectObject(item->hDC, oldFont);
    }

    void DrawPanel(
        HDC dc,
        int x,
        int y,
        int width,
        int height,
        COLORREF borderColor)
    {
        RECT rect{
            x,
            y,
            x + width,
            y + height
        };

        HBRUSH brush = CreateSolidBrush(PANEL);

        FillRect(dc, &rect, brush);
        DeleteObject(brush);

        HPEN pen = CreatePen(
            PS_SOLID,
            1,
            borderColor
        );

        HGDIOBJ oldPen = SelectObject(dc, pen);

        HGDIOBJ oldBrush = SelectObject(
            dc,
            GetStockObject(HOLLOW_BRUSH)
        );

        RoundRect(
            dc,
            rect.left,
            rect.top,
            rect.right,
            rect.bottom,
            18,
            18
        );

        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);

        DeleteObject(pen);
    }

    void DrawBackgroundPanels(HWND hwnd)
    {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);

        RECT client{};
        GetClientRect(hwnd, &client);

        FillRect(dc, &client, g_backgroundBrush);

        const int offset = g_scrollPosition;
        const int width = client.right - 25;

        DrawPanel(dc, 25, 112 - offset, width - 25, 185,
            RGB(75, 48, 110));

        DrawPanel(dc, 25, 315 - offset, width - 25, 555,
            RGB(105, 54, 135));

        DrawPanel(dc, 25, 890 - offset, width - 25, 250,
            RGB(75, 48, 110));

        DrawPanel(dc, 25, 1155 - offset, width - 25, 255,
            RGB(75, 48, 110));

        EndPaint(hwnd, &paint);
    }

    std::wstring GetPriorityName(DWORD priority)
    {
        switch (priority)
        {
        case IDLE_PRIORITY_CLASS:
            return L"Idle";

        case BELOW_NORMAL_PRIORITY_CLASS:
            return L"Below normal";

        case NORMAL_PRIORITY_CLASS:
            return L"Normal";

        case ABOVE_NORMAL_PRIORITY_CLASS:
            return L"Above normal";

        case HIGH_PRIORITY_CLASS:
            return L"High";

        case REALTIME_PRIORITY_CLASS:
            return L"Realtime";

        default:
            return L"Unknown";
        }
    }

    DWORD GetSelectedPid()
    {
        if (g_pidEdit)
        {
            wchar_t buffer[64]{};

            GetWindowTextW(
                g_pidEdit,
                buffer,
                static_cast<int>(std::size(buffer))
            );

            if (buffer[0] != L'\0')
            {
                wchar_t* end = nullptr;

                const unsigned long value =
                    wcstoul(buffer, &end, 10);

                if (
                    end != buffer &&
                    *end == L'\0' &&
                    value > 0 &&
                    value <= MAXDWORD)
                {
                    return static_cast<DWORD>(value);
                }

                return 0;
            }
        }

        if (g_gameCombo)
        {
            const LRESULT index = SendMessageW(
                g_gameCombo,
                CB_GETCURSEL,
                0,
                0
            );

            if (index != CB_ERR)
            {
                const LRESULT pid = SendMessageW(
                    g_gameCombo,
                    CB_GETITEMDATA,
                    static_cast<WPARAM>(index),
                    0
                );

                if (pid != CB_ERR && pid > 0)
                    return static_cast<DWORD>(pid);
            }
        }

        return 0;
    }

    std::wstring GetProcessName(DWORD pid)
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(
            TH32CS_SNAPPROCESS,
            0
        );

        if (snapshot == INVALID_HANDLE_VALUE)
            return L"Unknown process";

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);

        std::wstring result = L"Unknown process";

        if (Process32FirstW(snapshot, &entry))
        {
            do
            {
                if (entry.th32ProcessID == pid)
                {
                    result = entry.szExeFile;
                    break;
                }

            } while (Process32NextW(snapshot, &entry));
        }

        CloseHandle(snapshot);

        return result;
    }

    DWORD WINAPI ScanThreadProc(LPVOID parameter)
    {
        HWND window = static_cast<HWND>(parameter);

        auto* results = new std::vector<GameEntry>();

        HANDLE snapshot = CreateToolhelp32Snapshot(
            TH32CS_SNAPPROCESS,
            0
        );

        if (snapshot != INVALID_HANDLE_VALUE)
        {
            PROCESSENTRY32W entry{};
            entry.dwSize = sizeof(entry);

            if (Process32FirstW(snapshot, &entry))
            {
                do
                {
                    const std::wstring name = entry.szExeFile;

                    if (IsGameCandidate(name))
                    {
                        GameEntry game;

                        game.name = name;
                        game.pid = entry.th32ProcessID;

                        results->push_back(std::move(game));
                    }

                } while (Process32NextW(snapshot, &entry));
            }

            CloseHandle(snapshot);
        }

        if (!PostMessageW(
            window,
            WM_SCAN_COMPLETE,
            0,
            reinterpret_cast<LPARAM>(results)))
        {
            delete results;
        }

        return 0;
    }

    void StartScan()
    {
        if (g_scanRunning)
        {
            SetStatus(L"A scan is already running.", YELLOW);
            return;
        }

        g_scanRunning = true;

        EnableWindow(g_scanButton, FALSE);

        SendMessageW(g_gameCombo, CB_RESETCONTENT, 0, 0);

        SendMessageW(g_progress, PBM_SETPOS, 0, 0);
        SendMessageW(g_progress, PBM_SETMARQUEE, TRUE, 25);

        SetWindowTextW(
            g_scanInfo,
            L"Scanning running processes..."
        );

        SetStatus(
            L"Searching for GTA and supported GTA VI port processes...",
            PURPLE
        );

        HANDLE thread = CreateThread(
            nullptr,
            0,
            ScanThreadProc,
            g_main,
            0,
            nullptr
        );

        if (!thread)
        {
            g_scanRunning = false;

            SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);

            EnableWindow(g_scanButton, TRUE);

            SetWindowTextW(
                g_scanInfo,
                L"Scanner could not start."
            );

            SetStatus(
                L"Could not start the process scanner.",
                RED
            );

            return;
        }

        CloseHandle(thread);
    }

    void FinishScan(LPARAM data)
    {
        std::unique_ptr<std::vector<GameEntry>> results(
            reinterpret_cast<std::vector<GameEntry>*>(data)
        );

        g_scanRunning = false;

        SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
        SendMessageW(g_progress, PBM_SETPOS, 100, 0);

        EnableWindow(g_scanButton, TRUE);

        g_games.clear();
        SendMessageW(g_gameCombo, CB_RESETCONTENT, 0, 0);

        if (!results)
        {
            SetWindowTextW(g_scanInfo, L"Scan failed.");
            SetStatus(L"Scan failed.", RED);
            return;
        }

        g_games = std::move(*results);

        for (const auto& game : g_games)
        {
            std::wstringstream label;

            label << game.name << L" | PID " << game.pid;

            const std::wstring itemText = label.str();

            const LRESULT index = SendMessageW(
                g_gameCombo,
                CB_ADDSTRING,
                0,
                reinterpret_cast<LPARAM>(itemText.c_str())
            );

            if (index != CB_ERR && index != CB_ERRSPACE)
            {
                SendMessageW(
                    g_gameCombo,
                    CB_SETITEMDATA,
                    static_cast<WPARAM>(index),
                    static_cast<LPARAM>(game.pid)
                );
            }
        }

        if (!g_games.empty())
        {
            SendMessageW(g_gameCombo, CB_SETCURSEL, 0, 0);

            std::wstringstream message;

            message << L"Found " << g_games.size()
                << L" matching process(es).";

            SetWindowTextW(g_scanInfo, message.str().c_str());
            SetStatus(message.str(), GREEN);
        }
        else
        {
            SetWindowTextW(
                g_scanInfo,
                L"No matching process found. Start the game or enter its PID manually."
            );

            SetStatus(
                L"No matching GTA process detected.",
                RED
            );
        }

        UpdateStats();
    }

    DWORD GetSelectedModePriority()
    {
        const LRESULT index = SendMessageW(
            g_modeCombo,
            CB_GETCURSEL,
            0,
            0
        );

        if (index == 2 || index == 3)
            return HIGH_PRIORITY_CLASS;

        return ABOVE_NORMAL_PRIORITY_CLASS;
    }

    bool IsStabilityMode()
    {
        const LRESULT index = SendMessageW(
            g_modeCombo,
            CB_GETCURSEL,
            0,
            0
        );

        return index == 1 || index == 3;
    }

    bool IsOverkillMode()
    {
        const LRESULT index = SendMessageW(
            g_modeCombo,
            CB_GETCURSEL,
            0,
            0
        );

        return index == 2 || index == 3;
    }

    std::wstring GetSelectedModeName()
    {
        const LRESULT index = SendMessageW(
            g_modeCombo,
            CB_GETCURSEL,
            0,
            0
        );

        switch (index)
        {
        case 0:
            return L"ABOVE NORMAL";

        case 1:
            return L"ABOVE NORMAL + STABILITY";

        case 2:
            return L"OVERKILL";

        case 3:
            return L"OVERKILL + STABILITY";

        default:
            return L"ABOVE NORMAL";
        }
    }

    void OptimizeGame()
    {
        const DWORD pid = GetSelectedPid();

        if (pid == 0)
        {
            SetOptimizeInfo(
                L"OPTIMIZATION INACTIVE | No valid process selected.",
                RED
            );

            SetStatus(
                L"Select a process or enter a valid PID.",
                RED
            );

            return;
        }

        if (g_hasSavedPriority && g_savedPid != pid)
        {
            SetOptimizeInfo(
                L"RESTORE REQUIRED | Restore the previous process first.",
                YELLOW
            );

            SetStatus(
                L"Restore the previous process before optimizing another.",
                YELLOW
            );

            return;
        }

        const DWORD targetPriority = GetSelectedModePriority();

        const bool overkillMode = IsOverkillMode();
        const bool stabilityMode = IsStabilityMode();

        if (overkillMode)
        {
            const int answer = MessageBoxW(
                g_main,
                L"OVERKILL MODE WARNING\n\n"
                L"This mode uses HIGH priority for the selected process.\n\n"
                L"Possible effects:\n"
                L"- Windows and other applications may feel less responsive.\n"
                L"- Background tasks may receive less CPU time.\n"
                L"- High priority does not guarantee higher FPS.\n"
                L"- Stability mode may increase power use or heat.\n\n"
                L"VICE Booster does NOT use Realtime priority.\n\n"
                L"Do you want to continue?",
                L"VICE BOOSTER - OVERKILL CAUTION",
                MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2
            );

            if (answer != IDYES)
            {
                SetOptimizeInfo(
                    L"OVERKILL CANCELLED | No priority change made.",
                    YELLOW
                );

                SetStatus(
                    L"Overkill cancelled. No change made.",
                    YELLOW
                );

                return;
            }
        }

        HANDLE process = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION |
            PROCESS_SET_INFORMATION,
            FALSE,
            pid
        );

        if (!process)
        {
            SetOptimizeInfo(
                L"OPTIMIZATION FAILED | Could not open process.",
                RED
            );

            SetStatus(
                L"Could not access the selected process.",
                RED
            );

            return;
        }

        std::vector<wchar_t> imagePath(32768, L'\0');

        DWORD pathLength = static_cast<DWORD>(imagePath.size());

        if (QueryFullProcessImageNameW(
            process,
            0,
            imagePath.data(),
            &pathLength))
        {
            if (IsBlockedProcess(imagePath.data()))
            {
                CloseHandle(process);

                SetOptimizeInfo(
                    L"BLOCKED | GameSDK processes cannot be optimized.",
                    RED
                );

                SetStatus(
                    L"GameSDK processes are excluded.",
                    RED
                );

                return;
            }
        }
        else
        {
            CloseHandle(process);

            SetOptimizeInfo(
                L"BLOCKED | Could not verify the process name.",
                RED
            );

            SetStatus(
                L"Could not verify this process. Optimization cancelled.",
                RED
            );

            return;
        }

        const DWORD currentPriority = GetPriorityClass(process);

        if (currentPriority == 0)
        {
            CloseHandle(process);

            SetOptimizeInfo(
                L"OPTIMIZATION FAILED | Could not read priority.",
                RED
            );

            SetStatus(
                L"Could not read the process priority.",
                RED
            );

            return;
        }

        const bool alreadyTrackingThisProcess =
            g_hasSavedPriority && g_savedPid == pid;

        if (!alreadyTrackingThisProcess)
        {
            g_savedPid = pid;
            g_savedPriority = currentPriority;
            g_hasSavedPriority = true;

            g_hasSavedPowerState =
                ReadPowerThrottlingState(
                    process,
                    g_savedPowerState
                );
        }

        if (!SetPriorityClass(process, targetPriority))
        {
            const DWORD error = GetLastError();

            CloseHandle(process);

            if (!alreadyTrackingThisProcess)
            {
                g_hasSavedPriority = false;
                g_savedPid = 0;
                g_savedPriority = NORMAL_PRIORITY_CLASS;

                g_hasSavedPowerState = false;
                g_savedPowerState = {};
            }

            std::wstringstream message;

            message
                << L"Windows rejected the priority change. Error: "
                << error;

            SetOptimizeInfo(
                L"OPTIMIZATION FAILED | Priority change rejected.",
                RED
            );

            SetStatus(message.str(), RED);

            return;
        }

        bool powerSettingApplied = false;
        bool powerSettingRestored = false;

        if (stabilityMode)
        {
            powerSettingApplied =
                ApplyStabilityPowerSetting(process);
        }
        else if (g_hasSavedPowerState)
        {
            powerSettingRestored =
                RestorePowerSetting(process);
        }

        CloseHandle(process);

        std::wstringstream info;

        info
            << L"ACTIVE | PID "
            << pid
            << L" | MODE: "
            << GetSelectedModeName()
            << L" | PRIORITY: "
            << GetPriorityName(targetPriority)
            << L" | ORIGINAL: "
            << GetPriorityName(g_savedPriority);

        if (stabilityMode)
        {
            if (powerSettingApplied)
                info << L" | STABILITY: ACTIVE";
            else
                info << L" | STABILITY: UNAVAILABLE";
        }
        else if (g_hasSavedPowerState)
        {
            if (powerSettingRestored)
                info << L" | POWER SETTING: ORIGINAL";
            else
                info << L" | POWER RESTORE: FAILED";
        }

        SetOptimizeInfo(info.str(), GREEN);

        std::wstringstream status;

        status
            << GetSelectedModeName()
            << L" applied to "
            << GetProcessName(pid)
            << L" (PID "
            << pid
            << L").";

        if (stabilityMode && !powerSettingApplied)
        {
            status
                << L" Priority applied, but Windows power-throttling adjustment was unavailable.";
        }
        else if (stabilityMode)
        {
            status
                << L" Stability adjustment applied. FPS improvement is not guaranteed.";
        }
        else if (g_hasSavedPowerState && !powerSettingRestored)
        {
            status
                << L" Warning: original power setting could not be reapplied.";
        }

        SetStatus(status.str(), GREEN);
    }

    void RestoreGame()
    {
        if (!g_hasSavedPriority || g_savedPid == 0)
        {
            SetOptimizeInfo(
                L"RESTORE NOT AVAILABLE | No saved original settings.",
                YELLOW
            );

            SetStatus(
                L"There are no saved process settings to restore.",
                YELLOW
            );

            return;
        }

        const DWORD pid = g_savedPid;

        HANDLE process = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION |
            PROCESS_SET_INFORMATION,
            FALSE,
            pid
        );

        if (!process)
        {
            SetOptimizeInfo(
                L"RESTORE FAILED | Process may have closed.",
                RED
            );

            SetStatus(
                L"Could not access the saved process.",
                RED
            );

            return;
        }

        if (!SetPriorityClass(process, g_savedPriority))
        {
            const DWORD error = GetLastError();

            CloseHandle(process);

            std::wstringstream message;

            message
                << L"Priority restore failed. Windows error: "
                << error;

            SetOptimizeInfo(
                L"RESTORE FAILED | Windows rejected the priority change.",
                RED
            );

            SetStatus(message.str(), RED);

            return;
        }

        bool powerRestored = true;

        if (g_hasSavedPowerState)
            powerRestored = RestorePowerSetting(process);

        CloseHandle(process);

        if (!powerRestored)
        {
            SetOptimizeInfo(
                L"PARTIAL RESTORE | Priority restored, power setting restore failed.",
                YELLOW
            );

            SetStatus(
                L"Original priority restored, but Windows rejected the original power setting. You can retry Restore.",
                YELLOW
            );

            return;
        }

        std::wstringstream info;

        info
            << L"RESTORED | PID "
            << pid
            << L" | ORIGINAL PRIORITY: "
            << GetPriorityName(g_savedPriority)
            << L" | POWER SETTING: RESTORED";

        SetOptimizeInfo(info.str(), GREEN);

        std::wstringstream status;

        status
            << L"Original priority and saved power setting restored for PID "
            << pid
            << L".";

        SetStatus(status.str(), GREEN);

        g_hasSavedPriority = false;
        g_savedPid = 0;
        g_savedPriority = NORMAL_PRIORITY_CLASS;

        g_hasSavedPowerState = false;
        g_savedPowerState = {};
    }

    void UpdateCpuUsage()
    {
        FILETIME idleTime{};
        FILETIME kernelTime{};
        FILETIME userTime{};

        if (!GetSystemTimes(
            &idleTime,
            &kernelTime,
            &userTime))
        {
            return;
        }

        const ULONGLONG idle = ToUInt64(idleTime);
        const ULONGLONG kernel = ToUInt64(kernelTime);
        const ULONGLONG user = ToUInt64(userTime);

        if (g_hasCpuSample)
        {
            const ULONGLONG idleDelta = idle - g_previousIdle;
            const ULONGLONG kernelDelta = kernel - g_previousKernel;
            const ULONGLONG userDelta = user - g_previousUser;

            const ULONGLONG total = kernelDelta + userDelta;

            if (total > 0 && idleDelta <= total)
            {
                g_cpuUsage =
                    100.0 *
                    static_cast<double>(total - idleDelta) /
                    static_cast<double>(total);

                g_cpuUsage = std::max(
                    0.0,
                    std::min(100.0, g_cpuUsage)
                );
            }
        }

        g_previousIdle = idle;
        g_previousKernel = kernel;
        g_previousUser = user;

        g_hasCpuSample = true;
    }

    std::wstring GetRamText()
    {
        MEMORYSTATUSEX memory{};

        memory.dwLength = sizeof(memory);

        if (!GlobalMemoryStatusEx(&memory))
            return L"RAM: unavailable";

        const double used =
            static_cast<double>(
                memory.ullTotalPhys - memory.ullAvailPhys
                ) / (1024.0 * 1024.0 * 1024.0);

        const double total =
            static_cast<double>(memory.ullTotalPhys) /
            (1024.0 * 1024.0 * 1024.0);

        std::wstringstream text;

        text.precision(1);
        text.setf(std::ios::fixed);

        text << L"RAM: " << used << L" / " << total << L" GB";

        return text.str();
    }

    std::wstring GetBatteryText()
    {
        SYSTEM_POWER_STATUS power{};

        if (!GetSystemPowerStatus(&power))
            return L"Power: unavailable";

        if (power.ACLineStatus == 1)
            return L"Power: AC connected";

        if (power.BatteryLifePercent != 255)
        {
            std::wstringstream text;

            text
                << L"Battery: "
                << static_cast<int>(power.BatteryLifePercent)
                << L"%";

            return text.str();
        }

        return L"Power: battery status unavailable";
    }

    std::wstring GetGpuText()
    {
        IDXGIFactory* factory = nullptr;

        if (FAILED(CreateDXGIFactory(
            __uuidof(IDXGIFactory),
            reinterpret_cast<void**>(&factory))))
        {
            return L"GPU VRAM: unavailable";
        }

        SIZE_T largestMemory = 0;

        for (UINT i = 0; ; ++i)
        {
            IDXGIAdapter* adapter = nullptr;

            if (factory->EnumAdapters(i, &adapter) == DXGI_ERROR_NOT_FOUND)
                break;

            DXGI_ADAPTER_DESC desc{};

            if (SUCCEEDED(adapter->GetDesc(&desc)))
            {
                largestMemory = std::max(
                    largestMemory,
                    desc.DedicatedVideoMemory
                );
            }

            adapter->Release();
        }

        factory->Release();

        if (largestMemory == 0)
            return L"GPU VRAM: unavailable";

        const double gb =
            static_cast<double>(largestMemory) /
            (1024.0 * 1024.0 * 1024.0);

        std::wstringstream text;

        text.precision(1);
        text.setf(std::ios::fixed);

        text << L"GPU VRAM: " << gb << L" GB dedicated";

        return text.str();
    }

    std::wstring GetProcessMemoryText()
    {
        const DWORD pid = GetSelectedPid();

        if (pid == 0)
            return L"Selected game memory: select a process";

        HANDLE process = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
            FALSE,
            pid
        );

        if (!process)
            return L"Selected game memory: access unavailable";

        PROCESS_MEMORY_COUNTERS_EX counters{};

        counters.cb = sizeof(counters);

        const BOOL result = GetProcessMemoryInfo(
            process,
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
            sizeof(counters)
        );

        CloseHandle(process);

        if (!result)
            return L"Selected game memory: unavailable";

        const double mb =
            static_cast<double>(counters.WorkingSetSize) /
            (1024.0 * 1024.0);

        std::wstringstream text;

        text.precision(0);
        text.setf(std::ios::fixed);

        text
            << L"Selected game working set: "
            << mb
            << L" MB";

        return text.str();
    }

    void UpdateStats()
    {
        if (!g_stats)
            return;

        UpdateCpuUsage();

        if (g_statsTick % 5 == 0)
            g_gpuText = GetGpuText();

        ++g_statsTick;

        std::wstringstream text;

        text.precision(1);
        text.setf(std::ios::fixed);

        text
            << L"CPU USAGE       "
            << g_cpuUsage
            << L"%\r\n"
            << GetRamText()
            << L"\r\n"
            << GetBatteryText()
            << L"\r\n"
            << g_gpuText
            << L"\r\n"
            << GetProcessMemoryText();

        SetWindowTextW(g_stats, text.str().c_str());
    }

    void ShowProfile()
    {
        const LRESULT index = SendMessageW(
            g_profileCombo,
            CB_GETCURSEL,
            0,
            0
        );

        std::wstring recommendation;

        if (index == 0)
        {
            recommendation =
                L"PERFORMANCE PROFILE\r\n"
                L"- Try lower resolution if FPS is too low.\r\n"
                L"- Try DLSS Performance or Balanced when supported.\r\n"
                L"- Lower shadows, reflections, and heavy effects.\r\n"
                L"- Close unnecessary background applications.\r\n"
                L"- Keep laptop airflow clear.\r\n\r\n"
                L"Recommendations only. Game settings are not modified.";
        }
        else if (index == 1)
        {
            recommendation =
                L"BALANCED PROFILE\r\n"
                L"- Start with medium graphics settings.\r\n"
                L"- Try DLSS Balanced when supported.\r\n"
                L"- Reduce settings that cause frame drops.\r\n"
                L"- Monitor temperatures and VRAM.\r\n\r\n"
                L"Recommendations only. Game settings are not modified.";
        }
        else if (index == 2)
        {
            recommendation =
                L"QUALITY PROFILE\r\n"
                L"- Increase visual settings gradually.\r\n"
                L"- Monitor VRAM use while playing.\r\n"
                L"- Try DLSS Quality when supported.\r\n"
                L"- Reduce heavy effects if performance becomes unstable.\r\n\r\n"
                L"Recommendations only. Game settings are not modified.";
        }
        else
        {
            SetStatus(L"Select a profile first.", RED);
            return;
        }

        SetWindowTextW(g_profileText, recommendation.c_str());

        SetStatus(L"Profile recommendations updated.", GREEN);
    }

    void BrowseSettings()
    {
        std::vector<wchar_t> path(32768, L'\0');

        OPENFILENAMEW dialog{};

        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = g_main;
        dialog.lpstrFile = path.data();
        dialog.nMaxFile = static_cast<DWORD>(path.size());

        dialog.lpstrFilter =
            L"Configuration files\0"
            L"*.ini;*.cfg;*.json;*.xml;*.txt\0"
            L"All files\0"
            L"*.*\0";

        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        dialog.lpstrTitle = L"Select a settings file";

        if (GetOpenFileNameW(&dialog))
        {
            SetWindowTextW(g_settingsEdit, path.data());

            SetStatus(
                L"Settings file selected. Confirm to check it.",
                PURPLE
            );
        }
    }

    void ConfirmSettings()
    {
        std::vector<wchar_t> path(32768, L'\0');

        GetWindowTextW(
            g_settingsEdit,
            path.data(),
            static_cast<int>(path.size())
        );

        if (path[0] == L'\0')
        {
            SetWindowTextW(g_settingsStatus, L"Choose a file first.");
            SetStatus(L"No settings file selected.", RED);
            return;
        }

        const DWORD attributes = GetFileAttributesW(path.data());

        if (
            attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY))
        {
            SetWindowTextW(
                g_settingsStatus,
                L"File not found. Check the path."
            );

            SetStatus(L"Settings file could not be found.", RED);
            return;
        }

        SetWindowTextW(
            g_settingsStatus,
            L"File found. VICE Booster will not edit this file."
        );

        SetStatus(
            L"Settings file confirmed. No file was modified.",
            GREEN
        );
    }

    void CreateInterface()
    {
        g_title = MakeLabel(
            L"VICE BOOSTER",
            38, 20, 600, 52
        );

        SendMessageW(
            g_title,
            WM_SETFONT,
            reinterpret_cast<WPARAM>(g_titleFont),
            TRUE
        );

        g_subtitle = MakeLabel(
            L"NATIVE WINDOWS GAME PERFORMANCE CONTROL",
            42, 73, 750, 25
        );

        ApplySmallFont(g_subtitle);

        MakeLabel(L"SYSTEM MONITOR", 45, 126, 400, 30);

        g_stats = MakeControl(
            0, L"STATIC",
            L"Loading system information...",
            SS_LEFT,
            50, 165, 650, 125,
            0, false, 0, true
        );

        MakeLabel(L"GAME PROCESS CONTROL", 45, 325, 500, 30);

        MakeLabel(
            L"Find a running GTA process or enter its PID manually.",
            50, 360, 750, 25, true
        );

        g_gameCombo = MakeControl(
            0,
            WC_COMBOBOXW,
            L"",
            CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            50, 400, 450, 250,
            ID_GAME
        );

        g_scanButton = MakeButton(
            L"SCAN PROCESSES",
            ID_SCAN,
            0, 400, 190, 42,
            true, 45
        );

        g_scanInfo = MakeLabel(
            L"Not scanned yet.",
            50, 455, 850, 27, true
        );

        ApplySmallFont(g_scanInfo);

        MakeLabel(L"SCAN PROGRESS", 50, 492, 200, 25);

        g_progress = MakeControl(
            0,
            PROGRESS_CLASSW,
            L"",
            PBS_SMOOTH,
            50, 520, 450, 22,
            0, false, 0, true
        );

        SendMessageW(g_progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
        SendMessageW(g_progress, PBM_SETBARCOLOR, 0, PINK);
        SendMessageW(g_progress, PBM_SETBKCOLOR, 0, PANEL_LIGHT);

        MakeLabel(L"OPTIMIZATION MODE", 50, 565, 300, 28);

        g_modeCombo = MakeControl(
            0,
            WC_COMBOBOXW,
            L"",
            CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            50, 600, 360, 220,
            ID_MODE
        );

        SendMessageW(g_modeCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"Above normal"));

        SendMessageW(g_modeCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"Above normal + Stability"));

        SendMessageW(g_modeCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"OVERKILL - High priority"));

        SendMessageW(g_modeCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"OVERKILL + Stability"));

        SendMessageW(g_modeCombo, CB_SETCURSEL, 0, 0);

        g_modeWarning = MakeControl(
            0,
            L"STATIC",
            L"STABILITY MODE\r\n"
            L"Attempts to disable execution-speed power throttling for the selected process. May increase power use and heat. FPS gains are not guaranteed.",
            SS_LEFT,
            435, 590, 380, 65,
            0, false, 0, true
        );

        ApplySmallFont(g_modeWarning);

        g_optimizeButton = MakeButton(
            L"OPTIMIZE SELECTED GAME",
            ID_OPTIMIZE,
            50, 670, 330, 48
        );

        g_restoreButton = MakeButton(
            L"RESTORE ORIGINAL SETTINGS",
            ID_RESTORE,
            0, 670, 300, 48,
            true, 45
        );

        MakeLabel(L"MANUAL PID (OPTIONAL)", 50, 745, 280, 25);

        g_pidEdit = MakeControl(
            WS_EX_CLIENTEDGE,
            L"EDIT",
            L"",
            ES_AUTOHSCROLL | WS_TABSTOP | ES_NUMBER,
            50, 775, 230, 35,
            ID_PID
        );

        MakeLabel(
            L"Leave blank to use the selected process.",
            305, 775, 500, 35, true
        );

        ApplySmallFont(g_pidEdit);

        g_optimizeInfo = MakeLabel(
            L"INACTIVE | Select a process and optimization mode.",
            50, 830, 900, 35, true
        );

        ApplySmallFont(g_optimizeInfo);

        MakeLabel(L"OPTIMIZATION PROFILES", 45, 900, 450, 30);

        HWND profileDescription = MakeLabel(
            L"These are recommendations. They do not change game graphics settings.",
            50, 935, 850, 25, true
        );

        ApplySmallFont(profileDescription);

        g_profileCombo = MakeControl(
            0,
            WC_COMBOBOXW,
            L"",
            CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            50, 975, 250, 220,
            ID_PROFILE
        );

        SendMessageW(g_profileCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"Performance"));

        SendMessageW(g_profileCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"Balanced"));

        SendMessageW(g_profileCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(L"Quality"));

        SendMessageW(g_profileCombo, CB_SETCURSEL, 0, 0);

        MakeButton(
            L"SHOW PROFILE",
            ID_SHOW_PROFILE,
            325, 973, 165, 42
        );

        g_profileText = MakeControl(
            0,
            L"STATIC",
            L"Choose a profile and select SHOW PROFILE.",
            SS_LEFT,
            50, 1030, 900, 95,
            0, false, 0, true
        );

        ApplySmallFont(g_profileText);

        MakeLabel(L"SETTINGS FILE CHECK", 45, 1165, 450, 30);

        HWND settingsDescription = MakeLabel(
            L"Check whether a configuration file exists. This tool does not edit it.",
            50, 1200, 850, 25, true
        );

        ApplySmallFont(settingsDescription);

        g_settingsEdit = MakeControl(
            WS_EX_CLIENTEDGE,
            L"EDIT",
            L"",
            ES_AUTOHSCROLL | WS_TABSTOP,
            50, 1240, 400, 35,
            ID_SETTINGS_PATH,
            false, 0, true
        );

        MakeButton(
            L"BROWSE",
            ID_BROWSE,
            0, 1238, 115, 40,
            true, 260
        );

        MakeButton(
            L"CONFIRM",
            ID_CONFIRM,
            0, 1238, 115, 40,
            true, 125
        );

        g_settingsStatus = MakeControl(
            0,
            L"STATIC",
            L"",
            SS_LEFT,
            50, 1285, 900, 25,
            0, false, 0, true
        );

        ApplySmallFont(g_settingsStatus);

        g_status = MakeControl(
            0,
            L"STATIC",
            L"Ready. Scan for a GTA process.",
            SS_LEFT | SS_CENTERIMAGE,
            45, 1370, 1000, 35,
            0, false, 0, true
        );

        UpdateStats();
    }

    void LayoutControls()
    {
        if (!g_main)
            return;

        RECT client{};
        GetClientRect(g_main, &client);

        const int width = client.right;
        const int height = client.bottom;

        const int maxScroll = MaxInt(0, CONTENT_HEIGHT - height);

        g_scrollPosition = ClampInt(
            g_scrollPosition,
            0,
            maxScroll
        );

        for (const LayoutItem& item : g_layout)
        {
            if (!IsWindow(item.hwnd))
                continue;

            int x = item.x;
            int controlWidth = item.width;

            if (item.anchorRight)
            {
                x = width - item.rightMargin - item.width;
            }

            if (item.stretchWidth)
            {
                int rightPadding = 45;

                if (item.hwnd == g_gameCombo)
                    rightPadding = 280;
                else if (item.hwnd == g_progress)
                    rightPadding = 260;
                else if (item.hwnd == g_settingsEdit)
                    rightPadding = 430;

                controlWidth = MaxInt(
                    180,
                    width - item.x - rightPadding
                );
            }

            MoveWindow(
                item.hwnd,
                x,
                item.y - g_scrollPosition,
                controlWidth,
                item.height,
                TRUE
            );
        }

        ShowScrollBar(g_main, SB_VERT, CONTENT_HEIGHT > height);

        SetScrollRange(g_main, SB_VERT, 0, maxScroll, TRUE);
        SetScrollPos(g_main, SB_VERT, g_scrollPosition, TRUE);

        InvalidateRect(g_main, nullptr, TRUE);
    }

    void ScrollBy(int amount)
    {
        RECT client{};
        GetClientRect(g_main, &client);

        const int maxScroll = MaxInt(0, CONTENT_HEIGHT - client.bottom);

        g_scrollPosition = ClampInt(
            g_scrollPosition + amount,
            0,
            maxScroll
        );

        LayoutControls();
    }

    LRESULT CALLBACK WindowProc(
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        switch (message)
        {
        case WM_CREATE:
        {
            g_main = hwnd;

            INITCOMMONCONTROLSEX controls{};

            controls.dwSize = sizeof(controls);
            controls.dwICC = ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;

            InitCommonControlsEx(&controls);

            g_font = CreateFontW(
                16, 0, 0, 0,
                FW_MEDIUM,
                FALSE, FALSE, FALSE,
                DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE,
                L"Segoe UI"
            );

            g_smallFont = CreateFontW(
                13, 0, 0, 0,
                FW_NORMAL,
                FALSE, FALSE, FALSE,
                DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE,
                L"Segoe UI"
            );

            g_titleFont = CreateFontW(
                34, 0, 0, 0,
                FW_BOLD,
                FALSE, FALSE, FALSE,
                DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE,
                L"Segoe UI"
            );

            g_backgroundBrush = CreateSolidBrush(BG);
            g_panelBrush = CreateSolidBrush(PANEL);

            CreateInterface();
            LayoutControls();

            SetTimer(hwnd, TIMER_ID, 1000, nullptr);

            return 0;
        }

        case WM_SIZE:
            LayoutControls();
            return 0;

        case WM_GETMINMAXINFO:
        {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);

            info->ptMinTrackSize.x = MIN_WINDOW_WIDTH;
            info->ptMinTrackSize.y = MIN_WINDOW_HEIGHT;

            return 0;
        }

        case WM_VSCROLL:
        {
            RECT client{};
            GetClientRect(hwnd, &client);

            const int maxScroll = MaxInt(
                0,
                CONTENT_HEIGHT - client.bottom
            );

            switch (LOWORD(wParam))
            {
            case SB_LINEUP:
                ScrollBy(-35);
                break;

            case SB_LINEDOWN:
                ScrollBy(35);
                break;

            case SB_PAGEUP:
                ScrollBy(-200);
                break;

            case SB_PAGEDOWN:
                ScrollBy(200);
                break;

            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                g_scrollPosition = ClampInt(
                    HIWORD(wParam),
                    0,
                    maxScroll
                );

                LayoutControls();
                break;

            default:
                break;
            }

            return 0;
        }

        case WM_MOUSEWHEEL:
            ScrollBy(
                GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -90 : 90
            );

            return 0;

        case WM_SCAN_COMPLETE:
            FinishScan(lParam);
            return 0;

        case WM_COMMAND:
        {
            const int id = LOWORD(wParam);

            switch (id)
            {
            case ID_SCAN:
                StartScan();
                return 0;

            case ID_OPTIMIZE:
                OptimizeGame();
                return 0;

            case ID_RESTORE:
                RestoreGame();
                return 0;

            case ID_SHOW_PROFILE:
                ShowProfile();
                return 0;

            case ID_BROWSE:
                BrowseSettings();
                return 0;

            case ID_CONFIRM:
                ConfirmSettings();
                return 0;

            case ID_GAME:
                if (HIWORD(wParam) == CBN_SELCHANGE)
                    UpdateStats();

                return 0;

            case ID_MODE:
                if (HIWORD(wParam) == CBN_SELCHANGE)
                {
                    const LRESULT mode = SendMessageW(
                        g_modeCombo,
                        CB_GETCURSEL,
                        0,
                        0
                    );

                    if (mode == 2 || mode == 3)
                    {
                        SetStatus(
                            L"Overkill selected. Read the warning before activating.",
                            YELLOW
                        );
                    }
                    else if (mode == 1)
                    {
                        SetStatus(
                            L"Above Normal + Stability selected. Power adjustment is reversible.",
                            PURPLE
                        );
                    }
                    else
                    {
                        SetStatus(L"Above Normal selected.", MUTED);
                    }
                }

                return 0;

            default:
                break;
            }

            break;
        }

        case WM_DRAWITEM:
            DrawButton(
                reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)
            );

            return TRUE;

        case WM_PAINT:
            DrawBackgroundPanels(hwnd);
            return 0;

        case WM_CTLCOLORSTATIC:
        {
            HDC dc = reinterpret_cast<HDC>(wParam);

            HWND control = reinterpret_cast<HWND>(lParam);

            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, UI_TEXT);

            if (control == g_status)
                SetTextColor(dc, g_statusColor);

            if (control == g_subtitle)
                SetTextColor(dc, MUTED);

            if (control == g_modeWarning)
                SetTextColor(dc, YELLOW);

            if (control == g_scanInfo)
                SetTextColor(dc, MUTED);

            if (control == g_optimizeInfo)
                SetTextColor(dc, g_optimizeColor);

            if (control == g_settingsStatus)
                SetTextColor(dc, MUTED);

            return reinterpret_cast<LRESULT>(g_backgroundBrush);
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        {
            HDC dc = reinterpret_cast<HDC>(wParam);

            SetTextColor(dc, UI_TEXT);
            SetBkColor(dc, PANEL);

            return reinterpret_cast<LRESULT>(g_panelBrush);
        }

        case WM_ERASEBKGND:
        {
            RECT rect{};
            GetClientRect(hwnd, &rect);

            FillRect(
                reinterpret_cast<HDC>(wParam),
                &rect,
                g_backgroundBrush
            );

            return 1;
        }

        case WM_TIMER:
            if (wParam == TIMER_ID)
                UpdateStats();

            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_ID);

            if (g_font)
                DeleteObject(g_font);

            if (g_smallFont)
                DeleteObject(g_smallFont);

            if (g_titleFont)
                DeleteObject(g_titleFont);

            if (g_backgroundBrush)
                DeleteObject(g_backgroundBrush);

            if (g_panelBrush)
                DeleteObject(g_panelBrush);

            PostQuitMessage(0);

            return 0;
        }

        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

// Standard Windows entry point.
// SAL annotations added to match the Windows SDK declaration.
int WINAPI wWinMain(
    _In_ HINSTANCE instance,
    _In_opt_ HINSTANCE previousInstance,
    _In_ LPWSTR commandLine,
    _In_ int showCommand)
{
    (void)previousInstance;
    (void)commandLine;

    WNDCLASSEXW windowClass{};

    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = APP_CLASS;
    windowClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    windowClass.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);

    if (!RegisterClassExW(&windowClass))
        return 1;

    HWND window = CreateWindowExW(
        0,
        APP_CLASS,
        APP_TITLE,
        WS_OVERLAPPEDWINDOW | WS_VSCROLL,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        1160,
        900,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    if (!window)
        return 1;

    ShowWindow(window, showCommand);
    UpdateWindow(window);

    MSG message{};

    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    return static_cast<int>(message.wParam);
}
