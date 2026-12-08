#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cfloat>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <atomic>
#include "imgui.h"
#include "menu_theme.h"
// capture_overlay / stream-proof removed.

#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "MinHook.h"
#include "common/bs_cfg.hpp"
#include "esp_geometry.hpp"
#include "radar_geometry.hpp"
#include "common/root_hint.hpp"

#pragma pack(push, 1)
// Cfg struct is declared in bs_cfg.hpp (shared with Menu34).

struct Ent
{
    uint64_t id;
    char name[40];
    char gun[32];
    float head[3];
    float feet[3];
    float head_screen[2];
    float feet_screen[2];
    float distance;
    float hp;
    float max_hp;
    float armor;
    float max_armor;
    int32_t team;
    uint8_t visible;
    uint8_t is_team;
    uint8_t is_monster;
    uint8_t alive;
    uint32_t is_knocked;
    float bones[16][2]; // 16 bones in normalized screen coords [0..1]
};

struct State
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t count;
    uint64_t tick_ms;
    float screen_w;
    float screen_h;
    float local_pos[3];
    float cam_pos[3];
    float cam_forward[3];
    float yaw;
    float pitch;
    float fov;
    uint8_t in_match;
    uint8_t local_valid;
    uint16_t local_hero_id;
};

struct CatHead
{
    uint32_t magic;
    uint32_t version;
    uint32_t hero_count;
    uint32_t gun_count;
};

struct CatEntry
{
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    char name[48];
};

#pragma pack(pop)

static_assert(sizeof(Cfg) == 160, "Cfg size");

static_assert(sizeof(Ent) == 280, "Ent size");

static_assert(sizeof(State) == 84, "State size");

static_assert(sizeof(CatHead) == 16, "CatHead size");

static_assert(sizeof(CatEntry) == 64, "CatEntry size");

static const uint32_t CFG_MAGIC = 0x42534346;

static const uint32_t STATE_MAGIC = 0x42535331;

static const uint32_t CATALOG_MAGIC = 0x42534354;

static const uint32_t VERSION = 7;

static bool ReadOverlayRootHint(std::wstring &root)
{
    std::wstring hint;
    if (!ipc::ReadRootHint(hint))
        return false;
    if (GetFileAttributesW((hint + L"\\ipc").c_str()) == INVALID_FILE_ATTRIBUTES)
        return false;
    root = hint;
    return true;
}

static const std::wstring &PathBase()
{
    static std::wstring base;
    if (base.empty())
    {
        // Manual-mapped images are not in the loader's module list, so
        // GetModuleHandleExW(FROM_ADDRESS) returns nullptr for this DLL. In that
        // case there is no sibling `ipc` to find: the loader's root hint is the
        // only correct answer.
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&PathBase), &self);
        std::wstring dir;
        if (self)
        {
            wchar_t dll[MAX_PATH]{};
            DWORD n = GetModuleFileNameW(self, dll, MAX_PATH);
            dir.assign(dll, n ? n : 0);
            size_t p = dir.find_last_of(L"\\/");
            if (p != std::wstring::npos)
                dir.resize(p);
        }
        std::wstring hint;
        if (!dir.empty() && GetFileAttributesW((dir + L"\\ipc").c_str()) != INVALID_FILE_ATTRIBUTES)
            base = dir;
        else if (ReadOverlayRootHint(hint))
            base = hint;
        else if (dir.empty())
            base = L".";
        else
            base = dir + L"\\..\\..";
    }

    return base;
}

static const std::wstring &IpcDir()
{
    static std::wstring p;
    if (p.empty())
    {
        p = PathBase() + L"\\ipc";
        CreateDirectoryW(p.c_str(), nullptr);
    }

    return p;
}

static const std::wstring &CfgPath()
{
    static std::wstring p = IpcDir() + L"\\cfg.bin";
    return p;
}

static const std::wstring &SavedCfgPath()
{
    static const std::wstring path = []
    {
        wchar_t local[32768]{};
        const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
        if (!size || size >= 32768)
            return IpcDir() + L"\\settings.bin";
        std::wstring dir = std::wstring(local) + L"\\CiyE";
        CreateDirectoryW(dir.c_str(), nullptr);
        dir += L"\\BloodStrike";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\config.bin";
    }();
    return path;
}

static const std::wstring &StatePath()
{
    static std::wstring p = IpcDir() + L"\\state.bin";
    return p;
}

static const std::wstring &CatalogPath()
{
    static std::wstring p = IpcDir() + L"\\catalog.bin";
    return p;
}

static const std::wstring &LogPath()
{
    static std::wstring p = PathBase() + L"\\overlay_log.txt";
    return p;
}

// F_* flag enums are declared in bs_cfg.hpp.

static const ImU32 ACCENT = IM_COL32(164, 143, 246, 255);

static const ImU32 ACCENT_SOFT = IM_COL32(164, 143, 246, 120);

static const ImU32 COL_VIS = IM_COL32(96, 235, 155, 240);

static const ImU32 COL_HID = IM_COL32(240, 90, 90, 235);

static const ImU32 COL_TEAM = IM_COL32(90, 170, 255, 220);

static const ImU32 COL_MON = IM_COL32(255, 200, 80, 235);

static const ImVec4 ACCENT4 = ImVec4(.643f, .561f, .965f, 1.f);

static const ImVec4 DIM4 = ImVec4(0.62f, 0.63f, 0.67f, 1.0f);

using PresentFn = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain *, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain *, UINT, UINT, UINT, DXGI_FORMAT, UINT);

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static HMODULE g_hmodule = nullptr;

static bool g_unloading = false;

static PresentFn g_present = nullptr;

static Present1Fn g_present1 = nullptr;

// The overlay is manual-mapped, so the loader never reserves a TLS slot for
// this image: `thread_local` would read a foreign index. The recursion guard
// is a plain global holding the presenting thread id instead. Present runs on
// one thread at a time; the id is what decides re-entry, not a per-thread bool.
static DWORD g_present_thread = 0;
struct PresentScope
{
    explicit PresentScope(DWORD thread) : prev(g_present_thread) { g_present_thread = thread; }
    ~PresentScope() { g_present_thread = prev; }
    PresentScope(const PresentScope &) = delete;
    PresentScope &operator=(const PresentScope &) = delete;
    DWORD prev;
};

static ResizeBuffersFn g_resize = nullptr;

static WNDPROC g_wndproc = nullptr;

static HWND g_hwnd = nullptr;
static bool g_input_attached = false;
static bool g_menu_owns_capture = false;
static UINT MenuInputCloseMessage()
{
    static const UINT message = RegisterWindowMessageW(L"CiyE.MenuInput.Close");
    return message;
}

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
#ifndef WDA_NONE
#define WDA_NONE 0x00000000
#endif

static IDXGISwapChain *g_swapchain = nullptr;

static ID3D11Device *g_device = nullptr;

static ID3D11DeviceContext *g_context = nullptr;

static ID3D11RenderTargetView *g_rtv = nullptr;

static UINT g_width = 0;

static UINT g_height = 0;

static UINT g_client_w = 0;

static UINT g_client_h = 0;

static bool g_display_dirty = false;

static bool g_reset_menu_pos = false;

static bool g_imgui_ready = false;

static bool g_init_failed = false;

static HANDLE g_shm_cfg_h = nullptr;

static void *g_shm_cfg_p = nullptr;

static constexpr int UDP_STATE_PORT = 47200;
static void Log(const char *fmt, ...);

// ---------------------------------------------------------------------------
// Present path bookkeeping.
//
// Two problems this exists for, both seen on match load where the engine
// recreates its swapchain:
//
//  * Present can be called from more than one thread (loader swapchain, match
//    swapchain). ImGui and the RTV/swapchain globals are not thread safe, so a
//    second entrant must not touch them at all - it forwards to the original
//    Present untouched.
//  * If the render thread ever blocks inside the hook, the game freezes with
//    the process still alive. A watchdog thread records the stage the render
//    thread is sitting in, so the log names the call instead of going silent.
// ---------------------------------------------------------------------------
static volatile LONG g_render_gate = 0;
static std::atomic<int> g_stage{0};
static std::atomic<unsigned long long> g_stage_since{0};
static std::atomic<unsigned> g_stage_thread{0};
static volatile bool g_watch_running = true;
static HANDLE g_watch_thread = nullptr;

enum PresentStage
{
    STAGE_IDLE = 0,
    STAGE_ENTER,
    STAGE_BIND,
    STAGE_POLL,
    STAGE_INPUT,
    STAGE_RTV,
    STAGE_NEWFRAME,
    STAGE_DRAW,
    STAGE_RENDER,
    STAGE_DRAWDATA,
    STAGE_FORWARD,
    STAGE_RESIZE,
};

static void Stage(int stage)
{
    g_stage_since.store(GetTickCount64());
    g_stage_thread.store(GetCurrentThreadId());
    g_stage.store(stage);
}

static void StageEnd()
{
    g_stage.store(STAGE_IDLE);
    g_stage_since.store(0);
}

/// One thread at a time inside the hook. Never blocks: a second caller is told
/// the gate is taken and forwards straight to the original Present.
struct RenderGate
{
    bool held;
    RenderGate() : held(InterlockedCompareExchange(&g_render_gate, 1, 0) == 0) {}
    ~RenderGate()
    {
        if (held)
            InterlockedExchange(&g_render_gate, 0);
    }
};

static DWORD WINAPI WatchThread(LPVOID)
{
    unsigned long long reported = 0;
    while (g_watch_running)
    {
        Sleep(500);
        int stage = g_stage.load();
        unsigned long long since = g_stage_since.load();
        if (stage == STAGE_IDLE || since == 0)
        {
            reported = 0;
            continue;
        }
        unsigned long long age = GetTickCount64() - since;
        if (age < 2000 || since == reported)
            continue;
        reported = since;
        Log("present stall stage=%d tid=%u age=%llums", stage,
            (unsigned)g_stage_thread.load(), age);
    }
    return 0;
}

static void StartWatchdog()
{
    g_watch_running = true;
    g_watch_thread = CreateThread(nullptr, 0, WatchThread, nullptr, 0, nullptr);
}

static void StopWatchdog()
{
    g_watch_running = false;
    if (g_watch_thread)
    {
        WaitForSingleObject(g_watch_thread, 1000);
        CloseHandle(g_watch_thread);
        g_watch_thread = nullptr;
    }
}

static SOCKET g_udp_sock = INVALID_SOCKET;
static CRITICAL_SECTION g_udp_cs;
static uint8_t g_udp_buf[65536];
static int g_udp_len = 0;
static bool g_udp_running = false;
static HANDLE g_udp_thread = nullptr;

static DWORD WINAPI UdpRecvThread(LPVOID)
{
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return 0;

    g_udp_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_udp_sock == INVALID_SOCKET)
        return 0;

    int rcv_buf = 512 * 1024;
    setsockopt(g_udp_sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&rcv_buf), sizeof(rcv_buf));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(UDP_STATE_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (::bind(g_udp_sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == SOCKET_ERROR)
    {
        Log("udp bind :%d failed (%d)", UDP_STATE_PORT, WSAGetLastError());
        closesocket(g_udp_sock);
        g_udp_sock = INVALID_SOCKET;
        return 0;
    }
    Log("udp bound :%d", UDP_STATE_PORT);

    while (g_udp_running)
    {
        char buf[65536];
        int n = recvfrom(g_udp_sock, buf, sizeof(buf), 0, nullptr, nullptr);
        if (n > 0)
        {
            EnterCriticalSection(&g_udp_cs);
            memcpy(g_udp_buf, buf, n);
            g_udp_len = n;
            LeaveCriticalSection(&g_udp_cs);
        }
        else
        {
            Sleep(1);
        }
    }

    closesocket(g_udp_sock);
    g_udp_sock = INVALID_SOCKET;
    WSACleanup();
    return 0;
}

static void StartUdpReceiver()
{
    InitializeCriticalSection(&g_udp_cs);
    g_udp_running = true;
    g_udp_thread = CreateThread(nullptr, 0, UdpRecvThread, nullptr, 0, nullptr);
}

static void StopUdpReceiver()
{
    g_udp_running = false;
    if (g_udp_sock != INVALID_SOCKET)
        closesocket(g_udp_sock);
    if (g_udp_thread)
    {
        WaitForSingleObject(g_udp_thread, 2000);
        CloseHandle(g_udp_thread);
        g_udp_thread = nullptr;
    }
    DeleteCriticalSection(&g_udp_cs);
}

static void InitSharedMemory()
{
    if (!g_shm_cfg_h)
    {
        g_shm_cfg_h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Cfg), "Local\\BS_IPC_CFG");
        if (g_shm_cfg_h)
        {
            g_shm_cfg_p = MapViewOfFile(g_shm_cfg_h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Cfg));
        }
    }
}

Cfg g_cfg{};

static bool g_cfg_ready = false;
static bool g_cfg_writable = true;
static std::string g_cfg_error;

bool g_cfg_dirty = false;

static ULONGLONG g_last_state_poll = 0;

static ULONGLONG g_last_cfg_save = 0;

static State g_state{};

static std::vector<Ent> g_ents;

static std::vector<CatEntry> g_heroes;

static std::vector<CatEntry> g_guns;

static std::vector<uint32_t> g_hero_ids;

static std::vector<uint32_t> g_gun_ids;

static std::vector<uint32_t> g_knife_ids;

static std::vector<uint32_t> g_weapon_ids;

static std::unordered_map<uint32_t, std::vector<int>> g_hero_skins;

static std::unordered_map<uint32_t, std::vector<int>> g_gun_skins;

static std::unordered_map<uint32_t, std::string> g_gun_label;

static std::unordered_map<uint32_t, uint32_t> g_gun_kind;

static std::unordered_map<uint32_t, uint32_t> g_gun_default;

static bool g_catalog_ready = false;

static std::vector<uint8_t> g_buffer;

static ImFont *g_font_big = nullptr;
static ImFont *g_font_esp = nullptr;

static int g_bind_slot = 0;

static bool g_bind_armed = false;

static int g_hero_sel = 0;

static int g_knife_sel = 0;

static int g_weapon_sel = 0;

static char g_search[64] = {};

static int g_tab = 0;

// Has/SetF are declared inline in bs_cfg.hpp.

// The log is opened per call with FILE_SHARE_READ|WRITE: a persistent CRT
// handle takes an exclusive lock and the log cannot be tailed while the game
// runs, which is exactly when it is needed.
static void Log(const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    OutputDebugStringA(msg);
    OutputDebugStringA("\n");

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char line[1152];
    int n = snprintf(line, sizeof(line), "%02u:%02u:%02u %s\r\n",
                     st.wHour, st.wMinute, st.wSecond, msg);
    if (n <= 0)
        return;

    HANDLE h = CreateFileW(LogPath().c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(h, line, (DWORD)n, &written, nullptr);
    CloseHandle(h);
}

static bool ReadAll(const wchar_t *path, std::vector<uint8_t> &out)
{
    HANDLE h = CreateFileW(path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 16 * 1024 * 1024)
    {
        CloseHandle(h);
        return false;
    }

    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    BOOL ok = ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok)
    {
        out.clear();
        return false;
    }

    out.resize(got);
    return true;
}

