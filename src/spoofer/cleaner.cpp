// Trace cleaner.
//
// The UDID and the per-match counters live in SQLite files under the NetEase
// trees and in one registry key. Deleting them once is not enough: the client
// recreates them every few matches, so a thread re-runs the sweep on a timer.
//
// Locked files are handled with the delete-on-close flag first, then a
// truncate, so a file that the client keeps open still ends up empty.

#include "spoofer.hpp"

#include <shlobj.h>

#pragma comment(lib, "shell32.lib")

namespace bs::spoofer
{

    namespace
    {

        constexpr wchar_t kRegistryKey[] = L"Software\\Netease\\bloodstrike";

        constexpr const wchar_t *kTraceRoots[] = {
            L"%APPDATA%\\Netease",
            L"%APPDATA%\\NetEase",
            L"%LOCALAPPDATA%\\Netease",
            L"%LOCALAPPDATA%\\NetEase",
            L"%LOCALAPPDATA%\\BloodStrike",
            L"%USERPROFILE%\\AppData\\Roaming\\Netease",
            L"%USERPROFILE%\\AppData\\Local\\Netease",
        };

        constexpr const wchar_t *kExactNames[] = {
            L"336-64-mpay.db",
            L"g83naxx1ena-64-mcount_clientlog.db",
            L"clientlog.db",
            L"NtUniSdk.log",
            L"first_udid_",
            L"mpay.db",
            L"mcount_clientlog.db",
        };

        constexpr const wchar_t *kKeywordNames[] = {
            L"mpay",
            L"clientlog",
            L"unisdk",
            L"udid",
            L"deviceid",
            L"hwid",
            L"mcount",
            L"first_udid",
        };

        // Deletion budget: a single sweep never walks more than this many entries, so a
        // runaway directory tree cannot stall the cleaner thread.
        constexpr int kMaxEntriesPerSweep = 20000;

        struct SweepState
        {
            int visited;
            int removed;
            int truncated;
        };

        bool name_matches(const wchar_t *name)
        {
            wchar_t lower[260]{};
            wcsncpy_s(lower, 260, name, _TRUNCATE);
            CharLowerW(lower);

            for (const wchar_t *exact : kExactNames)
            {
                if (wcsstr(lower, exact))
                    return true;
            }
            for (const wchar_t *keyword : kKeywordNames)
            {
                if (wcsstr(lower, keyword))
                    return true;
            }
            return false;
        }

        bool is_directory(const wchar_t *path)
        {
            const DWORD attributes = GetFileAttributesW(path);
            return attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        }