static bool WriteAll(const wchar_t *path, const void *data, size_t size)
{
    std::wstring tmp = std::wstring(path) + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD wrote = 0;
    BOOL ok = WriteFile(h, data, static_cast<DWORD>(size), &wrote, nullptr);
    CloseHandle(h);
    if (!ok || wrote != size)
    {
        DeleteFileW(tmp.c_str());
        return false;
    }

    if (!MoveFileExW(tmp.c_str(), path, MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileW(tmp.c_str());
        return false;
    }

    return true;
}

static void DefaultCfg()
{
    ZeroMemory(&g_cfg, sizeof(g_cfg));
    g_cfg.magic = CFG_MAGIC;
    g_cfg.version = VERSION;
    g_cfg.flags = F_MENU_OPEN | F_ESP | F_ESP_BOX | F_ESP_SKELETON | F_ESP_NAME | F_ESP_DISTANCE |
                  F_ESP_HEALTH | F_ESP_ARMOR | F_ESP_HEADDOT | F_AIM_FOV_CIRCLE | F_AIM_PREDICT |
                  F_UNLOCK_EFFECTS | F_BLOCK_REPORT |
                  F_RECOIL | F_ESP_COUNT | F_ESP_OUTLINE | F_ESP_GRADIENT | F_ESP_SHADOW;
    g_cfg.aim_key = VK_RBUTTON;
    g_cfg.col_fov = IM_COL32(89, 162, 255, 180);
    g_cfg.menu_key = VK_INSERT;
    g_cfg.aim_fov = 8.0f;
    g_cfg.aim_smooth = 0.35f;
    g_cfg.aim_max_dist = 400.0f;
    g_cfg.human_smooth = 0.5f;
    g_cfg.pad[0] = CFG_UI_TAG;
    g_cfg.pad[1] = 2;
    g_cfg.humanize = 0.0f; // 0 = pure memory damping (pyexec); raise to add mouse counter-drag.
    g_cfg.aim_bone = 0;
    g_cfg.reserved = OPT_AIM_BONES_SET | OPT_AIM_HEAD | OPT_FOV_COLOR_SET;
    g_cfg.esp_max_dist = 400;
    g_cfg.col_box = IM_COL32(96, 235, 155, 240);
    g_cfg.col_box_hidden = IM_COL32(240, 90, 90, 235);
    g_cfg.col_team = IM_COL32(90, 170, 255, 220);
    g_cfg.col_monster = IM_COL32(255, 200, 80, 235);
    g_cfg.col_skel = IM_COL32(96, 235, 155, 235);
    g_cfg.col_line = IM_COL32(89, 113, 162, 190);
    g_cfg.col_name = IM_COL32(236, 237, 241, 255);
    g_cfg.col_gun = IM_COL32(214, 216, 222, 235);
    g_cfg.col_dist = IM_COL32(200, 205, 215, 240);
    g_cfg.col_health = IM_COL32(96, 235, 155, 240);
    g_cfg.col_armor = IM_COL32(80, 180, 255, 240);
    g_cfg.col_headdot = IM_COL32(255, 255, 255, 235);
    g_cfg.col_count = IM_COL32(96, 235, 155, 255);
    g_cfg.esp_style = 0;
    g_cfg.box_thickness = 1.5f;
    g_cfg.skin_hero_item = 0;
    g_cfg.skin_gun_item = 0;
    g_cfg.skin_knife_item = 0;
    g_cfg.auto_skin = 1;
}

static bool LoadCfg()
{
    std::vector<uint8_t> buf;
    g_cfg_error.clear();
    const DWORD attributes = GetFileAttributesW(SavedCfgPath().c_str());
    const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
    const bool missing = attributes == INVALID_FILE_ATTRIBUTES && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
    const bool read = ReadAll((missing ? CfgPath() : SavedCfgPath()).c_str(), buf);
    if (!read || buf.size() != sizeof(Cfg))
    {
        DefaultCfg();
        g_cfg_ready = g_cfg_dirty = true;
        g_cfg_writable = missing;
        if (!missing)
            g_cfg_error = "Config read failed. Save to replace.";
        return false;
    }
    Cfg c{};
    memcpy(&c, buf.data(), sizeof(c));
    if (c.magic != CFG_MAGIC || c.version != VERSION)
    {
        DefaultCfg();
        g_cfg_ready = g_cfg_dirty = true;
        g_cfg_writable = missing;
        if (!missing)
            g_cfg_error = "Invalid config. Save to replace.";
        return false;
    }
    if (!std::isfinite(c.aim_fov) || c.aim_fov < 1.0f || c.aim_fov > 180.0f)
        c.aim_fov = 8.0f;
    if (!std::isfinite(c.aim_smooth) || c.aim_smooth < 0.01f || c.aim_smooth > 1.0f)
        c.aim_smooth = 0.35f;
    if (!std::isfinite(c.aim_max_dist) || c.aim_max_dist < 10.0f || c.aim_max_dist > 2000.0f)
        c.aim_max_dist = 400.0f;
    if (!std::isfinite(c.humanize) || c.humanize < 0.0f || c.humanize > 2.0f)
        c.humanize = 0.0f;
    if (c.esp_max_dist < 10 || c.esp_max_dist > 2000)
        c.esp_max_dist = 400;
    if (!std::isfinite(c.box_thickness) || c.box_thickness < 0.5f || c.box_thickness > 5.0f)
        c.box_thickness = 1.5f;
    if (c.col_box == 0)
        c.col_box = IM_COL32(96, 235, 155, 240);
    if (c.col_box_hidden == 0)
        c.col_box_hidden = IM_COL32(240, 90, 90, 235);
    if (c.col_team == 0)
        c.col_team = IM_COL32(90, 170, 255, 220);
    if (c.col_monster == 0)
        c.col_monster = IM_COL32(255, 200, 80, 235);
    if (c.col_skel == 0)
        c.col_skel = IM_COL32(96, 235, 155, 235);
    if (c.col_line == 0)
        c.col_line = IM_COL32(89, 113, 162, 190);
    if (c.col_name == 0)
        c.col_name = IM_COL32(236, 237, 241, 255);
    if (c.col_gun == 0)
        c.col_gun = IM_COL32(214, 216, 222, 235);
    if (c.col_dist == 0)
        c.col_dist = IM_COL32(200, 205, 215, 240);
    if (c.col_health == 0)
        c.col_health = IM_COL32(96, 235, 155, 240);
    if (c.col_armor == 0)
        c.col_armor = IM_COL32(80, 180, 255, 240);
    if (c.col_headdot == 0)
        c.col_headdot = IM_COL32(255, 255, 255, 235);
    if (c.col_count == 0)
        c.col_count = IM_COL32(96, 235, 155, 255);
    if (c.aim_bone < 0 || c.aim_bone > 4)
        c.aim_bone = 0;
    if (c.aim_key < 0 || c.aim_key > 255)
        c.aim_key = VK_RBUTTON;
    if (c.menu_key < 0 || c.menu_key > 255)
        c.menu_key = VK_INSERT;
    if (!(c.reserved & OPT_AIM_BONES_SET))
    {
        uint32_t bones = (c.flags & F_AIM_MULTIPOINT) || c.aim_bone == 4 ? OPT_AIM_BONE_MASK : c.aim_bone == 0 ? OPT_AIM_HEAD
                                                                                           : c.aim_bone == 1   ? OPT_AIM_NECK
                                                                                                               : OPT_AIM_BODY;
        c.reserved = (c.reserved & ~OPT_AIM_BONE_MASK) | OPT_AIM_BONES_SET | bones;
    }
    if (!(c.reserved & OPT_AIM_BONE_MASK))
        c.reserved |= OPT_AIM_HEAD;
    if (!(c.reserved & OPT_FOV_COLOR_SET))
    {
        c.col_fov = IM_COL32(89, 162, 255, 180);
        c.reserved |= OPT_FOV_COLOR_SET;
    }
    c.flags &= ~F_AIM_MULTIPOINT;
    if (!std::isfinite(c.human_smooth) || c.human_smooth < 0.01f || c.human_smooth > 1.f)
        c.human_smooth = 0.5f;
    if (c.pad[0] != CFG_UI_TAG || c.pad[1] > 4)
    {
        c.pad[0] = CFG_UI_TAG;
        c.pad[1] = 2;
        c.pad[2] = 0;
    }
    c.pad[2] = c.pad[2] ? 1u : 0u;
    // Session commands must never be replayed when loading persistent preferences.
    c.flags = (c.flags & ~F_EXIT_CHEAT) | F_MENU_OPEN;
    c.apply_seq = c.apply_item = 0;
    c.apply_type = 0;
    g_cfg = c;
    g_cfg_ready = g_cfg_dirty = g_cfg_writable = true;
    return true;
}

static bool SaveCfg()
{
    if (!g_cfg_ready)
        return false;
    g_cfg.magic = CFG_MAGIC;
    g_cfg.version = VERSION;
    if (++g_cfg.seq == 0)
        ++g_cfg.seq;
    if (g_shm_cfg_p)
        memcpy(g_shm_cfg_p, &g_cfg, sizeof(g_cfg));
    const bool published = WriteAll(CfgPath().c_str(), &g_cfg, sizeof(g_cfg));
    if (!g_cfg_writable)
        return false;
    Cfg saved = g_cfg;
    saved.flags &= ~(F_MENU_OPEN | F_EXIT_CHEAT);
    saved.apply_seq = saved.apply_item = 0;
    saved.apply_type = 0;
    if (!WriteAll(SavedCfgPath().c_str(), &saved, sizeof(saved)))
    {
        g_cfg_error = "Config save failed. Check permissions.";
        return false;
    }
    if (!published)
    {
        g_cfg_error = "Saved; runtime update pending.";
        return false;
    }
    g_cfg_dirty = false;
    g_cfg_error.clear();
    return true;
}

bool SaveConfiguration()
{
    g_cfg_dirty = true;
    g_cfg_writable = true;
    return SaveCfg();
}

const char *ConfigurationStatus()
{
    if (!g_cfg_error.empty())
        return g_cfg_error.c_str();
    return g_cfg_dirty ? "Pending save..." : "Saved automatically";
}

static void ApplyMenuPreferences()
{
    const bool valid = g_cfg.pad[0] == CFG_UI_TAG && g_cfg.pad[1] <= 4;
    CiyEUi::SetTheme(valid ? g_cfg.pad[1] : 2);
    CiyEUi::ReducedMotion = valid && g_cfg.pad[2] != 0;
    CiyEUi::ApplyStyle();
}

static void ResetCfg()
{
    DefaultCfg();
    g_cfg_ready = true;
    g_cfg_dirty = true;
    ApplyMenuPreferences();
    SaveConfiguration();
}

enum : uint32_t
{
    OPT_AIM_TOGGLE = 1u << 0,
};

static bool OptAimToggle()
{
    return (g_cfg.reserved & OPT_AIM_TOGGLE) != 0;
}

static void SetOptAimToggle(bool on)
{
    if (on)
        g_cfg.reserved |= OPT_AIM_TOGGLE;
    else
        g_cfg.reserved &= ~OPT_AIM_TOGGLE;
    g_cfg_dirty = true;
}

static bool LoadState()
{
    EnterCriticalSection(&g_udp_cs);
    if (g_udp_len >= static_cast<int>(sizeof(State)))
    {
        const State *s = reinterpret_cast<const State *>(g_udp_buf);
        if (s->magic == STATE_MAGIC && s->version == VERSION && s->seq != g_state.seq)
        {
            g_state = *s;
            uint32_t count = s->count;
            if (count > 128)
                count = 128;
            size_t needed = sizeof(State) + count * sizeof(Ent);
            if (static_cast<size_t>(g_udp_len) >= needed)
            {
                g_ents.resize(count);
                if (count > 0)
                    memcpy(g_ents.data(), g_udp_buf + sizeof(State), count * sizeof(Ent));
            }
            static ULONGLONG last_trace = 0;
            const ULONGLONG now = GetTickCount64();
            if (now - last_trace >= 2000)
            {
                last_trace = now;
                Log("state seq=%u count=%u in_match=%u len=%d screen=%.0fx%.0f",
                    s->seq, count, s->in_match, g_udp_len, s->screen_w, s->screen_h);
            }
        }
        else
        {
            static ULONGLONG last_reject = 0;
            const ULONGLONG now = GetTickCount64();
            if (now - last_reject >= 2000)
            {
                last_reject = now;
                Log("state rejected magic=0x%X ver=%u seq=%u prv=%u len=%d",
                    s->magic, s->version, s->seq, g_state.seq, g_udp_len);
            }
        }
    }
    LeaveCriticalSection(&g_udp_cs);
    return true;
}

static std::string NameOf(const CatEntry &e)
{
    char buf[49];
    memcpy(buf, e.name, 48);
    buf[48] = 0;
    return std::string(buf);
}

static const char *HeroNameById(uint32_t id)
{
    switch (id)
    {
    case 101:
        return "Ethan";
    case 102:
        return "Jet";
    case 103:
        return "Nova";
    case 104:
        return "Val";
    case 105:
        return "Hank";
    case 106:
        return "Spike";
    case 107:
        return "E.M.";
    case 108:
        return "Krak";
    case 110:
        return "Ran";
    case 111:
        return "Nach";
    case 112:
        return "Blas";
    case 113:
        return "Zero";
    case 114:
        return "Volt";
    case 115:
        return "Emma";
    case 116:
        return "Kain";
    case 117:
        return "Katy";
    case 119:
        return "Jack";
    case 122:
        return "Luci";
    case 124:
        return "Alon";
    case 125:
        return "Vox";
    default:
        return nullptr;
    }
}

static std::string HeroLabel(uint32_t id, const CatEntry *e)
{
    if (const char *n = HeroNameById(id))
        return std::string(n);
    if (e)
    {
        char tag[5] = {};
        uint32_t d = e->d;
        tag[0] = (char)(d & 0xFF);
        tag[1] = (char)((d >> 8) & 0xFF);
        tag[2] = (char)((d >> 16) & 0xFF);
        tag[3] = (char)((d >> 24) & 0xFF);
        for (int i = 0; i < 4; ++i)
        {
            if (tag[i] < 32 || tag[i] > 126)
                tag[i] = 0;
        }

        for (int i = 3; i >= 0; --i)
        {
            if (tag[i] == ' ' || tag[i] == 0)
                tag[i] = 0;
            else
                break;
        }

        if (tag[0])
            return std::string(tag);
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "Hero %u", id);
    return std::string(buf);
}

static void LoadCatalog()
{
    if (!ReadAll(CatalogPath().c_str(), g_buffer) || g_buffer.size() < sizeof(CatHead))
        return;
    CatHead h{};
    memcpy(&h, g_buffer.data(), sizeof(h));
    if (h.magic != CATALOG_MAGIC || h.version != VERSION)
        return;
    if (h.gun_count < 100)
        return;
    size_t need = sizeof(CatHead) + (size_t)h.hero_count * sizeof(CatEntry) + (size_t)h.gun_count * sizeof(CatEntry);
    if (g_buffer.size() < need)
        return;
    g_heroes.resize(h.hero_count);
    g_guns.resize(h.gun_count);
    const uint8_t *p = g_buffer.data() + sizeof(CatHead);
    if (h.hero_count)
        memcpy(g_heroes.data(), p, (size_t)h.hero_count * sizeof(CatEntry));
    p += (size_t)h.hero_count * sizeof(CatEntry);
    if (h.gun_count)
        memcpy(g_guns.data(), p, (size_t)h.gun_count * sizeof(CatEntry));
    g_hero_skins.clear();
    g_gun_skins.clear();
    g_gun_label.clear();
    g_gun_kind.clear();
    g_gun_default.clear();
    g_hero_ids.clear();
    g_gun_ids.clear();
    g_knife_ids.clear();
    g_weapon_ids.clear();
    for (size_t i = 0; i < g_heroes.size(); ++i)
    {
        const auto &e = g_heroes[i];
        auto &v = g_hero_skins[e.a];
        if (v.empty())
            g_hero_ids.push_back(e.a);
        v.push_back((int)i);
    }

    for (size_t i = 0; i < g_guns.size(); ++i)
    {
        const auto &e = g_guns[i];
        auto &v = g_gun_skins[e.b];
        if (v.empty())
        {
            g_gun_ids.push_back(e.b);
            g_gun_label[e.b] = NameOf(e);
            g_gun_kind[e.b] = e.d;
        }

        if (g_gun_default.find(e.b) == g_gun_default.end() && e.c == 0)
        {
            g_gun_default[e.b] = e.a;
        }

        v.push_back((int)i);
    }

    for (uint32_t gid : g_gun_ids)
    {
        if (g_gun_default.find(gid) == g_gun_default.end())
        {
            auto it = g_gun_skins.find(gid);
            if (it != g_gun_skins.end() && !it->second.empty())
            {
                g_gun_default[gid] = g_guns[(size_t)it->second[0]].a;
            }
        }
    }

    for (uint32_t gid : g_gun_ids)
    {
        uint32_t k = g_gun_kind[gid];
        if (k >= 2)
            g_knife_ids.push_back(gid);
        else
            g_weapon_ids.push_back(gid);
    }

    std::sort(g_hero_ids.begin(), g_hero_ids.end());
    std::sort(g_gun_ids.begin(), g_gun_ids.end());
    std::sort(g_knife_ids.begin(), g_knife_ids.end());
    std::sort(g_weapon_ids.begin(), g_weapon_ids.end());
    g_catalog_ready = true;
    Log("catalog loaded heroes=%u guns=%u knife_guns=%u weapon_guns=%u",
        h.hero_count, h.gun_count, (unsigned)g_knife_ids.size(), (unsigned)g_weapon_ids.size());
}

static bool ContainsNoCase(const std::string &hay, const char *needle)
{
    if (!needle || !needle[0])
        return true;
    size_t n = strlen(needle);
    if (n > hay.size())
        return false;
    for (size_t i = 0; i + n <= hay.size(); ++i)
    {
        bool ok = true;
        for (size_t j = 0; j < n; ++j)
        {
            unsigned char a = (unsigned char)hay[i + j];
            unsigned char b = (unsigned char)needle[j];
            if (a >= 'A' && a <= 'Z')
                a = (unsigned char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z')
                b = (unsigned char)(b - 'A' + 'a');
            if (a != b)
            {
                ok = false;
                break;
            }
        }

        if (ok)
            return true;
    }

    return false;
}

static const char *KeyName(int32_t vk)
{
    static char buf[64];
    if (vk == 0)
        return "None";
    if (vk == VK_LBUTTON)
        return "Mouse1";
    if (vk == VK_RBUTTON)
        return "Mouse2";
    if (vk == VK_MBUTTON)
        return "Mouse3";
    if (vk == VK_XBUTTON1)
        return "Mouse4";
    if (vk == VK_XBUTTON2)
        return "Mouse5";
    UINT sc = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC) << 16;
    if (vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT ||
        vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN || vk == VK_DIVIDE || vk == VK_NUMLOCK)
        sc |= 1u << 24;
    if (GetKeyNameTextA((LONG)sc, buf, sizeof(buf)) > 0)
        return buf;
    snprintf(buf, sizeof(buf), "VK%u", (unsigned)vk);
    return buf;
}

static void BeginBind(int slot)
{
    g_bind_slot = slot;
    g_bind_armed = false;
}

static SHORT RawAsyncKeyState(int vk);

static void CaptureBind(int vk)
{
    if (vk <= 0 || vk > 255)
        return;
    if (g_bind_slot == 1)
        g_cfg.aim_key = vk;
    else if (g_bind_slot == 3)
        g_cfg.menu_key = vk;
    g_bind_slot = 0;
    g_bind_armed = false;
    g_cfg_dirty = true;
}

static void ProcessBind()
{
    if (!g_bind_slot)
        return;
    int found = 0;
    for (int vk = 1; vk < 256; ++vk)
    {
        if ((RawAsyncKeyState(vk) & 0x8000) != 0)
        {
            found = vk;
            break;
        }
    }

    if (!found)
    {
        g_bind_armed = true;
        return;
    }

    if (!g_bind_armed)
        return;
    CaptureBind(found);
}

static bool FlagCheck(const char *label, uint32_t flag)
{
    bool b = Has(flag);
    if (CiyEUi::Toggle(label, &b, ImGui::GetContentRegionAvail().x))
    {
        SetF(flag, b);
        return true;
    }

    return false;
}

static bool SliderI32(const char *label, int32_t &v, int32_t lo, int32_t hi)
{
    int tmp = v;
    if (CiyEUi::Slider(label, &tmp, lo, hi, "%d"))
    {
        v = tmp;
        g_cfg_dirty = true;
        return true;
    }

    return false;
}

static bool SliderF32(const char *label, float &v, float lo, float hi, const char *fmt)
{
    float tmp = v;
    if (CiyEUi::Slider(label, &tmp, lo, hi, fmt))
    {
        v = tmp;
        g_cfg_dirty = true;
        return true;
    }

    return false;
}

// Inventory wire format: <III> magic/version/count, then CatEntry records.
// Entry a=type, b=hero/weapon group, c=selection ID, d=selected for auto apply.
static constexpr uint32_t SKIN_INVENTORY_MAGIC = 0x42534956;
static constexpr size_t MAX_SKIN_INVENTORY = 4096;
static std::vector<CatEntry> g_skin_inventory;
static bool g_inventory_loaded = false;
static bool g_inventory_exists = false;
static bool g_inventory_writable = true;
static std::string g_inventory_error;

static const std::wstring &SkinInventoryPath()
{
    static const std::wstring path = []
    {
        wchar_t local[32768]{};
        DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
        if (!count || count >= 32768)
            return IpcDir() + L"\\skin_inventory.bin";
        std::wstring folder = std::wstring(local) + L"\\CiyE";
        CreateDirectoryW(folder.c_str(), nullptr);
        folder += L"\\BloodStrike";
        CreateDirectoryW(folder.c_str(), nullptr);
        return folder + L"\\skin_inventory.bin";
    }();
    return path;
}

static bool SaveSkinInventory(const std::vector<CatEntry> &entries);

static void LoadSkinInventory(bool reload = false)
{
    if (g_inventory_loaded && !reload)
        return;
    g_inventory_loaded = true;
    g_inventory_error.clear();
    if (GetFileAttributesW(SkinInventoryPath().c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        {
            g_inventory_exists = false;
            g_inventory_writable = true;
            g_skin_inventory.clear();
            return;
        }
    }
    g_inventory_exists = true;
    g_inventory_writable = false;
    std::vector<uint8_t> bytes;
    if (!ReadAll(SkinInventoryPath().c_str(), bytes) || bytes.size() < 12)
    {
        g_inventory_error = "Cannot read Inventory. Your saved file has not been changed.";
        return;
    }
    uint32_t header[3]{};
    memcpy(header, bytes.data(), sizeof(header));
    if (header[0] != SKIN_INVENTORY_MAGIC || header[1] != 1 || header[2] > MAX_SKIN_INVENTORY ||
        bytes.size() != sizeof(header) + size_t(header[2]) * sizeof(CatEntry))
    {
        g_inventory_error = "Inventory format is invalid. Your saved file has not been changed.";
        return;
    }
    std::vector<CatEntry> entries(header[2]);
    if (!entries.empty())
        memcpy(entries.data(), bytes.data() + sizeof(header), entries.size() * sizeof(CatEntry));
    std::unordered_map<uint64_t, bool> ids, active_slots;
    for (auto &entry : entries)
    {
        const uint64_t id = (uint64_t(entry.a) << 32) | entry.c;
        const uint64_t slot = (uint64_t(entry.a) << 32) | entry.b;
        if (entry.a < 1 || entry.a > 3 || !entry.b || !entry.c || entry.d > 1 || ids.count(id) ||
            (entry.d && active_slots.count(slot)))
        {
            g_inventory_error = "Inventory contains invalid entries. Your saved file has not been changed.";
            return;
        }
        ids[id] = true;
        if (entry.d)
            active_slots[slot] = true;
        entry.name[47] = 0;
    }
    const auto old_size = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [](const CatEntry &entry)
                                 { return !entry.d; }),
                  entries.end());
    g_skin_inventory.swap(entries);
    g_inventory_writable = true;
    if (g_skin_inventory.size() != old_size)
        SaveSkinInventory(g_skin_inventory);
}

static bool SaveSkinInventory(const std::vector<CatEntry> &entries)
{
    if (!g_inventory_writable)
        return false;
    if (entries.size() > MAX_SKIN_INVENTORY)
    {
        g_inventory_error = "Inventory is full. Remove a saved skin before adding another.";
        return false;
    }
    uint32_t header[] = {SKIN_INVENTORY_MAGIC, 1, static_cast<uint32_t>(entries.size())};
    std::vector<uint8_t> bytes(sizeof(header) + entries.size() * sizeof(CatEntry));
    memcpy(bytes.data(), header, sizeof(header));
    if (!entries.empty())
        memcpy(bytes.data() + sizeof(header), entries.data(), entries.size() * sizeof(CatEntry));
    if (!WriteAll(SkinInventoryPath().c_str(), bytes.data(), bytes.size()))
    {
        g_inventory_error = "Could not save Inventory. Check folder permissions and select the skin again.";
        return false;
    }
    g_skin_inventory = entries;
    g_inventory_exists = true;
    g_inventory_error.clear();
    return true;
}

static bool RememberSkin(uint32_t type, uint32_t selection)
{
    LoadSkinInventory();
    if (!g_inventory_writable)
        return false;
    CatEntry saved{};
    bool found = false;
    if (type == 1)
    {
        for (const auto &entry : g_heroes)
            if (entry.c == selection)
            {
                saved = entry;
                saved.b = entry.a;
                found = true;
                break;
            }
    }
    else if (type == 2 || type == 3)
    {
        for (const auto &entry : g_guns)
            if (entry.a == selection && (entry.d >= 2) == (type == 3))
            {
                saved = entry;
                found = true;
                break;
            }
    }
    if (!found)
        for (const auto &entry : g_skin_inventory)
            if (entry.a == type && entry.c == selection)
            {
                saved = entry;
                found = true;
                break;
            }
    if (!found || !saved.b || !selection)
    {
        g_inventory_error = "This skin is not in the catalog or Inventory. Reload the catalog and try again.";
        return false;
    }
    saved.a = type;
    saved.c = selection;
    saved.d = 1;
    auto entries = g_skin_inventory;
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const CatEntry &entry)
                                 { return !entry.d || (entry.a == type && (entry.b == saved.b || entry.c == selection)); }),
                  entries.end());
    // Keep one equipped skin per slot; file order preserves selection recency.
    entries.push_back(saved);
    return SaveSkinInventory(entries);
}

static void MigrateSkinInventory()
{
    LoadSkinInventory();
    if (g_inventory_exists || !g_inventory_writable || !g_catalog_ready)
        return;
    // Preserve the three selections from configurations saved before Inventory.
    const uint32_t previous[] = {g_cfg.skin_hero_item, g_cfg.skin_gun_item, g_cfg.skin_knife_item};
    for (uint32_t type = 1; type <= 3; ++type)
    {
        if (previous[type - 1])
            RememberSkin(type, previous[type - 1]);
    }
}

static void ApplyItem(int type, uint32_t item)
{
    MigrateSkinInventory();
    if (!RememberSkin(type, item))
        return;
    g_cfg.apply_type = type;
    g_cfg.apply_item = item;
    if (type == 1)
        g_cfg.skin_hero_item = item;
    else if (type == 2)
        g_cfg.skin_gun_item = item;
    else if (type == 3)
        g_cfg.skin_knife_item = item;
    g_cfg.apply_seq++;
    if (g_cfg.apply_seq == 0)
        g_cfg.apply_seq = 1;
    g_cfg_dirty = true;
    SaveCfg();
}

static bool Section(const char *title)
{
    ImGui::Dummy(ImVec2(0, 8));
    if (g_font_big)
        ImGui::PushFont(g_font_big, 14);
    ImGui::TextUnformatted(title);
    if (g_font_big)
        ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6));
    return true;
}

static bool BeginCard(const char *id, const ImVec2 &size)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.082f, .106f, .145f, 1));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(CiyEUi::Border));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 10.0f));
    bool r = ImGui::BeginChild(id, ImVec2(size.x, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return r;
}

static void EndCard()
{
    ImGui::EndChild();
}

static bool TabButton(const char *label, bool active, float width)
{
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(CiyEUi::Elevated));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(CiyEUi::Elevated));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(active ? CiyEUi::Text : CiyEUi::Muted));
    const bool pressed = ImGui::Button(label, ImVec2(width, 30));
    ImGui::PopStyleColor(4);
    if (active)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 32), ImVec2(p.x + width, p.y + 34), CiyEUi::Accent);
    return pressed;
}

static void BindRow(const char *title, int32_t vk, int slot)
{
    ImGui::TextUnformatted(title);
    ImGui::SameLine(std::max(0.f, ImGui::GetContentRegionAvail().x - 110.f));
    char buf[80];
    snprintf(buf, sizeof(buf), "%s##b%d", KeyName(vk), slot);
    if (ImGui::Button(buf, ImVec2(110.0f, 0.0f)))
        BeginBind(slot);
}