        // The file is open in the client, so a plain DeleteFile fails. Mark it for
        // deletion on close; the next handle close by the game removes it.
        bool delete_on_close(const wchar_t *path)
        {
            HANDLE file = CreateFileW(path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return false;

            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            const bool ok = SetFileInformationByHandle(file, FileDispositionInfo, &disposition,
                                                       sizeof(disposition)) != FALSE;
            CloseHandle(file);
            return ok;
        }

        // Last resort: keep the file but empty it. A zeroed cache carries no identity.
        bool truncate_file(const wchar_t *path)
        {
            HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return false;

            LARGE_INTEGER zero{};
            const bool ok = SetFilePointerEx(file, zero, nullptr, FILE_BEGIN) != FALSE &&
                            SetEndOfFile(file) != FALSE;
            CloseHandle(file);
            return ok;
        }

        void remove_entry(const wchar_t *path, bool directory, SweepState &state)
        {
            if (!name_matches(path))
                return;

            if (directory)
            {
                if (RemoveDirectoryW(path))
                    ++state.removed;
                return;
            }

            if (DeleteFileW(path))
            {
                ++state.removed;
                return;
            }
            if (delete_on_close(path))
            {
                ++state.removed;
                return;
            }
            if (truncate_file(path))
            {
                ++state.truncated;
            }
        }

        void walk(const wchar_t *directory, SweepState &state)
        {
            if (state.visited >= kMaxEntriesPerSweep)
                return;

            wchar_t pattern[MAX_PATH]{};
            if (FAILED(StringCchPrintfW(pattern, MAX_PATH, L"%s\\*", directory)))
                return;

            WIN32_FIND_DATAW data{};
            HANDLE find = FindFirstFileExW(pattern, FindExInfoBasic, &data, FindExSearchNameMatch,
                                           nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (find == INVALID_HANDLE_VALUE)
                return;

            do
            {
                ++state.visited;
                if (state.visited >= kMaxEntriesPerSweep)
                    break;

                if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
                    continue;

                wchar_t child[MAX_PATH]{};
                if (FAILED(StringCchPrintfW(child, MAX_PATH, L"%s\\%s", directory, data.cFileName)))
                {
                    continue;
                }

                const bool is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                remove_entry(child, is_dir, state);

                // Only descend when the directory survived; a removed subtree is gone.
                if (is_dir && is_directory(child))
                {
                    walk(child, state);
                }
            } while (FindNextFileW(find, &data));

            FindClose(find);
        }

        void expand_root(const wchar_t *root, wchar_t *out, DWORD out_chars)
        {
            if (FAILED(ExpandEnvironmentStringsW(root, out, out_chars)))
            {
                out[0] = 0;
            }
        }

    } // namespace

    void wipe_registry_once()
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegistryKey, 0, KEY_READ | KEY_WRITE, &key) !=
            ERROR_SUCCESS)
        {
            log_line("registry: HKCU\\%ls absent", kRegistryKey);
            return;
        }

        // Enumerate first: deleting the parent while its values are still being
        // written by the game leaves the key half-populated.
        wchar_t names[64][256]{};
        int count = 0;
        DWORD index = 0;
        while (count < 64)
        {
            DWORD length = 256;
            const LSTATUS status = RegEnumValueW(key, index, names[count], &length, nullptr, nullptr,
                                                 nullptr, nullptr);
            if (status != ERROR_SUCCESS)
                break;
            ++count;
            ++index;
        }

        for (int i = 0; i < count; ++i)
        {
            RegDeleteValueW(key, names[i]);
        }

        RegCloseKey(key);

        // Now drop the key itself, including any subkeys the client added.
        RegDeleteTreeW(HKEY_CURRENT_USER, kRegistryKey);
        log_line("registry: wiped HKCU\\%ls (%d values)", kRegistryKey, count);
    }

    void clean_traces_once()
    {
        SweepState state{0, 0, 0};

        for (const wchar_t *root : kTraceRoots)
        {
            wchar_t expanded[MAX_PATH]{};
            expand_root(root, expanded, MAX_PATH);
            if (expanded[0] == 0)
                continue;
            if (!is_directory(expanded))
                continue;
            walk(expanded, state);
        }

        if (state.removed || state.truncated)
        {
            log_line("traces: visited=%d removed=%d truncated=%d", state.visited, state.removed,
                     state.truncated);
        }
    }

    namespace
    {

        DWORD WINAPI cleaner_thread(LPVOID)
        {
            // The first pass already ran synchronously in init_thread, ahead of the
            // hooks, so the client never reads a cache this thread was meant to remove.
            for (;;)
            {
                Sleep(g_config.clean_interval_ms);
                if (!g_config.wipe_traces)
                    continue;
                clean_traces_once();
            }
        }

    } // namespace

    void start_cleaner()
    {
        if (!g_config.wipe_traces)
        {
            log_line("cleaner: disabled by config");
            return;
        }

        HANDLE thread = CreateThread(nullptr, 0, cleaner_thread, nullptr, 0, nullptr);
        if (thread)
        {
            CloseHandle(thread);
            log_line("cleaner: started interval=%ums", g_config.clean_interval_ms);
        }
        else
        {
            log_line("cleaner: CreateThread failed (%lu)", GetLastError());
        }
    }

} // namespace bs::spoofer