static ImVec4 ColF(uint32_t v)
{
    return ImVec4(((v >> 0) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f,
                  ((v >> 16) & 0xFF) / 255.0f, ((v >> 24) & 0xFF) / 255.0f);
}

static uint32_t PackC(const float *c)
{
    auto q = [](float x)
    { return (uint32_t)(std::min(1.0f, std::max(0.0f, x)) * 255.0f + 0.5f); };
    return q(c[0]) | (q(c[1]) << 8) | (q(c[2]) << 16) | (q(c[3]) << 24);
}

static bool ColorRow(const char *label, uint32_t &v)
{
    float c[4];
    ImVec4 f = ColF(v);
    c[0] = f.x;
    c[1] = f.y;
    c[2] = f.z;
    c[3] = f.w;
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(std::max(0.f, ImGui::GetContentRegionAvail().x - 28.f));
    const bool changed = ImGui::ColorEdit4("##color", c, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf);
    ImGui::PopID();
    if (changed)
    {
        v = PackC(c);
        g_cfg_dirty = true;
        return true;
    }

    return false;
}

static void DrawESP()
{
    if (!Has(F_ESP) || !g_state.in_match)
        return;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (ds.x <= 1.0f || ds.y <= 1.0f)
        return;
    float W = ds.x;
    float H = ds.y;
    if (Has(F_ESP_COUNT))
    {
        int enemies = 0, knocked = 0, bots = 0, mates = 0;
        for (const auto &ce : g_ents)
        {
            if (ce.distance > (float)g_cfg.esp_max_dist)
                continue;
            if (ce.is_team && !Has(F_ESP_TEAM))
                continue;
            if (ce.is_monster)
                bots++;
            else if (ce.is_team)
                mates++;
            else if (ce.is_knocked != 0)
                knocked++;
            else
                enemies++;
        }
        struct Chip
        {
            const char *label;
            int value;
            ImU32 color;
        };
        Chip chips[4] = {
            {"ENEMY", enemies, IM_COL32(240, 95, 95, 255)},
            {"KNOCKED", knocked, IM_COL32(255, 170, 45, 255)},
            {"BOT", bots, IM_COL32(255, 205, 95, 255)},
            {"TEAM", mates, IM_COL32(95, 170, 255, 255)},
        };
        float cx = 18.0f, cy = 18.0f;
        for (const auto &c : chips)
        {
            if (c.value == 0 && (&c - chips) != 0)
                continue; // keep ENEMY always visible
            char lv[16];
            snprintf(lv, sizeof(lv), "%d", c.value);
            ImVec2 lblSz = ImGui::CalcTextSize(c.label);
            ImVec2 valSz = ImGui::CalcTextSize(lv);
            float chipW = 14.0f + lblSz.x + 10.0f + valSz.x + 14.0f;
            float chipH = 26.0f;
            ImVec2 a(cx, cy), b(cx + chipW, cy + chipH);
            dl->AddRectFilled(a, b, IM_COL32(14, 16, 22, 225), 8.0f);
            dl->AddRect(a, b, IM_COL32(45, 52, 68, 220), 8.0f, 0, 1.0f);
            dl->AddCircleFilled(ImVec2(cx + 10.0f, cy + chipH * 0.5f), 3.5f, c.color);
            dl->AddText(ImVec2(cx + 20.0f, cy + (chipH - lblSz.y) * 0.5f),
                        IM_COL32(205, 210, 225, 235), c.label);
            dl->AddText(ImVec2(cx + 20.0f + lblSz.x + 10.0f, cy + (chipH - valSz.y) * 0.5f),
                        c.color, lv);
            cx += chipW + 8.0f;
        }
    }

    for (auto it = g_ents.rbegin(); it != g_ents.rend(); ++it)
    {
        const auto &e = *it;
        if (e.distance > (float)g_cfg.esp_max_dist)
            continue;
        if (e.is_team && !Has(F_ESP_TEAM))
            continue;
        auto ok = [](const float *s)
        {
            return std::isfinite(s[0]) && std::isfinite(s[1]) && !(s[0] == -1.f && s[1] == -1.f);
        };
        bool head_ok = ok(e.head_screen);
        bool feet_ok = ok(e.feet_screen);
        bool on_screen = (head_ok && e.head_screen[0] >= 0 && e.head_screen[0] <= 1 && e.head_screen[1] >= 0 && e.head_screen[1] <= 1) ||
                         (feet_ok && e.feet_screen[0] >= 0 && e.feet_screen[0] <= 1 && e.feet_screen[1] >= 0 && e.feet_screen[1] <= 1);
        if (head_ok && feet_ok)
        {
            on_screen = std::max(e.head_screen[0], e.feet_screen[0]) >= 0 && std::min(e.head_screen[0], e.feet_screen[0]) <= 1 &&
                        std::max(e.head_screen[1], e.feet_screen[1]) >= 0 && std::min(e.head_screen[1], e.feet_screen[1]) <= 1;
        }
        if (!on_screen && (g_cfg.esp_style & ESP_OFFSCREEN_ARROW))
        {
            float dx, dy;
            if (head_ok || feet_ok)
            {
                const float *p = head_ok ? e.head_screen : e.feet_screen;
                dx = (p[0] - .5f) * W;
                dy = (p[1] - .5f) * H;
            }
            else
            {
                float x = e.feet[0] - g_state.cam_pos[0], z = e.feet[2] - g_state.cam_pos[2];
                // Behind-camera targets use horizontal camera bearing: rear points down.
                dx = x * g_state.cam_forward[2] - z * g_state.cam_forward[0];
                dy = -(x * g_state.cam_forward[0] + z * g_state.cam_forward[2]);
            }
            esp::Point tip{}, dir{};
            if (esp::Arrow(W, H, dx, dy, tip, dir))
            {
                ImU32 color = e.is_team ? g_cfg.col_team : e.is_knocked ? IM_COL32(255, 160, 40, 245)
                                                                        : g_cfg.col_line;
                ImVec2 a(tip.x, tip.y), b(tip.x - dir.x * 16 - dir.y * 7, tip.y - dir.y * 16 + dir.x * 7),
                    c(tip.x - dir.x * 16 + dir.y * 7, tip.y - dir.y * 16 - dir.x * 7);
                auto *front = ImGui::GetForegroundDrawList();
                front->AddTriangleFilled(a, b, c, color);
                front->AddTriangle(a, b, c, IM_COL32(0, 0, 0, 220), 1.5f);
            }
        }
        if (!head_ok && !feet_ok)
            continue;
        float hx = e.head_screen[0] * W;
        float hy = e.head_screen[1] * H;
        float fx = e.feet_screen[0] * W;
        float fy = e.feet_screen[1] * H;
        bool is_knocked = (e.is_knocked != 0);
        float est_scale = is_knocked ? 600.0f : 1200.0f;
        float est = std::max(6.0f, std::min(H * 0.95f, est_scale / std::max(1.0f, e.distance)));
        if (!head_ok)
        {
            hx = fx;
            hy = fy - est;
        }
        if (!feet_ok)
        {
            fx = hx;
            fy = hy + est;
        }

        if ((hx < 0 && fx < 0) || (hx > W && fx > W))
            continue;
        if (fy < hy)
            std::swap(hy, fy);
        float h = fy - hy;
        // Dynamic minimum box height to guarantee visibility at 150m-200m+
        if (h < 6.0f)
        {
            float mid = (fy + hy) * 0.5f;
            hy = mid - 3.0f;
            fy = mid + 3.0f;
            h = 6.0f;
        }

        float cx = (hx + fx) * 0.5f;
        float w = std::max(6.0f, std::min(300.0f, h * (is_knocked ? 0.70f : 0.42f)));
        bool hidden = Has(F_ESP_VISIBLE) && !e.visible;
        ImU32 col = hidden ? g_cfg.col_box_hidden : g_cfg.col_box;
        ImU32 scol = hidden ? g_cfg.col_box_hidden : g_cfg.col_skel;
        if (is_knocked)
        {
            col = IM_COL32(255, 160, 40, 245);
            scol = col;
        }
        else if (e.is_team)
        {
            col = g_cfg.col_team;
            scol = g_cfg.col_team;
        }
        else if (e.is_monster)
        {
            col = g_cfg.col_monster;
            scol = g_cfg.col_monster;
        }

        float th = g_cfg.box_thickness;
        bool shadow = Has(F_ESP_SHADOW);
        ImVec2 tl(cx - w * 0.5f, hy);
        ImVec2 br(cx + w * 0.5f, fy);
        auto seg = [&](ImVec2 a, ImVec2 b, ImU32 c, float t)
        {
            if (shadow)
                dl->AddLine(a, b, IM_COL32(0, 0, 0, 170), t + 1.4f);
            dl->AddLine(a, b, c, t);
        };

        ImFont *esp_font = g_font_esp ? g_font_esp : ImGui::GetFont();
        float esp_font_sz = g_font_esp ? 18.0f : 16.0f;
        auto calc_sz = [&](const char *s) -> ImVec2
        {
            if (!s || !*s)
                return ImVec2(0.0f, 0.0f);
            return esp_font->CalcTextSizeA(esp_font_sz, FLT_MAX, 0.0f, s);
        };

        auto txt = [&](ImVec2 p, ImU32 c, const char *s)
        {
            if (!s || !*s)
                return;
            if (shadow)
            {
                const ImU32 out_col = IM_COL32(0, 0, 0, 240);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x - 1.0f, p.y), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x + 1.0f, p.y), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x, p.y - 1.0f), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x, p.y + 1.0f), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x - 1.0f, p.y - 1.0f), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x + 1.0f, p.y - 1.0f), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x - 1.0f, p.y + 1.0f), out_col, s);
                dl->AddText(esp_font, esp_font_sz, ImVec2(p.x + 1.0f, p.y + 1.0f), out_col, s);
            }
            dl->AddText(esp_font, esp_font_sz, p, c, s);
        };

        // Chip: dark pill behind one line of text, centered at cx. Returns advance height.
        // Sharp corners (no rounding) are cheap — rounding tessellates 4 arcs per rect
        // and 10 enemies × 3 chips each would cost ~120 extra verts per frame.
        auto chip = [&](float ccx, float cy_top, const char *s, ImU32 fg) -> float
        {
            if (!s || !*s)
                return 0.0f;
            ImVec2 sz = calc_sz(s);
            float pad_x = 6.0f, pad_y = 2.0f;
            ImVec2 a(ccx - sz.x * 0.5f - pad_x, cy_top - pad_y);
            ImVec2 b(ccx + sz.x * 0.5f + pad_x, cy_top + sz.y + pad_y);
            dl->AddRectFilled(a, b, IM_COL32(10, 12, 18, 180));
            dl->AddText(esp_font, esp_font_sz, ImVec2(ccx - sz.x * 0.5f, cy_top), fg, s);
            return sz.y + pad_y * 2.0f + 2.0f;
        };

        if (Has(F_ESP_LINE))
        {
            const unsigned mode = g_cfg.esp_style & ESP_LINE_ORIGIN_MASK;
            auto origin = esp::LineOrigin(W, H, mode);
            auto target = esp::LineTarget(cx, tl.y, br.y, mode);
            ImVec2 pa(origin.x, origin.y), pb(target.x, target.y);
            auto *front = ImGui::GetForegroundDrawList();
            front->AddLine(pa, pb, IM_COL32(0, 0, 0, 200), 3.0f);
            front->AddLine(pa, pb, g_cfg.col_line, 1.5f);
        }

        if (Has(F_ESP_BOX))
        {
            if (Has(F_ESP_FILLED))
            {
                // Subtle inner tint, bottom slightly stronger for grounding
                ImU32 fill_hi = (col & 0x00FFFFFF) | 0x14000000;
                ImU32 fill_lo = (col & 0x00FFFFFF) | 0x30000000;
                dl->AddRectFilledMultiColor(tl, br, fill_hi, fill_hi, fill_lo, fill_lo);
            }
            if (Has(F_ESP_OUTLINE))
                dl->AddRect(ImVec2(tl.x - 1.0f, tl.y - 1.0f), ImVec2(br.x + 1.0f, br.y + 1.0f), IM_COL32(0, 0, 0, 215), 0.0f, 0, th + 2.0f);
            if (Has(F_ESP_CORNER))
            {
                float cw = std::max(4.0f, std::min(w, h) * 0.24f);
                // Accent fill tint + thin accent-colored corners
                ImU32 hair = (col & 0x00FFFFFF) | 0x66000000;
                // Top-left
                seg(ImVec2(tl.x, tl.y), ImVec2(tl.x + cw, tl.y), col, th);
                seg(ImVec2(tl.x, tl.y), ImVec2(tl.x, tl.y + cw), col, th);
                dl->AddLine(ImVec2(tl.x + 2.0f, tl.y + 2.0f), ImVec2(tl.x + cw - 2.0f, tl.y + 2.0f), hair, 1.0f);
                // Top-right
                seg(ImVec2(br.x - cw, tl.y), ImVec2(br.x, tl.y), col, th);
                seg(ImVec2(br.x, tl.y), ImVec2(br.x, tl.y + cw), col, th);
                dl->AddLine(ImVec2(br.x - cw + 2.0f, tl.y + 2.0f), ImVec2(br.x - 2.0f, tl.y + 2.0f), hair, 1.0f);
                // Bottom-left
                seg(ImVec2(tl.x, br.y - cw), ImVec2(tl.x, br.y), col, th);
                seg(ImVec2(tl.x, br.y), ImVec2(tl.x + cw, br.y), col, th);
                dl->AddLine(ImVec2(tl.x + 2.0f, br.y - 2.0f), ImVec2(tl.x + cw - 2.0f, br.y - 2.0f), hair, 1.0f);
                // Bottom-right
                seg(ImVec2(br.x - cw, br.y), ImVec2(br.x, br.y), col, th);
                seg(ImVec2(br.x, br.y - cw), ImVec2(br.x, br.y), col, th);
                dl->AddLine(ImVec2(br.x - cw + 2.0f, br.y - 2.0f), ImVec2(br.x - 2.0f, br.y - 2.0f), hair, 1.0f);
            }
            else
            {
                dl->AddRect(tl, br, col, 1.5f, 0, th);
            }
        }

        if (Has(F_ESP_HEADDOT) && head_ok && !is_knocked)
        {
            // Crosshair-style: outer ring + tiny inner dot + 4 tick marks
            ImU32 dot = g_cfg.col_headdot;
            if (shadow)
                dl->AddCircle(ImVec2(hx, hy), 5.0f, IM_COL32(0, 0, 0, 180), 16, 1.8f);
            dl->AddCircle(ImVec2(hx, hy), 4.0f, dot, 16, 1.4f);
            dl->AddCircleFilled(ImVec2(hx, hy), 1.3f, dot);
            dl->AddLine(ImVec2(hx - 7.0f, hy), ImVec2(hx - 5.0f, hy), dot, 1.0f);
            dl->AddLine(ImVec2(hx + 5.0f, hy), ImVec2(hx + 7.0f, hy), dot, 1.0f);
            dl->AddLine(ImVec2(hx, hy - 7.0f), ImVec2(hx, hy - 5.0f), dot, 1.0f);
            dl->AddLine(ImVec2(hx, hy + 5.0f), ImVec2(hx, hy + 7.0f), dot, 1.0f);
        }

        if (Has(F_ESP_SKELETON) && !is_knocked)
        {
            bool has_bones = false;
            for (int bi = 0; bi < 16; ++bi)
            {
                if (e.bones[bi][0] >= 0.0f && e.bones[bi][1] >= 0.0f)
                {
                    has_bones = true;
                    break;
                }
            }
            if (has_bones)
            {
                static const int PAIRS[15][2] = {
                    {0, 1}, {1, 2}, {2, 3}, {1, 4}, {4, 5}, {5, 6}, {1, 7}, {7, 8}, {8, 9}, {3, 10}, {10, 11}, {11, 12}, {3, 13}, {13, 14}, {14, 15}};
                for (int p = 0; p < 15; ++p)
                {
                    const float *b1 = e.bones[PAIRS[p][0]];
                    const float *b2 = e.bones[PAIRS[p][1]];
                    if (b1[0] >= 0.0f && b1[1] >= 0.0f && b2[0] >= 0.0f && b2[1] >= 0.0f)
                    {
                        seg(ImVec2(b1[0] * W, b1[1] * H),
                            ImVec2(b2[0] * W, b2[1] * H),
                            scol, 1.8f);
                    }
                }
                // Joint dots make the skeleton read as anatomy, not just lines.
                // 6-segment circles instead of 8 → 2 fewer tris per joint × 16 joints.
                ImU32 joint = (scol & 0x00FFFFFF) | 0xFF000000;
                for (int bi = 0; bi < 16; ++bi)
                {
                    const float *b = e.bones[bi];
                    if (b[0] < 0.0f || b[1] < 0.0f)
                        continue;
                    ImVec2 jp(b[0] * W, b[1] * H);
                    dl->AddCircleFilled(jp, 1.6f, joint, 6);
                }
            }
            else if (h >= 14.0f)
            {
                float sy = hy + h * 0.28f;
                float sx = w * 0.35f;
                seg(ImVec2(hx, hy), ImVec2(hx, sy), scol, 1.3f);
                seg(ImVec2(hx - sx, sy), ImVec2(hx + sx, sy), scol, 1.3f);
                seg(ImVec2(hx, sy), ImVec2(fx, fy), scol, 1.3f);
            }
        }

        float y = hy - (esp_font_sz + 6.0f);
        if (is_knocked)
        {
            const char *ks = "[KNOCKED]";
            ImVec2 ksz = calc_sz(ks);
            txt(ImVec2(cx - ksz.x * 0.5f, y), IM_COL32(255, 175, 45, 255), ks);
            y -= ksz.y + 2.0f;
        }
        if (Has(F_ESP_NAME) && e.name[0])
        {
            const char *dname = e.is_monster ? "BOT" : e.name;
            ImVec2 nsz = calc_sz(dname);
            txt(ImVec2(cx - nsz.x * 0.5f, y), hidden ? g_cfg.col_box_hidden : g_cfg.col_name, dname);
            y -= nsz.y + 2.0f;
        }
        if (Has(F_ESP_GUN) && e.gun[0])
        {
            y -= chip(cx, y, e.gun, hidden ? g_cfg.col_box_hidden : g_cfg.col_gun);
        }
        if (Has(F_ESP_DISTANCE))
        {
            char dbuf[24];
            snprintf(dbuf, sizeof(dbuf), "%.0f m", e.distance);
            ImVec2 dsz = calc_sz(dbuf);
            txt(ImVec2(cx - dsz.x * 0.5f, fy + 6.0f), hidden ? g_cfg.col_box_hidden : g_cfg.col_dist, dbuf);
        }

        bool has_hp = Has(F_ESP_HEALTH) && e.max_hp > 0.0f;
        bool has_armor = Has(F_ESP_ARMOR) && e.max_armor > 0.0f && e.armor > 0.0f;
        // Bars live in their own stacked slot on the left of the box.
        const float bar_w = 4.0f;
        const float bar_gap = 2.0f;
        float slot_count = (has_hp ? 1.0f : 0.0f) + (has_armor ? 1.0f : 0.0f);
        float slot_right = tl.x - 4.0f;
        float first_x = slot_right - (slot_count * bar_w + (slot_count > 0 ? (slot_count - 1.0f) * bar_gap : 0.0f));
        auto draw_bar = [&](float bx, float ratio, ImU32 fg, bool is_armor)
        {
            if (ratio < 0.0f)
                ratio = 0.0f;
            if (ratio > 1.0f)
                ratio = 1.0f;
            // Outlined track
            dl->AddRectFilled(ImVec2(bx - 1.0f, hy - 1.0f), ImVec2(bx + bar_w + 1.0f, fy + 1.0f),
                              IM_COL32(0, 0, 0, 220), 2.0f);
            dl->AddRectFilled(ImVec2(bx, hy), ImVec2(bx + bar_w, fy), IM_COL32(28, 32, 42, 255), 1.5f);
            float top = fy - h * ratio;
            if (Has(F_ESP_GRADIENT) && !is_knocked)
            {
                ImU32 low = (fg & 0x00FFFFFF) | 0x90000000;
                dl->AddRectFilledMultiColor(ImVec2(bx, top), ImVec2(bx + bar_w, fy), fg, fg, low, low);
            }
            else
            {
                dl->AddRectFilled(ImVec2(bx, top), ImVec2(bx + bar_w, fy), fg, 1.5f);
            }
            // Numeric readout for HP when the box is tall enough and HP is low (<=60%).
            // Sharp chip + skip readout entirely for distant/tiny targets.
            if (!is_armor && !is_knocked && h >= 36.0f && ratio <= 0.60f)
            {
                char hbuf[16];
                int cur = (int)std::round(e.hp);
                snprintf(hbuf, sizeof(hbuf), "%d", cur);
                ImVec2 sz = ImGui::CalcTextSize(hbuf);
                float ty = std::max(hy, std::min(fy - sz.y, top - sz.y * 0.5f));
                float tx = bx - sz.x - 4.0f;
                dl->AddRectFilled(ImVec2(tx - 3.0f, ty - 1.0f),
                                  ImVec2(tx + sz.x + 3.0f, ty + sz.y + 1.0f),
                                  IM_COL32(10, 12, 18, 200));
                dl->AddText(ImVec2(tx, ty), fg, hbuf);
            }
        };

        if (has_hp)
        {
            float ratio = e.hp / e.max_hp;
            ImU32 hp_color;
            if (is_knocked) {
                hp_color = IM_COL32(255, 140, 0, 245);
            } else {
                float t = ratio < 0.0f ? 0.0f : (ratio > 1.0f ? 1.0f : ratio);
                uint8_t cr, cg;
                if (t > 0.5f) { cr = (uint8_t)(255.0f * (1.0f - (t - 0.5f) * 2.0f)); cg = 255; }
                else           { cr = 255; cg = (uint8_t)(255.0f * t * 2.0f); }
                hp_color = IM_COL32(cr, cg, 30, 245);
            }
            draw_bar(first_x, ratio, hp_color, false);
        }
        if (has_armor)
        {
            float ratio = e.armor / e.max_armor;
            ImU32 arm_color = is_knocked ? IM_COL32(120, 140, 180, 240) : g_cfg.col_armor;
            float bx = has_hp ? (first_x + bar_w + bar_gap) : first_x;
            draw_bar(bx, ratio, arm_color, true);
        }
    }
}

static void DrawFOV()
{
    if (!g_state.in_match)
        return;
    bool draw_aim = Has(F_AIM_FOV_CIRCLE) && Has(F_AIM);
    if (!draw_aim)
        return;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (ds.x <= 1.0f || ds.y <= 1.0f)
        return;
    float W2 = ds.x * 0.5f;
    float H2 = ds.y * 0.5f;
    const float game_fov = g_state.fov > 1.f ? g_state.fov : 40.f;
    const float tan_half = std::max(.01f, std::tan(game_fov * .5f * 3.14159265f / 180.f));
    const float r_aim = std::max(6.f, std::tan(std::max(1.f, g_cfg.aim_fov) * .5f * 3.14159265f / 180.f) / tan_half * H2);
    if (r_aim < ds.y * 1.5f)
        dl->AddCircle(ImVec2(W2, H2), r_aim, g_cfg.col_fov, 64, 1.5f);
    dl->AddCircleFilled(ImVec2(W2, H2), 2.5f, IM_COL32(255, 255, 255, 220), 8);
}

static void DrawRadar()
{
    if (!Has(F_ESP) || !(g_cfg.reserved & OPT_ESP_RADAR) ||
        !g_state.in_match || !g_state.local_valid)
        return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x < 260.f || display.y < 260.f)
        return;
    constexpr float radius = 92.f, range = 100.f;
    const ImVec2 center(display.x - radius - 24.f, radius + 46.f);
    auto *dl = ImGui::GetBackgroundDrawList();
    dl->AddCircleFilled(center, radius + 10.f, IM_COL32(13, 18, 26, 220), 64);
    dl->AddCircle(center, radius, IM_COL32(90, 170, 210, 160), 64, 1.5f);
    dl->AddCircle(center, radius * .5f, IM_COL32(95, 125, 150, 65), 48);
    dl->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x + radius, center.y), IM_COL32(95, 125, 150, 65));
    dl->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y + radius), IM_COL32(95, 125, 150, 65));
    dl->AddText(ImVec2(center.x - radius, center.y - radius - 29.f), IM_COL32(210, 225, 240, 240), "RADAR / 100 m");
    for (const auto &e : g_ents)
    {
        if (!e.alive || !std::isfinite(e.distance) || e.distance > g_cfg.esp_max_dist ||
            (e.is_team && !Has(F_ESP_TEAM)))
            continue;
        float x, y;
        if (!radar::Project(e.feet[0] - g_state.local_pos[0], e.feet[2] - g_state.local_pos[2],
                            g_state.cam_forward[0], g_state.cam_forward[2], range, x, y))
            continue;
        const ImVec2 point(center.x + x * (radius - 5.f), center.y + y * (radius - 5.f));
        const ImU32 color = e.is_team ? g_cfg.col_team : e.is_knocked ? IM_COL32(255, 175, 55, 255)
                                                                      : IM_COL32(255, 90, 100, 255);
        dl->AddCircleFilled(point, 4.f, color, 12);
        dl->AddCircle(point, 4.f, IM_COL32(0, 0, 0, 200), 12);
    }
    dl->AddTriangleFilled(ImVec2(center.x, center.y - 7.f), ImVec2(center.x - 5.f, center.y + 5.f),
                          ImVec2(center.x + 5.f, center.y + 5.f), IM_COL32(225, 245, 255, 255));
}

static void DrawESPTab()
{
    if (!ImGui::BeginTable("visuals_columns", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX))
        return;
    ImGui::TableNextColumn();
    BeginCard("visuals_elements", ImVec2(0, 0));
    Section("Player overlay");
    FlagCheck("Enable ESP", F_ESP);
    bool radar_on = (g_cfg.reserved & OPT_ESP_RADAR) != 0;
    if (CiyEUi::Toggle("2D radar (100 m)", &radar_on, ImGui::GetContentRegionAvail().x))
    {
        g_cfg.reserved = radar_on ? g_cfg.reserved | OPT_ESP_RADAR : g_cfg.reserved & ~OPT_ESP_RADAR;
        g_cfg_dirty = true;
    }
    ImGui::Dummy(ImVec2(0, 8));
    FlagCheck("Bounding box", F_ESP_BOX);
    FlagCheck("Skeleton", F_ESP_SKELETON);
    FlagCheck("Snapline", F_ESP_LINE);
    int line_origin = int(g_cfg.esp_style & ESP_LINE_ORIGIN_MASK);
    if (line_origin > 2)
        line_origin = 0;
    ImGui::TextUnformatted("Line origin");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##line_origin", &line_origin, "Bottom\0Top\0Mid\0"))
    {
        g_cfg.esp_style = (g_cfg.esp_style & ~ESP_LINE_ORIGIN_MASK) | uint32_t(line_origin);
        g_cfg_dirty = true;
    }
    bool arrows = (g_cfg.esp_style & ESP_OFFSCREEN_ARROW) != 0;
    if (CiyEUi::Toggle("Offscreen arrows", &arrows, ImGui::GetContentRegionAvail().x))
    {
        g_cfg.esp_style = arrows ? g_cfg.esp_style | ESP_OFFSCREEN_ARROW : g_cfg.esp_style & ~ESP_OFFSCREEN_ARROW;
        g_cfg_dirty = true;
    }
    FlagCheck("Player name", F_ESP_NAME);
    FlagCheck("Weapon name", F_ESP_GUN);
    FlagCheck("Distance", F_ESP_DISTANCE);
    FlagCheck("Health bar", F_ESP_HEALTH);
    FlagCheck("Armor bar", F_ESP_ARMOR);
    FlagCheck("Head marker", F_ESP_HEADDOT);
    FlagCheck("Enemy counter", F_ESP_COUNT);
    EndCard();
    ImGui::TableNextColumn();
    BeginCard("visuals_filters", ImVec2(0, 0));
    Section("Target filters");
    FlagCheck("Show teammates", F_ESP_TEAM);
    FlagCheck("Visibility check", F_ESP_VISIBLE);
    SliderI32("Maximum distance", g_cfg.esp_max_dist, 50, 2000);
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("visuals_style", ImVec2(0, 0));
    Section("Overlay style");
    FlagCheck("Corner boxes", F_ESP_CORNER);
    FlagCheck("Box outline", F_ESP_OUTLINE);
    FlagCheck("Box fill", F_ESP_FILLED);
    FlagCheck("Health gradient", F_ESP_GRADIENT);
    FlagCheck("Text shadow", F_ESP_SHADOW);
    SliderF32("Line thickness", g_cfg.box_thickness, 0.5f, 5.f, "%.1f px");
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("visuals_colors", ImVec2(0, 0));
    if (ImGui::CollapsingHeader("Overlay colors"))
    {
        ColorRow("Box visible", g_cfg.col_box);
        ColorRow("Box hidden", g_cfg.col_box_hidden);
        ColorRow("Skeleton", g_cfg.col_skel);
        ColorRow("Snapline", g_cfg.col_line);
        ColorRow("Player name", g_cfg.col_name);
        ColorRow("Weapon name", g_cfg.col_gun);
        ColorRow("Distance", g_cfg.col_dist);
        ColorRow("Health", g_cfg.col_health);
        ColorRow("Armor", g_cfg.col_armor);
        ColorRow("Head marker", g_cfg.col_headdot);
        ColorRow("Teammates", g_cfg.col_team);
        ColorRow("Bots", g_cfg.col_monster);
        ColorRow("Counter", g_cfg.col_count);
        if (ImGui::Button("Reset colors", ImVec2(150, 26)))
        {
            g_cfg.col_box = IM_COL32(96, 235, 155, 240);
            g_cfg.col_box_hidden = IM_COL32(240, 90, 90, 235);
            g_cfg.col_team = IM_COL32(90, 170, 255, 220);
            g_cfg.col_monster = IM_COL32(255, 200, 80, 235);
            g_cfg.col_skel = IM_COL32(96, 235, 155, 235);
            g_cfg.col_line = IM_COL32(89, 113, 162, 190);
            g_cfg.col_name = IM_COL32(236, 237, 241, 255);
            g_cfg.col_gun = IM_COL32(214, 216, 222, 235);
            g_cfg.col_dist = IM_COL32(200, 205, 215, 240);
            g_cfg.col_health = IM_COL32(96, 235, 155, 240);
            g_cfg.col_armor = IM_COL32(80, 180, 255, 240);
            g_cfg.col_headdot = IM_COL32(255, 255, 255, 235);
            g_cfg.col_count = IM_COL32(96, 235, 155, 255);
            g_cfg_dirty = true;
        }
    }
    EndCard();
    ImGui::EndTable();
}

static void DrawAimTab()
{
    if (!ImGui::BeginTable("aim_columns", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX))
        return;
    ImGui::TableNextColumn();
    BeginCard("aim_targeting", ImVec2(0, 0));
    Section("Targeting");
    FlagCheck("Enable aim", F_AIM);
    int aim_mode = (g_cfg.reserved & OPT_AIM_SILENT) ? 1 : 0;
    ImGui::TextUnformatted("Aim mode");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##aim_mode", &aim_mode, "Aimbot\0Silent Aim\0"))
    {
        g_cfg.reserved = aim_mode ? g_cfg.reserved | OPT_AIM_SILENT : g_cfg.reserved & ~OPT_AIM_SILENT;
        g_cfg_dirty = true;
    }
    ImGui::Dummy(ImVec2(0, 8));
    SliderF32("Field of view", g_cfg.aim_fov, 1.f, 180.f, "%.1f deg");
    SliderF32("Maximum distance", g_cfg.aim_max_dist, 10.f, 2000.f, "%.0f m");
    const char *bone_names[] = {"Head", "Neck", "Body"};
    const uint32_t bone_flags[] = {OPT_AIM_HEAD, OPT_AIM_NECK, OPT_AIM_BODY};
    uint32_t bone_mask = g_cfg.reserved & OPT_AIM_BONE_MASK;
    if (!bone_mask)
        bone_mask = OPT_AIM_HEAD;
    std::string selected;
    for (int i = 0; i < 3; ++i)
        if (bone_mask & bone_flags[i])
        {
            if (!selected.empty())
                selected += " + ";
            selected += bone_names[i];
        }
    ImGui::TextUnformatted("Aim points");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##aim_points", selected.c_str()))
    {
        for (int i = 0; i < 3; ++i)
        {
            const bool on = (bone_mask & bone_flags[i]) != 0;
            if (ImGui::Selectable(bone_names[i], on, ImGuiSelectableFlags_NoAutoClosePopups))
            {
                const uint32_t next = bone_mask ^ bone_flags[i];
                if (next)
                {
                    bone_mask = next;
                    g_cfg.reserved = (g_cfg.reserved & ~OPT_AIM_BONE_MASK) | OPT_AIM_BONES_SET | next;
                    g_cfg.flags &= ~F_AIM_MULTIPOINT;
                    g_cfg_dirty = true;
                }
            }
        }
        ImGui::EndCombo();
    }
    ImGui::Dummy(ImVec2(0, 8));
    FlagCheck("Visible targets only", F_AIM_VISIBLE);
    FlagCheck("Allow teammates", F_AIM_TEAM);
    bool skip = (g_cfg.reserved & OPT_AIM_IGNORE_KNOCKED) != 0;
    if (CiyEUi::Toggle("Ignore knocked targets", &skip, ImGui::GetContentRegionAvail().x))
    {
        if (skip)
            g_cfg.reserved |= OPT_AIM_IGNORE_KNOCKED;
        else
            g_cfg.reserved &= ~OPT_AIM_IGNORE_KNOCKED;
        g_cfg_dirty = true;
    }
    FlagCheck("Show FOV circle", F_AIM_FOV_CIRCLE);
    ColorRow("FOV color", g_cfg.col_fov);
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("aim_activation", ImVec2(0, 0));
    Section("Activation");
    BindRow("Aim key", g_cfg.aim_key, 1);
    bool toggle = OptAimToggle();
    if (CiyEUi::Toggle("Toggle activation", &toggle, ImGui::GetContentRegionAvail().x))
        SetOptAimToggle(toggle);
    if (g_bind_slot == 1)
        ImGui::TextDisabled("Press a key to assign...");
    EndCard();
    ImGui::TableNextColumn();
    BeginCard("aim_tracking", ImVec2(0, 0));
    const bool silent = (g_cfg.reserved & OPT_AIM_SILENT) != 0;
    Section(silent ? "Shot targeting" : "Tracking & motion");
    if (silent)
        ImGui::TextWrapped("Shot direction only. Camera stays unchanged.");
    else
    {
        SliderF32("Tracking smooth", g_cfg.aim_smooth, 0.01f, 1.f, "%.2f");
        FlagCheck("Humanize path", F_AIM_HUMANIZE);
        ImGui::BeginDisabled(!Has(F_AIM_HUMANIZE));
        SliderF32("Human smoothing", g_cfg.human_smooth, 0.01f, 1.f, "%.2f");
        ImGui::EndDisabled();
    }
    FlagCheck("Movement prediction", F_AIM_PREDICT);
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("aim_recoil", ImVec2(0, 0));
    Section("NO RECOIL");
    FlagCheck("Enable", F_RECOIL);
    Section("RCS");
    {
        bool rcs = g_cfg.humanize > 0.0f;
        if (CiyEUi::Toggle("Enable##rcs", &rcs, ImGui::GetContentRegionAvail().x))
        {
            g_cfg.humanize = rcs ? 1.0f : 0.0f;
            g_cfg_dirty = true;
        }
    }
    EndCard();
    ImGui::EndTable();
}

static void DrawGunPane(const char *table_id, const std::vector<uint32_t> &ids, int &sel, int apply_type)
{
    if (ids.empty())
    {
        ImGui::TextDisabled("No skins");
        return;
    }
    sel = std::clamp(sel, 0, (int)ids.size() - 1);
    if (!ImGui::BeginTable(table_id, 2, ImGuiTableFlags_SizingStretchProp))
        return;
    ImGui::TableSetupColumn("categories", ImGuiTableColumnFlags_WidthFixed, 175);
    ImGui::TableSetupColumn("skins", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableNextColumn();
    ImGui::BeginChild("categories", ImVec2(0, 0), ImGuiChildFlags_None);
    for (size_t i = 0; i < ids.size(); ++i)
    {
        auto found = g_gun_label.find(ids[i]);
        std::string label = found != g_gun_label.end() ? found->second : "Weapon";
        if (apply_type == 3)
        {
            switch (ids[i] / 100)
            {
            case 201:
                label = "Dagger & blades";
                break;
            case 202:
                label = "Axe & claymore";
                break;
            case 203:
                label = "Katana";
                break;
            case 206:
                label = "Bat & club";
                break;
            case 207:
                label = "Butterfly knife";
                break;
            case 210:
                label = "Artifacts";
                break;
            }
        }
        else
        {
            const auto split = label.find(" - ");
            if (split != std::string::npos)
                label.resize(split);
        }
        ImGui::PushID((int)i);
        if (ImGui::Selectable(label.c_str(), sel == (int)i, 0, ImVec2(0, 32)))
            sel = (int)i;
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::TableNextColumn();
    ImGui::BeginChild("skin_list", ImVec2(0, 0), ImGuiChildFlags_None);
    const bool artifact = apply_type == 3 && ids[(size_t)sel] / 100 == 210;
    auto found = g_gun_skins.find(ids[(size_t)sel]);
    std::vector<int> filtered_indices;
    if (found != g_gun_skins.end())
    {
        filtered_indices.reserve(found->second.size());
        for (int index : found->second)
        {
            const auto &entry = g_guns[(size_t)index];
            const std::string name = NameOf(entry);
            if (ContainsNoCase(name, g_search))
            {
                filtered_indices.push_back(index);
            }
        }
    }
    if (!filtered_indices.empty())
    {
        ImGuiListClipper clipper;
        clipper.Begin((int)filtered_indices.size());
        while (clipper.Step())
        {
            for (int k = clipper.DisplayStart; k < clipper.DisplayEnd; ++k)
            {
                int index = filtered_indices[k];
                const auto &entry = g_guns[(size_t)index];
                const std::string name = NameOf(entry);
                ImGui::PushID(index);
                const float row_y = ImGui::GetCursorPosY(), width = ImGui::GetContentRegionAvail().x;
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(80.f, width - 84));
                ImGui::BeginGroup();
                const bool equipped = std::any_of(g_skin_inventory.begin(), g_skin_inventory.end(), [&](const CatEntry &saved)
                                                  { return saved.a == static_cast<uint32_t>(apply_type) && saved.c == entry.a; });
                ImGui::BeginDisabled(artifact);
                if (ImGui::Selectable(name.c_str(), equipped, 0, ImVec2(std::max(80.f, width - 84), 0)))
                    ApplyItem(apply_type, entry.a);
                ImGui::EndDisabled();
                ImGui::EndGroup();
                ImGui::PopTextWrapPos();
                const float text_end = ImGui::GetCursorPosY();
                ImGui::SetCursorPos(ImVec2(std::max(0.f, width - 70), row_y + 4));
                ImGui::BeginDisabled(artifact);
                if (ImGui::Button("Apply", ImVec2(66, 30)))
                    ApplyItem(apply_type, entry.a);
                ImGui::EndDisabled();
                ImGui::SetCursorPosY(std::max(row_y + 56, text_end + 8));
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        clipper.End();
    }
    else
    {
        ImGui::TextDisabled("No results");
    }
    ImGui::EndChild();
    ImGui::EndTable();
}

static uint32_t g_skin_hero_cfg = 0;

static uint32_t g_skin_knife_cfg = 0;

static uint32_t g_skin_weapon_cfg = 0;

static int FindIdIndex(const std::vector<uint32_t> &ids, uint32_t item)
{
    if (!item)
        return -1;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (ids[i] == item)
            return (int)i;
    }

    return -1;
}

static int FindHeroSkinSel(uint32_t item)
{
    if (!item)
        return -1;
    for (size_t i = 0; i < g_heroes.size(); ++i)
    {
        if (g_heroes[i].c == item)
        {
            int idx = FindIdIndex(g_hero_ids, g_heroes[i].a);
            if (idx >= 0)
                return idx;
        }
    }

    return -1;
}

static int FindGunSkinSel(const std::vector<uint32_t> &gunIds, uint32_t item)
{
    if (!item)
        return -1;
    for (size_t gi = 0; gi < gunIds.size(); ++gi)
    {
        auto it = g_gun_skins.find(gunIds[gi]);
        if (it == g_gun_skins.end())
            continue;
        for (int idx : it->second)
        {
            if (g_guns[(size_t)idx].a == item)
                return (int)gi;
        }
    }

    return -1;
}

static void SyncSkinSelections()
{
    if (g_cfg.skin_hero_item && g_cfg.skin_hero_item != g_skin_hero_cfg)
    {
        int i = FindHeroSkinSel(g_cfg.skin_hero_item);
        if (i >= 0)
            g_hero_sel = i;
        g_skin_hero_cfg = g_cfg.skin_hero_item;
    }

    if (g_cfg.skin_knife_item && g_cfg.skin_knife_item != g_skin_knife_cfg)
    {
        int i = FindGunSkinSel(g_knife_ids, g_cfg.skin_knife_item);
        if (i >= 0)
            g_knife_sel = i;
        g_skin_knife_cfg = g_cfg.skin_knife_item;
    }

    if (g_cfg.skin_gun_item && g_cfg.skin_gun_item != g_skin_weapon_cfg)
    {
        int i = FindGunSkinSel(g_weapon_ids, g_cfg.skin_gun_item);
        if (i >= 0)
            g_weapon_sel = i;
        g_skin_weapon_cfg = g_cfg.skin_gun_item;
    }
}

static void DrawSkinInventory()
{
    if (g_skin_inventory.empty())
    {
        ImGui::TextDisabled("Empty");
        return;
    }
    int remove_index = -1;
    size_t visible = 0;
    const float height = std::max(120.f, ImGui::GetContentRegionAvail().y);
    if (ImGui::BeginTable("inventorylist", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH, ImVec2(0, height)))
    {
        ImGui::TableSetupColumn("Skin", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 74);
        for (size_t i = 0; i < g_skin_inventory.size(); ++i)
        {
            const CatEntry entry = g_skin_inventory[i];
            const std::string name = NameOf(entry);
            if (!ContainsNoCase(name, g_search))
                continue;
            ++visible;
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow(ImGuiTableRowFlags_None, 60);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", name.c_str());
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(!g_inventory_writable);
            if (ImGui::Button("Remove", ImVec2(68, 28)))
                remove_index = static_cast<int>(i);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        if (!visible)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("No results");
        }
        ImGui::EndTable();
    }
    // Defer mutations until no table row references the saved vector.
    if (remove_index >= 0)
    {
        const CatEntry removed = g_skin_inventory[static_cast<size_t>(remove_index)];
        auto entries = g_skin_inventory;
        entries.erase(entries.begin() + remove_index);
        if (SaveSkinInventory(entries))
        {
            uint32_t *last = removed.a == 1 ? &g_cfg.skin_hero_item : removed.a == 2 ? &g_cfg.skin_gun_item
                                                                                     : &g_cfg.skin_knife_item;
            if (*last == removed.c)
            {
                *last = 0;
                g_cfg_dirty = true;
                SaveCfg();
            }
        }
    }
}

static void DrawSkinTab()
{
    LoadSkinInventory();
    MigrateSkinInventory();
    if (!g_catalog_ready)
    {
        ImGui::TextDisabled("Catalog not loaded.");
        if (ImGui::Button("Load catalog"))
            LoadCatalog();
    }

    if (g_catalog_ready)
        SyncSkinSelections();
    uint32_t cur = g_state.local_hero_id;
    bool cur_known = cur != 0 && g_hero_skins.find(cur) != g_hero_skins.end();
    ImGui::SetNextItemWidth(std::max(180.f, ImGui::GetContentRegionAvail().x - 132.f));
    ImGui::InputTextWithHint("##search", "Search skin name", g_search, sizeof(g_search));
    ImGui::SameLine();
    if (ImGui::Button("Reload catalog", ImVec2(122, 0)))
        LoadCatalog();
    bool only = Has(F_SKIN_CURRENT);
    if (CiyEUi::Toggle("Current hero only", &only))
        SetF(F_SKIN_CURRENT, only);
    ImGui::SameLine();
    bool auto_apply = g_cfg.auto_skin != 0;
    if (CiyEUi::Toggle("Auto apply saved skins", &auto_apply))
    {
        g_cfg.auto_skin = auto_apply ? 1u : 0u;
        g_cfg_dirty = true;
        SaveCfg();
    }
    if (!g_inventory_error.empty())
    {
        ImGui::TextWrapped("%s", g_inventory_error.c_str());
        if (ImGui::Button("Retry Inventory load"))
            LoadSkinInventory(true);
    }
    ImGui::Spacing();
    std::vector<uint32_t> ids;
    ids.reserve(g_hero_ids.size());
    for (uint32_t id : g_hero_ids)
    {
        if (only && cur_known && id != cur)
            continue;
        ids.push_back(id);
    }

    if (only && cur_known && ids.empty())
        ids.push_back(cur);
    if (ids.empty())
        ids = g_hero_ids;
    if (g_hero_sel < 0)
        g_hero_sel = 0;
    if (!ids.empty() && (size_t)g_hero_sel >= ids.size())
        g_hero_sel = 0;
    if (only && cur_known)
    {
        for (size_t i = 0; i < ids.size(); ++i)
        {
            if (ids[i] == cur)
            {
                g_hero_sel = (int)i;
                break;
            }
        }
    }

    static int skin_page = 0;
    const char *skin_tabs[] = {"Characters", "Knives", "Guns", "Inventory"};
    const float tab_width = (ImGui::GetContentRegionAvail().x - 24.f) / 4.f;
    for (int i = 0; i < 4; ++i)
    {
        if (i)
            ImGui::SameLine(0, 8);
        if (TabButton(skin_tabs[i], skin_page == i, tab_width))
            skin_page = i;
    }
    ImGui::Dummy(ImVec2(0, 12));
    {
        if (skin_page == 0)
        {
            if (only && !cur_known)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f),
                                   "Hero unavailable");
            }

            if (ImGui::BeginTable("herotbl", 2, ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("heroes", ImGuiTableColumnFlags_WidthFixed, 175.0f);
                ImGui::TableSetupColumn("skins", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.075f, .075f, .085f, 1.f));
                ImGui::BeginChild("herolist", ImVec2(0, 0), ImGuiChildFlags_None);
                ImGui::PopStyleColor();
                std::vector<int> filtered_heroes;
                filtered_heroes.reserve(ids.size());
                for (size_t i = 0; i < ids.size(); ++i)
                {
                    uint32_t id = ids[i];
                    auto it = g_hero_skins.find(id);
                    const CatEntry *first = nullptr;
                    if (it != g_hero_skins.end() && !it->second.empty())
                        first = &g_heroes[(size_t)it->second[0]];
                    std::string label = HeroLabel(id, first);
                    if (ContainsNoCase(label, g_search))
                    {
                        filtered_heroes.push_back((int)i);
                    }
                }

                ImGuiListClipper h_clipper;
                h_clipper.Begin((int)filtered_heroes.size());
                while (h_clipper.Step())
                {
                    for (int k = h_clipper.DisplayStart; k < h_clipper.DisplayEnd; ++k)
                    {
                        int i = filtered_heroes[k];
                        uint32_t id = ids[(size_t)i];
                        auto it = g_hero_skins.find(id);
                        const CatEntry *first = nullptr;
                        if (it != g_hero_skins.end() && !it->second.empty())
                            first = &g_heroes[(size_t)it->second[0]];
                        std::string label = HeroLabel(id, first);
                        char full[160];
                        snprintf(full, sizeof(full), "%s##h%u", label.c_str(), id);
                        ImGui::PushID(i);
                        if (ImGui::Selectable(full, i == g_hero_sel, 0, ImVec2(0, 22)))
                            g_hero_sel = i;
                        ImGui::PopID();
                    }
                }

                h_clipper.End();
                ImGui::EndChild();
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.075f, .075f, .085f, 1.f));
                ImGui::BeginChild("heroskins", ImVec2(0, 0), ImGuiChildFlags_None);
                ImGui::PopStyleColor();
                uint32_t sel_id = 0;
                if (g_hero_sel >= 0 && (size_t)g_hero_sel < ids.size())
                    sel_id = ids[(size_t)g_hero_sel];
                std::vector<int> filtered_hskins;
                if (sel_id)
                {
                    auto itmap = g_hero_skins.find(sel_id);
                    if (itmap != g_hero_skins.end())
                    {
                        for (int idx : itmap->second)
                        {
                            const auto &e = g_heroes[(size_t)idx];
                            std::string name = NameOf(e);
                            if (name.empty())
                                name = "Default skin";
                            if (ContainsNoCase(name, g_search))
                            {
                                filtered_hskins.push_back(idx);
                            }
                        }
                    }
                }

                if (!filtered_hskins.empty())
                {
                    ImGuiListClipper hs_clipper;
                    hs_clipper.Begin((int)filtered_hskins.size());
                    while (hs_clipper.Step())
                    {
                        for (int k = hs_clipper.DisplayStart; k < hs_clipper.DisplayEnd; ++k)
                        {
                            int idx = filtered_hskins[k];
                            const auto &e = g_heroes[(size_t)idx];
                            std::string name = NameOf(e);
                            if (name.empty())
                                name = "Default skin";
                            ImGui::PushID(idx);
                            const bool equipped = std::any_of(g_skin_inventory.begin(), g_skin_inventory.end(), [&](const CatEntry &saved)
                                                              { return saved.a == 1 && saved.c == e.c; });
                            const float skin_width = std::max(80.f, ImGui::GetContentRegionAvail().x - 70.f);
                            if (ImGui::Selectable(name.c_str(), equipped, 0, ImVec2(skin_width, 0)))
                                ApplyItem(1, e.c);
                            ImGui::SameLine(ImGui::GetContentRegionAvail().x - 62.0f);
                            if (ImGui::Button("Apply", ImVec2(58, 0)))
                                ApplyItem(1, e.c);
                            ImGui::PopID();
                        }
                    }

                    hs_clipper.End();
                }
                else if (sel_id)
                {
                    ImGui::TextDisabled("No results");
                }

                uint32_t restore_model = 0;
                auto itdef = g_hero_skins.find(sel_id);
                if (itdef != g_hero_skins.end())
                {
                    for (int idx : itdef->second)
                    {
                        const auto &e = g_heroes[(size_t)idx];
                        if (e.b == 0)
                        {
                            restore_model = e.c;
                            break;
                        }
                    }

                    if (!restore_model && !itdef->second.empty())
                        restore_model = g_heroes[(size_t)itdef->second[0]].c;
                }

                if (restore_model)
                {
                    if (ImGui::Button("Restore default model", ImVec2(180, 0)))
                        ApplyItem(1, restore_model);
                }

                ImGui::EndChild();
                ImGui::EndTable();
            }
        }

        if (skin_page == 1)
        {
            DrawGunPane("knifetbl", g_knife_ids, g_knife_sel, 3);
        }

        if (skin_page == 2)
        {
            DrawGunPane("weapontbl", g_weapon_ids, g_weapon_sel, 2);
        }

        if (skin_page == 3)
        {
            DrawSkinInventory();
        }
    }
}

static DWORD WINAPI UnloadWorker(LPVOID)
{
    Sleep(100);
    if (g_hwnd && g_wndproc)
    {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)g_wndproc);
        g_wndproc = nullptr;
    }

    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    if (g_imgui_ready)
    {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imgui_ready = false;
    }

    if (g_rtv)
    {
        g_rtv->Release();
        g_rtv = nullptr;
    }
    if (g_context)
    {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device)
    {
        g_device->Release();
        g_device = nullptr;
    }
    StopUdpReceiver();
    StopWatchdog();
    if (g_shm_cfg_p)
    {
        UnmapViewOfFile(g_shm_cfg_p);
        g_shm_cfg_p = nullptr;
    }
    if (g_shm_cfg_h)
    {
        CloseHandle(g_shm_cfg_h);
        g_shm_cfg_h = nullptr;
    }
    SetF(F_EXIT_CHEAT, true);
    SaveCfg();
    Log("overlay unloaded cleanly");
    Sleep(200);

    // FreeLibraryAndExitThread only unmaps an image the loader owns. Under the
    // manual mapper this DLL was never LoadLibrary'd, so asking the loader to
    // drop it would leak the thread; leave the image mapped and exit.
    HMODULE loaded = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&UnloadWorker), &loaded) &&
        loaded)
        FreeLibraryAndExitThread(loaded, 0);
    ExitThread(0);
}

static void SafeExitCheatAndGame()
{
    g_unloading = true;
    if (g_hwnd && g_wndproc)
    {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)g_wndproc);
        g_wndproc = nullptr;
    }
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    if (g_imgui_ready)
    {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imgui_ready = false;
    }
    if (g_rtv)
    {
        g_rtv->Release();
        g_rtv = nullptr;
    }
    if (g_context)
    {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device)
    {
        g_device->Release();
        g_device = nullptr;
    }
    StopUdpReceiver();
    StopWatchdog();
    if (g_shm_cfg_p)
    {
        UnmapViewOfFile(g_shm_cfg_p);
        g_shm_cfg_p = nullptr;
    }
    if (g_shm_cfg_h)
    {
        CloseHandle(g_shm_cfg_h);
        g_shm_cfg_h = nullptr;
    }
    std::vector<std::wstring> files = {
        StatePath(), CfgPath(), CatalogPath(),
        IpcDir() + L"\\runtime_err.txt",
        LogPath(),
        PathBase() + L"\\pyexec\\out.txt",
        PathBase() + L"\\pyexec\\gui_cmd.py",
        PathBase() + L"\\pyexec\\gui_out.txt",
        PathBase() + L"\\pyexec\\booted.txt"};
    for (const auto &fpath : files)
    {
        DeleteFileW(fpath.c_str());
    }

    TerminateProcess(GetCurrentProcess(), 0);
}

static void UnloadOverlay()
{
    if (g_unloading)
        return;
    g_unloading = true;
    HANDLE t = CreateThread(nullptr, 0, UnloadWorker, nullptr, 0, nullptr);
    if (t)
        CloseHandle(t);
}

static void DrawSettingsTab()
{
    if (!ImGui::BeginTable("settings_columns", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX))
        return;
    ImGui::TableNextColumn();
    BeginCard("settings_general", ImVec2(0, 0));
    Section("Configuration");
    BindRow("Menu key", g_cfg.menu_key, 3);
    if (g_bind_slot == 3)
        ImGui::TextDisabled("Press a key to assign...");
    ImGui::Dummy(ImVec2(0, 12));
    if (ImGui::Button("Save configuration", ImVec2(-1, 34)))
        SaveConfiguration();
    if (!g_cfg_error.empty())
        ImGui::TextWrapped("%s", g_cfg_error.c_str());
    ImGui::Dummy(ImVec2(0, 12));
    if (ImGui::Button("Reset to defaults", ImVec2(-1, 32)))
        ResetCfg();
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("settings_appearance", ImVec2(0, 0));
    Section("Appearance");
    const char *themes[] = {"Purple", "Crimson", "Cyan", "Emerald", "Mono"};
    int theme = g_cfg.pad[0] == CFG_UI_TAG && g_cfg.pad[1] <= 4 ? static_cast<int>(g_cfg.pad[1]) : 2;
    ImGui::TextUnformatted("Accent color");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##accent", &theme, themes, 5))
    {
        g_cfg.pad[0] = CFG_UI_TAG;
        g_cfg.pad[1] = theme;
        g_cfg_dirty = true;
        ApplyMenuPreferences();
    }
    bool reduced = g_cfg.pad[0] == CFG_UI_TAG && g_cfg.pad[2] != 0;
    if (CiyEUi::Toggle("Reduced motion", &reduced, ImGui::GetContentRegionAvail().x))
    {
        g_cfg.pad[0] = CFG_UI_TAG;
        g_cfg.pad[1] = theme;
        g_cfg.pad[2] = reduced ? 1u : 0u;
        g_cfg_dirty = true;
        ApplyMenuPreferences();
    }
    EndCard();
    ImGui::TableNextColumn();
    BeginCard("settings_protection", ImVec2(0, 0));
    Section("Protection");
    FlagCheck("Block reports", F_BLOCK_REPORT);
    FlagCheck("Unlock effects", F_UNLOCK_EFFECTS);
    FlagCheck("Force killfx", F_FORCE_KILLFX);
    EndCard();
    ImGui::Dummy(ImVec2(0, 12));
    BeginCard("settings_session", ImVec2(0, 0));
    Section("Session controls");
    if (ImGui::Button("Unload overlay", ImVec2(-1, 34)))
        UnloadOverlay();
    ImGui::Dummy(ImVec2(0, 8));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(CiyEUi::Danger));
    if (ImGui::Button("Safe exit", ImVec2(-1, 34)))
        SafeExitCheatAndGame();
    ImGui::PopStyleColor();
    EndCard();
    ImGui::EndTable();
}

// ---------------------------------------------------------------- Python tab
//
// The overlay never touches the game's interpreter itself. It writes a script
// to `pyexec\gui_cmd.py`; the injected bridge reads it, runs it inside the
// game's Python 3.14 through PyRun_StringFlags, and writes the output to
// `pyexec\gui_out.txt`. The bridge echoes the command file's first line back as
// `__BS_DONE__ # bs-gui-seq <n>` — the only proof the text on screen belongs to
// the run the tab just submitted.

static const std::wstring &PyExecDir()
{
    static std::wstring p = PathBase() + L"\\pyexec";
    return p;
}

static const std::wstring &PyGuiCmdPath()
{
    static std::wstring p = PyExecDir() + L"\\gui_cmd.py";
    return p;
}

static const std::wstring &PyGuiOutPath()
{
    static std::wstring p = PyExecDir() + L"\\gui_out.txt";
    return p;
}

// Editor buffer is fixed: ImGui grows its own undo/selection state per key, and
// a resizing buffer would invalidate that state on every keystroke.
constexpr size_t kPyScriptCap = 64 * 1024;
// Console keeps the tail. Errors live at the end, and a 96 KB TextUnformatted
// is enough glyphs to sink a frame.
constexpr size_t kPyOutputCap = 24 * 1024;

enum PyRunState
{
    PyIdle,
    PyRunning,
    PyDone,
    PyFailed,
    // Stopped watching: the script keeps running in the bridge, the tab just
    // stops reading gui_out.txt. Without this a long run holds the tab hostage.
    PyDetached
};

// Runner markers. Both echo the command file's first line (`# bs-gui-seq N`).
static constexpr char kPyStartMark[] = "__BS_START__ # bs-gui-seq ";
static constexpr char kPyDoneMark[] = "__BS_DONE__ # bs-gui-seq ";

static char g_py_script[kPyScriptCap] =
    "# Runs inside the game's Python 3.14 interpreter.\n"
    "print('bridge ok')\n";
static char g_py_out[kPyOutputCap] = "";
static uint64_t g_py_seq = 0;
static double g_py_submit_time = 0;
static bool g_py_seen_start = false;
static PyRunState g_py_state = PyIdle;
static bool g_py_scroll = false;

// Sequence carried by a marker line, 0 when the marker is absent. The runner
// echoes the command file's first line (`# bs-gui-seq N`), so the tab matches
// the output it is reading against the submission that produced it.
static uint64_t PySeqToken(const char *text, const char *mark)
{
    const size_t mark_len = strlen(mark);
    const char *p = strstr(text, mark);
    while (p)
    {
        const char *digits = p + mark_len;
        if (*digits >= '0' && *digits <= '9')
        {
            uint64_t v = 0;
            while (*digits >= '0' && *digits <= '9')
            {
                const uint64_t next = v * 10 + static_cast<uint64_t>(*digits - '0');
                if (next < v)
                    return 0;
                v = next;
                ++digits;
            }
            return v;
        }
        p = strstr(p + 1, mark);
    }
    return 0;
}

// The runner's own bookkeeping must not appear in the console. Drops whole
// lines that start with `mark`, in place.
static void PyDropMarkerLines(char *text, const char *mark)
{
    const size_t mark_len = strlen(mark);
    char *p = text;
    while ((p = strstr(p, mark)) != nullptr)
    {
        if (p != text && p[-1] != '\n')
        {
            p += mark_len;
            continue;
        }
        char *end = strchr(p, '\n');
        if (!end)
        {
            *p = 0;
            return;
        }
        memmove(p, end + 1, strlen(end + 1) + 1);
    }
}

static void PyPollBridge()
{
    if (g_py_state != PyRunning)
        return;
    static std::vector<uint8_t> bytes;
    bytes.clear();
    if (ReadAll(PyGuiOutPath().c_str(), bytes) && !bytes.empty())
    {
        const size_t keep = std::min(bytes.size(), kPyOutputCap - 96);
        char *dst = g_py_out;
        if (bytes.size() > keep)
            dst += snprintf(dst, 96, "[%zu earlier bytes dropped]\n", bytes.size() - keep);
        memcpy(dst, bytes.data() + (bytes.size() - keep), keep);
        dst[keep] = 0;
        g_py_scroll = true;
        if (!g_py_seen_start && PySeqToken(g_py_out, kPyStartMark) == g_py_seq)
            g_py_seen_start = true;
        PyDropMarkerLines(g_py_out, kPyStartMark);
        if (PySeqToken(g_py_out, kPyDoneMark) == g_py_seq)
        {
            g_py_state = PyDone;
            if (char *mark = strstr(g_py_out, "\n__BS_DONE__"))
                *mark = 0;
            return;
        }
    }
    // Only the absence of the start marker means the bridge never woke up. A
    // long script that has started is working, not failing.
    if (!g_py_seen_start && ImGui::GetTime() - g_py_submit_time > 8.0)
    {
        g_py_state = PyFailed;
        if (g_py_out[0] == 0)
            snprintf(g_py_out, kPyOutputCap,
                     "No result after 8 s.\n"
                     "The bridge did not pick up the script. Check that the loader started\n"
                     "bs-pyexec and that this folder exists:\n%ls",
                     PyExecDir().c_str());
    }
}

static void PySubmit()
{
    const unsigned long long seq = ++g_py_seq;
    char head[48];
    snprintf(head, sizeof(head), "# bs-gui-seq %llu\n", seq);
    std::string payload(head);
    payload.append(g_py_script, strnlen(g_py_script, sizeof(g_py_script)));
    if (payload.empty() || payload.back() != '\n')
        payload.push_back('\n');

    CreateDirectoryW(PyExecDir().c_str(), nullptr);
    DeleteFileW(PyGuiOutPath().c_str());
    g_py_out[0] = 0;
    g_py_state = PyRunning;
    g_py_seen_start = false;
    g_py_submit_time = ImGui::GetTime();
    if (!WriteAll(PyGuiCmdPath().c_str(), payload.data(), payload.size()))
    {
        g_py_state = PyFailed;
        snprintf(g_py_out, kPyOutputCap,
                 "Cannot write %ls\n"
                 "The overlay is not running from the project root (ipc folder missing there).",
                 PyGuiCmdPath().c_str());
    }
}

static bool BeginPane(const char *id, float height)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.082f, .106f, .145f, 1));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(CiyEUi::Border));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 10.0f));
    const bool open = ImGui::BeginChild(id, ImVec2(0, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return open;
}

static void DrawPythonTab()
{
    PyPollBridge();

    const float avail_y = ImGui::GetContentRegionAvail().y;
    const float gap = 10.f;
    const float btn_h = 30.f;
    float script_h = std::max(150.f, avail_y * 0.44f);
    script_h = std::min(script_h, std::max(150.f, avail_y - 220.f));

    BeginPane("py_editor", script_h);
    Section("Script");
    ImGui::TextDisabled("Runs in-process through PyRun_StringFlags. Ctrl+Enter submits.");
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(.055f, .071f, .098f, 1));
    const float editor_h = std::max(48.f, ImGui::GetContentRegionAvail().y - btn_h - 8.f);
    ImGui::InputTextMultiline("##py_source", g_py_script, sizeof(g_py_script),
                              ImVec2(-1, editor_h), ImGuiInputTextFlags_AllowTabInput);
    ImGui::PopStyleColor();
    const bool ctrl_enter = ImGui::IsItemActive() && ImGui::GetIO().KeyCtrl &&
                            ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(CiyEUi::Accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.76f, .68f, 1, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.66f, .58f, .92f, 1));
    const bool running = g_py_state == PyRunning;
    ImGui::BeginDisabled(running);
    const bool run = ImGui::Button("Run script", ImVec2(126, btn_h)) ||
                     (ctrl_enter && !running);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(90, btn_h)))
        g_py_script[0] = 0;
    ImGui::SameLine();
    if (running && ImGui::Button("Stop watching", ImVec2(132, btn_h)))
    {
        g_py_state = PyDetached;
        g_py_scroll = true;
    }
    if (running)
        ImGui::SameLine();
    char state_buf[48];
    const char *state = "idle";
    ImVec4 state_col = ImGui::ColorConvertU32ToFloat4(CiyEUi::Muted);
    if (g_py_state == PyRunning)
    {
        snprintf(state_buf, sizeof(state_buf), "running %.0fs",
                 ImGui::GetTime() - g_py_submit_time);
        state = state_buf;
        state_col = ImGui::ColorConvertU32ToFloat4(CiyEUi::Accent);
    }
    else if (g_py_state == PyDone)
    {
        state = "done";
        state_col = ImGui::ColorConvertU32ToFloat4(CiyEUi::Text);
    }
    else if (g_py_state == PyFailed)
    {
        state = "failed";
        state_col = ImGui::ColorConvertU32ToFloat4(CiyEUi::Danger);
    }
    else if (g_py_state == PyDetached)
    {
        state = "detached";
        state_col = ImGui::ColorConvertU32ToFloat4(CiyEUi::Muted);
    }
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 7.f);
    ImGui::TextColored(state_col, "%s", state);
    ImGui::EndChild();

    ImGui::Dummy(ImVec2(0, gap));
    Section("Output");
    const float console_h = std::max(90.f, avail_y - script_h - gap - 34.f - btn_h - 14.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.055f, .071f, .098f, 1));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(CiyEUi::Border));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    ImGui::BeginChild("py_console", ImVec2(0, console_h), ImGuiChildFlags_Borders);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::TextUnformatted(g_py_out[0] ? g_py_out : "(no output)");
    if (g_py_scroll)
    {
        ImGui::SetScrollY(ImGui::GetScrollMaxY());
        g_py_scroll = false;
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button("Copy output", ImVec2(126, btn_h)))
        ImGui::SetClipboardText(g_py_out[0] ? g_py_out : "");
    ImGui::SameLine();
    if (ImGui::Button("Clear output", ImVec2(126, btn_h)))
        g_py_out[0] = 0;

    if (run)
        PySubmit();
}

static double next_catalog_check = 0;

static void DrawMenu()
{
    if (!Has(F_MENU_OPEN))
        return;
    static FILETIME last_catalog_write{};
    if (ImGui::GetTime() >= next_catalog_check)
    {
        next_catalog_check = ImGui::GetTime() + 1;
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        if (GetFileAttributesExW(CatalogPath().c_str(), GetFileExInfoStandard, &attr) &&
            (!g_catalog_ready || CompareFileTime(&last_catalog_write, &attr.ftLastWriteTime) != 0))
        {
            LoadCatalog();
            last_catalog_write = attr.ftLastWriteTime;
        }
    }
    ProcessBind();
    auto &io = ImGui::GetIO();
    // Focus gate: dim the game behind the menu.
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 140));
    const float max_w = std::max(640.f, io.DisplaySize.x - 24.f);
    const float max_h = std::max(420.f, io.DisplaySize.y - 24.f);
    ImGui::SetNextWindowSize(ImVec2(std::min(960.f, max_w), std::min(680.f, max_h)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(820.f, max_w), std::min(560.f, max_h)), ImVec2(max_w, max_h));
    if (g_reset_menu_pos)
    {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * .5f, io.DisplaySize.y * .5f), ImGuiCond_Always, ImVec2(.5f, .5f));
        g_reset_menu_pos = false;
    }
    else
        ImGui::SetNextWindowPos(ImVec2(60, 30), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##ciye_main", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    auto *dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    CiyEUi::Shadow(ImGui::GetBackgroundDrawList(), wp, ws);
    constexpr float rail = 188;
    dl->AddRectFilled(wp, ImVec2(wp.x + rail, wp.y + ws.y), CiyEUi::Ground, 12, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(wp.x + rail, wp.y), ImVec2(wp.x + rail, wp.y + ws.y), CiyEUi::Border);
    CiyEUi::Logo(dl, ImVec2(wp.x + 22, wp.y + 26), 30);
    if (g_font_big)
        dl->AddText(g_font_big, 20, ImVec2(wp.x + 64, wp.y + 24), CiyEUi::Text, "CiyE");
    else
        dl->AddText(ImVec2(wp.x + 64, wp.y + 24), CiyEUi::Text, "CiyE");
    ImGui::SetCursorPos(ImVec2(12, 100));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 6));
    ImGui::BeginChild("navigation", ImVec2(rail - 24, ws.y - 120), ImGuiChildFlags_None);
    const char *labels[] = {"Visuals", "Aim", "Skins", "Settings", "Python"};
    const CiyEUi::Icon icons[] = {CiyEUi::Icon::Eye, CiyEUi::Icon::Target, CiyEUi::Icon::Skins, CiyEUi::Icon::Settings, CiyEUi::Icon::Console};
    CiyEUi::NavIndicator(g_tab, rail - 24);
    for (int i = 0; i < 5; ++i)
    {
        if (CiyEUi::NavItem(labels[i], icons[i], g_tab == i, rail - 24))
            g_tab = i;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::SetCursorPos(ImVec2(rail + 26, 22));
    if (g_font_big)
        ImGui::PushFont(g_font_big, 22);
    ImGui::TextUnformatted(labels[std::clamp(g_tab, 0, 4)]);
    if (g_font_big)
        ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(ws.x - 178, 26));
    if (ImGui::Button("Save config", ImVec2(112, 32)))
        SaveConfiguration();
    ImGui::SetCursorPos(ImVec2(ws.x - 46, 28));
    if (CiyEUi::CloseButton("##close", ImVec2(28, 28)))
        SetF(F_MENU_OPEN, false);
    dl->AddLine(ImVec2(wp.x + rail + 26, wp.y + 70), ImVec2(wp.x + ws.x - 26, wp.y + 70), CiyEUi::Border);
    ImGui::SetCursorPos(ImVec2(rail + 26, 86));
    ImGui::PushID(g_tab);
    ImGui::BeginChild("content", ImVec2(ws.x - rail - 52, ws.y - 104), ImGuiChildFlags_None);
    switch (g_tab)
    {
    case 0:
        DrawESPTab();
        break;
    case 1:
        DrawAimTab();
        break;
    case 2:
        DrawSkinTab();
        break;
    case 3:
        DrawSettingsTab();
        break;
    default:
        DrawPythonTab();
        break;
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::End();
    ImGui::PopStyleVar();
}

static void HandleToggle()
{
    if (!g_cfg_ready)
        return;
    static bool prev = false;
    int key = g_cfg.menu_key;
    if (key < 0 || key > 255)
        key = VK_INSERT;
    bool down = (RawAsyncKeyState(key) & 0x8000) != 0;
    if (down && !prev)
    {
        SetF(F_MENU_OPEN, !Has(F_MENU_OPEN));
    }

    prev = down;
}

static void CreateRTV()
{
    if (!g_swapchain || !g_device)
        return;
    if (g_rtv)
    {
        g_rtv->Release();
        g_rtv = nullptr;
    }

    ID3D11Texture2D *back = nullptr;
    if (FAILED(g_swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&back)) || !back)
        return;
    D3D11_TEXTURE2D_DESC td{};
    back->GetDesc(&td);
    if (td.Width > 0 && td.Height > 0)
    {
        g_width = td.Width;
        g_height = td.Height;
    }

    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
}

static bool BindSwapchain(IDXGISwapChain *sc)
{
    if (!sc)
        return false;
    if (sc == g_swapchain)
        return true;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc)))
        return false;
    if (g_hwnd && desc.OutputWindow && desc.OutputWindow != g_hwnd)
    {
        Log("swapchain skip other hwnd=%p", desc.OutputWindow);
        return false;
    }

    ID3D11Device *dev = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void **)&dev)) || !dev)
    {
        Log("swapchain skip no device %p", sc);
        return false;
    }

    bool same_device = (dev == g_device);
    dev->Release();
    if (!same_device)
    {
        Log("swapchain skip other device %p", sc);
        return false;
    }

    if (g_rtv)
    {
        g_rtv->Release();
        g_rtv = nullptr;
    }

    g_swapchain = sc;
    Log("swapchain rebind %p", sc);
    return true;
}

static void UpdateClientSize()
{
    if (!g_hwnd)
        return;
    RECT rc{};
    if (GetClientRect(g_hwnd, &rc))
    {
        UINT w = (UINT)std::max<LONG>(0, rc.right - rc.left);
        UINT h = (UINT)std::max<LONG>(0, rc.bottom - rc.top);
        if (w > 0 && h > 0)
        {
            g_client_w = w;
            g_client_h = h;
            return;
        }
    }

    if (g_width > 0 && g_height > 0)
    {
        g_client_w = g_width;
        g_client_h = g_height;
    }
}

static void InitFonts()
{
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->AddFontDefault();
    char windows_directory[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryA(windows_directory, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return;
    const std::string font_root = std::string(windows_directory) + "\\Fonts\\";
    const char *fonts[] = {
        "segoeui.ttf",
        "msyh.ttc",
        "msyhbd.ttc",
        "simhei.ttf",
    };

    for (const char *file : fonts)
    {
        const std::string filename = font_root + file;
        const char *path = filename.c_str();
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        ImFont *f = io.Fonts->AddFontFromFileTTF(path, 16.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
        if (f)
        {
            io.FontDefault = f;
            break;
        }
    }

    const char *bold[] = {"seguisb.ttf", "msyhbd.ttc", "msyh.ttc", "simhei.ttf"};
    for (const char *file : bold)
    {
        const std::string filename = font_root + file;
        const char *path = filename.c_str();
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        ImFont *f = io.Fonts->AddFontFromFileTTF(path, 21.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
        if (f)
        {
            g_font_big = f;
            break;
        }
    }

    const char *esp_fonts[] = {"seguisb.ttf", "segoeuib.ttf", "msyhbd.ttc", "msyh.ttc", "simhei.ttf"};
    for (const char *file : esp_fonts)
    {
        const std::string filename = font_root + file;
        const char *path = filename.c_str();
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        ImFont *f = io.Fonts->AddFontFromFileTTF(path, 18.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
        if (f)
        {
            g_font_esp = f;
            break;
        }
    }
}

static SHORT RawAsyncKeyState(int vk) { return GetAsyncKeyState(vk); }

static LRESULT CALLBACK HookWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == MenuInputCloseMessage())
    {
        if (g_menu_owns_capture && GetCapture() == h)
            ReleaseCapture();
        g_menu_owns_capture = false;
        return 0;
    }
    if (g_unloading)
        return CallWindowProcW(g_wndproc, h, m, w, l);
    if (m == WM_KEYDOWN && w == VK_ESCAPE && Has(F_MENU_OPEN))
    {
        SetF(F_MENU_OPEN, false);
        return 0;
    }

    if (m == WM_SIZE || m == WM_DISPLAYCHANGE || m == WM_DPICHANGED)
    {
        g_display_dirty = true;
        g_reset_menu_pos = true;
    }

    // A close-button press can close the menu before its release arrives.
    if (!Has(F_MENU_OPEN) && g_imgui_ready && (m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP || m == WM_XBUTTONUP || m == WM_CAPTURECHANGED || m == WM_KILLFOCUS || m == WM_KEYUP || m == WM_SYSKEYUP))
        ImGui_ImplWin32_WndProcHandler(h, m, w, l);
    if (Has(F_MENU_OPEN))
    {
        if (g_bind_slot && g_bind_armed)
        {
            if (m == WM_LBUTTONDOWN)
            {
                CaptureBind(VK_LBUTTON);
                return 0;
            }
            if (m == WM_RBUTTONDOWN)
            {
                CaptureBind(VK_RBUTTON);
                return 0;
            }
            if (m == WM_MBUTTONDOWN)
            {
                CaptureBind(VK_MBUTTON);
                return 0;
            }
            if (m == WM_XBUTTONDOWN)
            {
                CaptureBind(HIWORD(w) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2);
                return 0;
            }
        }

        const HWND previous_capture = GetCapture();
        ImGui_ImplWin32_WndProcHandler(h, m, w, l);
        if (!previous_capture && GetCapture() == h)
            g_menu_owns_capture = true;
        const auto &io = ImGui::GetIO();
        const bool editing = io.WantTextInput || (g_bind_slot && g_bind_armed);
        // Raw mouse and keyboard share WM_INPUT; menu visibility alone must not consume keyboard.
        if (m == WM_INPUT)
        {
            RAWINPUTHEADER header{};
            UINT bytes = sizeof(header);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_HEADER, &header, &bytes, sizeof(header)) == sizeof(header))
            {
                if (header.dwType == RIM_TYPEMOUSE)
                    return DefWindowProcW(h, m, w, l);
                if (header.dwType == RIM_TYPEKEYBOARD && editing)
                {
                    RAWINPUT raw{};
                    bytes = sizeof(raw);
                    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, &raw, &bytes, sizeof(header)) != UINT(-1) &&
                        !(raw.data.keyboard.Flags & RI_KEY_BREAK))
                        return DefWindowProcW(h, m, w, l);
                }
            }
            return CallWindowProcW(g_wndproc, h, m, w, l);
        }
        if (m == WM_KEYUP || m == WM_SYSKEYUP)
            return CallWindowProcW(g_wndproc, h, m, w, l);
        if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_CHAR || m == WM_SYSCHAR)
        {
            if (editing)
                return 0;
            return CallWindowProcW(g_wndproc, h, m, w, l);
        }

        switch (m)
        {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            return 0;
        case WM_SETCURSOR:
            SetCursor(nullptr);
            return TRUE;
        default:
            break;
        }
    }

    return CallWindowProcW(g_wndproc, h, m, w, l);
}

static void EnsureWndProc()
{
    if (!g_hwnd)
        return;
    WNDPROC current = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC));
    if (!Has(F_MENU_OPEN) || g_unloading)
    {
        if (g_input_attached && current == HookWndProc)
        {
            DWORD_PTR result = 0;
            SendMessageTimeoutW(g_hwnd, MenuInputCloseMessage(), 0, 0, SMTO_ABORTIFHUNG, 1000, &result);
            if (reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC)) == HookWndProc)
            {
                SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_wndproc));
                g_input_attached = false;
                Log("menu closed: native game input restored flags=%08x", g_cfg.flags);
            }
        }
        return;
    }
    // If another overlay chained this handler, do not install above it again.
    if (g_input_attached)
        return;
    if (current != HookWndProc)
    {
        g_wndproc = current;
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookWndProc));
    }
    g_input_attached = true;
    Log("menu opened: input handler attached");
}

static bool InitOverlay(IDXGISwapChain *sc)
{
    if (g_imgui_ready)
        return true;
    if (g_init_failed)
        return false;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc)) || !desc.OutputWindow)
    {
        g_init_failed = true;
        Log("init failed: no output window");
        return false;
    }

    g_swapchain = sc;
    g_hwnd = desc.OutputWindow;
    SetWindowDisplayAffinity(g_hwnd, WDA_NONE);
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void **)&g_device)) || !g_device)
    {
        g_init_failed = true;
        Log("init failed: GetDevice");
        return false;
    }

    g_device->GetImmediateContext(&g_context);
    if (!g_context)
    {
        g_init_failed = true;
        Log("init failed: GetImmediateContext");
        return false;
    }

    CreateRTV();
    if (!g_rtv)
    {
        g_init_failed = true;
        Log("init failed: rtv");
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    CiyEUi::ApplyStyle();
    InitFonts();
    ImGui_ImplWin32_Init(g_hwnd);
    if (!ImGui_ImplDX11_Init(g_device, g_context))
    {
        g_init_failed = true;
        Log("init failed: ImGui_ImplDX11_Init");
        return false;
    }

    EnsureWndProc();
    InitSharedMemory();
    StartUdpReceiver();
    StartWatchdog();
    LoadCfg();
    EnsureWndProc();
    ApplyMenuPreferences();
    SaveCfg();
    LoadCatalog();
    LoadState();
    g_imgui_ready = true;
    Log("overlay ready hwnd=%p device=%p rtv=%p size=%ux%u", g_hwnd, g_device, g_rtv, g_width, g_height);
    return true;
}

static void RenderFrame(IDXGISwapChain *sc)
{
    Stage(STAGE_BIND);
    if (!BindSwapchain(sc))
        return;
    Stage(STAGE_POLL);
    HandleToggle();
    if (!g_imgui_ready)
        return;
    ULONGLONG tick = GetTickCount64();
    bool menu = Has(F_MENU_OPEN);
    bool visual = menu || Has(F_ESP) || Has(F_AIM_FOV_CIRCLE);
    if (visual)
    {
        LoadState();
    }
    else if (tick - g_last_state_poll >= 250)
    {
        g_last_state_poll = tick;
        LoadState();
    }

    if (g_cfg_dirty && tick - g_last_cfg_save >= 2000)
    {
        g_last_cfg_save = tick;
        SaveCfg();
    }

    Stage(STAGE_INPUT);
    EnsureWndProc();
    bool need = menu || (g_state.in_match && (Has(F_ESP) || Has(F_AIM_FOV_CIRCLE)));
    if (!need)
        return;
    if (!BindSwapchain(sc))
        return;
    Stage(STAGE_RTV);
    if (!g_rtv)
        CreateRTV();
    if (!g_rtv)
        return;
    if (g_display_dirty)
    {
        g_display_dirty = false;
        ImGui_ImplDX11_InvalidateDeviceObjects();
        CreateRTV();
        ImGui_ImplDX11_CreateDeviceObjects();
    }

    if (g_display_dirty || g_width == 0 || g_height == 0)
    {
        DXGI_SWAP_CHAIN_DESC desc{};
        if (SUCCEEDED(sc->GetDesc(&desc)))
        {
            UINT w = desc.BufferDesc.Width;
            UINT h = desc.BufferDesc.Height;
            if (w > 0 && h > 0 && (w != g_width || h != g_height))
            {
                ImGui_ImplDX11_InvalidateDeviceObjects();
                CreateRTV();
                ImGui_ImplDX11_CreateDeviceObjects();
            }
        }
    }

    ImGuiIO &io = ImGui::GetIO();
    io.MouseDrawCursor = Has(F_MENU_OPEN);
    if (Has(F_MENU_OPEN))
    {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        ClipCursor(nullptr);
    }
    else
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    static bool previous_menu = false;
    if (previous_menu && !Has(F_MENU_OPEN))
    {
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
    previous_menu = Has(F_MENU_OPEN);
    Stage(STAGE_NEWFRAME);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    UpdateClientSize();
    if (g_client_w > 0 && g_client_h > 0)
    {
        ImVec2 ds((float)g_client_w, (float)g_client_h);
        if (io.DisplaySize.x != ds.x || io.DisplaySize.y != ds.y)
        {
            if (g_imgui_ready)
                g_reset_menu_pos = true;
        }

        io.DisplaySize = ds;
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    }

    ImGui::NewFrame();

    Stage(STAGE_DRAW);
    // Resolve menu changes before choosing the visual destination in this same frame.
    auto *background = ImGui::GetBackgroundDrawList();
    background->ChannelsSplit(2);
    background->ChannelsSetCurrent(1);
    DrawMenu();
    background->ChannelsSetCurrent(0);
    DrawESP();
    DrawFOV();
    DrawRadar();
    background->ChannelsMerge();
    if (g_unloading)
    {
        ImGui::EndFrame();
        return;
    }
    Stage(STAGE_RENDER);
    ImGui::Render();
    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
    Stage(STAGE_DRAWDATA);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

static HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain *sc, UINT sync, UINT flags)
{
    const DWORD self = GetCurrentThreadId();
    if (g_present_thread == self)
        return g_present(sc, sync, flags);
    PresentScope present_scope(self);
    if (g_unloading)
        return g_present ? g_present(sc, sync, flags) : sc->Present(sync, flags);
    RenderGate gate;
    if (!gate.held)
        return g_present ? g_present(sc, sync, flags) : sc->Present(sync, flags);
    Stage(STAGE_ENTER);
    if (!g_imgui_ready)
        InitOverlay(sc);
    RenderFrame(sc);
    Stage(STAGE_FORWARD);
    HRESULT hr = g_present(sc, sync, flags);
    StageEnd();
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1 *sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS *params)
{
    const DWORD self = GetCurrentThreadId();
    if (g_present_thread == self)
        return g_present1(sc, sync, flags, params);
    PresentScope present_scope(self);
    if (g_unloading)
        return g_present1 ? g_present1(sc, sync, flags, params) : sc->Present1(sync, flags, params);
    RenderGate gate;
    if (!gate.held)
        return g_present1 ? g_present1(sc, sync, flags, params) : sc->Present1(sync, flags, params);
    Stage(STAGE_ENTER);
    if (!g_imgui_ready)
        InitOverlay(sc);
    RenderFrame(sc);
    Stage(STAGE_FORWARD);
    HRESULT hr = g_present1(sc, sync, flags, params);
    StageEnd();
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookResizeBuffers(IDXGISwapChain *sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags)
{
    if (g_unloading)
        return g_resize ? g_resize(sc, count, w, h, fmt, flags) : sc->ResizeBuffers(count, w, h, fmt, flags);
    if (g_swapchain && sc != g_swapchain)
    {
        Log("resize skip other swapchain %p", sc);
        return g_resize(sc, count, w, h, fmt, flags);
    }

    // Resize and Present can arrive on different threads during a mode change.
    // Wait briefly for the render gate rather than mutating g_rtv under a live
    // frame; if the render thread does not let go, forward the call untouched
    // so the engine's own resize is never blocked by the overlay.
    bool held = false;
    for (int i = 0; i < 100 && !held; ++i)
    {
        held = InterlockedCompareExchange(&g_render_gate, 1, 0) == 0;
        if (!held)
            Sleep(1);
    }
    if (!held)
    {
        Log("resize while rendering, forwarding raw %ux%u", w, h);
        return g_resize(sc, count, w, h, fmt, flags);
    }
    Stage(STAGE_RESIZE);

    if (g_rtv)
    {
        g_rtv->Release();
        g_rtv = nullptr;
    }

    if (g_imgui_ready)
        ImGui_ImplDX11_InvalidateDeviceObjects();
    HRESULT hr = g_resize(sc, count, w, h, fmt, flags);
    if (g_imgui_ready)
    {
        CreateRTV();
        ImGui_ImplDX11_CreateDeviceObjects();
        g_display_dirty = true;
        g_reset_menu_pos = true;
    }

    Log("resize buffers %ux%u hr=%08x", w, h, (unsigned)hr);
    StageEnd();
    InterlockedExchange(&g_render_gate, 0);
    return hr;
}

static bool InstallHook()
{
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"BS_OVERLAY_DUMMY";
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                             nullptr, nullptr, wc.hInstance, nullptr);
    if (!w)
    {
        Log("dummy window failed %lu", GetLastError());
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = 8;
    sd.BufferDesc.Height = 8;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = w;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ID3D11Device *dev = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    IDXGISwapChain *sc = nullptr;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                               nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
    if (FAILED(hr))
    {
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                           nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
    }

    if (FAILED(hr) || !sc)
    {
        Log("dummy swapchain failed hr=%08x", (unsigned)hr);
        if (dev)
            dev->Release();
        if (ctx)
            ctx->Release();
        DestroyWindow(w);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    void **vt = *reinterpret_cast<void ***>(sc);
    void *present_addr = vt[8];
    void *resize_addr = vt[13];
    IDXGISwapChain1 *sc1 = nullptr;
    void *present1_addr = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), (void **)&sc1)) && sc1)
    {
        void **vt1 = *reinterpret_cast<void ***>(sc1);
        present1_addr = vt1[22];
    }

    MH_STATUS st = MH_Initialize();
    Log("MinHook init=%d present=%p present1=%p resize=%p", (int)st, present_addr, present1_addr, resize_addr);
    bool ok = true;
    if (MH_CreateHook(present_addr, &HookPresent, (void **)&g_present) != MH_OK)
    {
        ok = false;
        Log("MH_CreateHook present failed");
    }

    if (present1_addr && MH_CreateHook(present1_addr, &HookPresent1, (void **)&g_present1) != MH_OK)
    {
        Log("MH_CreateHook present1 failed");
    }

    if (resize_addr && MH_CreateHook(resize_addr, &HookResizeBuffers, (void **)&g_resize) != MH_OK)
    {
        Log("MH_CreateHook resize failed");
    }

    if (ok)
    {
        if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK)
        {
            ok = false;
            Log("MH_EnableHook failed");
        }
    }

    if (sc1)
        sc1->Release();
    sc->Release();
    ctx->Release();
    dev->Release();
    DestroyWindow(w);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    Log("hook install %s", ok ? "ok" : "failed");
    return ok;
}

static HWND FindGameWindow()
{
    struct Ctx { HWND found; DWORD pid; };
    Ctx ctx{nullptr, GetCurrentProcessId()};
    EnumWindows([](HWND w, LPARAM lp) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid != c->pid) return TRUE;
        if (!(GetWindowLongW(w, GWL_STYLE) & WS_VISIBLE)) return TRUE;
        RECT rc{};
        GetClientRect(w, &rc);
        if (rc.right - rc.left < 640 || rc.bottom - rc.top < 480) return TRUE;
        c->found = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

static DWORD WINAPI InitThread(LPVOID)
{
    Sleep(2000);
    for (int i = 0; i < 120; ++i)
    {
        if (FindGameWindow()) break;
        Sleep(500);
    }
    Sleep(3000);
    InstallHook();
    return 0;
}

// ---------------------------------------------------------------------------
// Recoil Control System (RCS): mouse-assist layer. NOT no-recoil.
// No-recoil is handled by pyexec (bs_runtime.py): WeaponCase.GetRealRecoilData
// hooks + FpsPlacer impulse damping zero the pattern at source. RCS is a
// secondary user-driven mouse drag that ONLY runs when Strength > 0, meant
// as a backup if the memory hooks miss a weapon path.
// ---------------------------------------------------------------------------
static DWORD WINAPI RecoilControlSystemWorker(LPVOID)
{
    // Pacing: a short 6 ms tick keeps drag smooth without thrashing SendInput.
    constexpr DWORD kActiveMs = 6;
    constexpr DWORD kIdleMs = 200; // flag/menu/match gate not active → cheap poll

    // Fractional carry so sub-pixel drag doesn't get truncated each tick.
    double carry = 0.0;
    ULONGLONG hold_start = 0;
    while (!g_unloading)
    {
        // Fast gate check first — skip the physical input polling 32× cheaper
        // when the subsystem is not engaged (menu open, out of match, strength=0).
        const bool engaged = Has(F_RECOIL) && !Has(F_MENU_OPEN) && g_state.in_match && g_cfg.humanize > 0.0f;
        Sleep(engaged ? kActiveMs : kIdleMs);
        if (!engaged)
        {
            carry = 0.0;
            hold_start = 0;
            continue;
        }
        if (!g_hwnd)
            continue;
        HWND fg = GetForegroundWindow();
        if (fg != g_hwnd && GetAncestor(g_hwnd, GA_ROOT) != fg)
        {
            carry = 0.0;
            hold_start = 0;
            continue;
        }

        // RawAsyncKeyState reads the hardware state; IME overlays don't mask it.
        bool firing = (RawAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (!firing)
        {
            carry = 0.0;
            hold_start = 0;
            continue;
        }
        // Warm-up: first ~70 ms of a burst has no visible kick, so skip it.
        ULONGLONG now = GetTickCount64();
        if (!hold_start)
        {
            hold_start = now;
            continue;
        }
        if (now - hold_start < 70)
            continue;
        // Drag per tick. Strength 0..2 maps to 0..~3 px / tick of downward offset.
        // Humanize flag adds ±0.5 px jitter so the compensation doesn't look robotic.
        float strength = std::clamp(g_cfg.humanize, 0.0f, 2.0f);
        double dy = strength * 1.5 * (kActiveMs / 6.0);
        if (Has(F_AIM_HUMANIZE))
        {
            double j = ((double)(now & 0xFF) / 255.0 - 0.5); // cheap deterministic jitter
            dy += j * 0.9;
        }
        carry += dy;
        int step = (int)carry;
        if (step == 0)
            continue;
        carry -= step;
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dx = 0;
        in.mi.dy = step;
        in.mi.dwFlags = MOUSEEVENTF_MOVE;
        SendInput(1, &in, sizeof(in));
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_hmodule = module;
        DisableThreadLibraryCalls(module);
        HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (t)
            CloseHandle(t);
        HANDLE r = CreateThread(nullptr, 0, RecoilControlSystemWorker, nullptr, 0, nullptr);
        if (r)
            CloseHandle(r);
    }

    return TRUE;
}
