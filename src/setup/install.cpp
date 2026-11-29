#include "install.hpp"

#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "setup_resources.hpp"

namespace segah::setup {
namespace {

constexpr wchar_t kInstallDirName[] = L"UmiCalendar";
constexpr wchar_t kProgramsDirName[] = L"Programs";
constexpr wchar_t kShortcutName[] = L"Umi Calendar.lnk";
constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"UmiCalendar";
constexpr wchar_t kUninstallKeyPath[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\segah";
constexpr wchar_t kSettingsKeyPath[] = L"Software\\AyubSoftware\\segah";
constexpr wchar_t kStartAtLogonValue[] = L"StartAtLogon";

std::wstring JoinPath(const std::wstring& base, const wchar_t* name) {
    if (base.empty() || base.back() == L'\\') {
        return base + name;
    }
    return base + L"\\" + name;
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) || path == nullptr) {
        return {};
    }
    std::wstring result(path);
    CoTaskMemFree(path);
    return result;
}

std::wstring InstallDir() {
    const std::wstring localAppData = KnownFolder(FOLDERID_LocalAppData);
    if (localAppData.empty()) {
        return {};
    }
    return JoinPath(JoinPath(localAppData, kProgramsDirName), kInstallDirName);
}

bool EnsureDirectory(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    // CreateDirectoryW fails if parents are missing, so walk the chain.
    std::wstring current;
    size_t pos = 0;
    while (pos <= path.size()) {
        pos = path.find(L'\\', pos);
        const std::wstring part = pos == std::wstring::npos ? path : path.substr(0, pos);
        if (!part.empty() && part.back() != L':' && !part.empty()) {
            if (GetFileAttributesW(part.c_str()) == INVALID_FILE_ATTRIBUTES) {
                if (!CreateDirectoryW(part.c_str(), nullptr) &&
                    GetLastError() != ERROR_ALREADY_EXISTS) {
                    return false;
                }
            }
        }
        if (pos == std::wstring::npos) {
            break;
        }
        ++pos;
    }
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

namespace {

// Trailer appended after the payload by the after_link step in xmake.lua:
// 8-byte magic followed by the payload size as a little-endian uint64.
constexpr char kPayloadMagic[] = "SEGAHPY1";
constexpr size_t kPayloadMagicSize = 8;
constexpr size_t kPayloadTrailerSize = 16;

bool ReadFully(HANDLE file, void* buffer, DWORD size) {
    BYTE* cursor = static_cast<BYTE*>(buffer);
    DWORD remaining = size;
    while (remaining > 0) {
        DWORD read = 0;
        if (!ReadFile(file, cursor, remaining, &read, nullptr) || read == 0) {
            return false;
        }
        cursor += read;
        remaining -= read;
    }
    return true;
}

}  // namespace

// Writes the segah.exe payload appended to this setup.exe (see after_link in
// xmake.lua) to dest, reporting byte progress in [0, weight].
bool WritePayload(const std::wstring& dest, float weight, const ProgressCallback& progress) {
    wchar_t modulePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, modulePath, MAX_PATH) == 0) {
        return false;
    }
    HANDLE file = CreateFileW(modulePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER fileSize{};
    bool ok = GetFileSizeEx(file, &fileSize) != FALSE && fileSize.QuadPart >= kPayloadTrailerSize;
    BYTE trailer[kPayloadTrailerSize]{};
    uint64_t payloadSize = 0;
    if (ok) {
        LARGE_INTEGER tail{};
        tail.QuadPart = -static_cast<LONGLONG>(kPayloadTrailerSize);
        ok = SetFilePointerEx(file, tail, nullptr, FILE_END) &&
             ReadFully(file, trailer, sizeof(trailer));
    }
    if (ok && std::memcmp(trailer, kPayloadMagic, kPayloadMagicSize) == 0) {
        for (size_t i = kPayloadMagicSize; i < kPayloadTrailerSize; ++i) {
            payloadSize |= static_cast<uint64_t>(trailer[i])
                           << (8 * static_cast<int>(i - kPayloadMagicSize));
        }
        const int64_t payloadOffset = fileSize.QuadPart -
                                      static_cast<int64_t>(kPayloadTrailerSize) -
                                      static_cast<int64_t>(payloadSize);
        ok = payloadOffset >= 0;
        if (ok) {
            // Sanity check: the payload must start with an MZ header.
            WORD mz = 0;
            LARGE_INTEGER offset{};
            offset.QuadPart = payloadOffset;
            ok = SetFilePointerEx(file, offset, nullptr, FILE_BEGIN) &&
                 ReadFully(file, &mz, sizeof(mz)) && mz == 0x5A4D;
        }
        if (ok) {
            LARGE_INTEGER offset{};
            offset.QuadPart = payloadOffset;
            ok = SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
        }
    } else {
        ok = false;
    }
    if (!ok) {
        CloseHandle(file);
        return false;
    }

    HANDLE out = CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        return false;
    }

    uint64_t remaining = payloadSize;
    BYTE buffer[64 * 1024];
    bool written_ok = true;
    while (remaining > 0) {
        const DWORD chunk =
            static_cast<DWORD>((std::min)(remaining, static_cast<uint64_t>(sizeof(buffer))));
        DWORD read = 0;
        if (!ReadFile(file, buffer, chunk, &read, nullptr) || read == 0) {
            written_ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(out, buffer, read, &written, nullptr) || written != read) {
            written_ok = false;
            break;
        }
        remaining -= read;
        progress(weight * (1.0F - static_cast<float>(remaining) / payloadSize));
    }
    CloseHandle(out);
    CloseHandle(file);
    return written_ok;
}

bool SetRegistryString(const wchar_t* keyPath, const wchar_t* valueName,
                       const std::wstring& value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, keyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const LONG status =
        RegSetValueExW(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool SetRegistryDword(const wchar_t* keyPath, const wchar_t* valueName, DWORD value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, keyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const LONG status = RegSetValueExW(key, valueName, 0, REG_DWORD,
                                       reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool DeleteRegistryKey(const wchar_t* keyPath) {
    return RegDeleteKeyW(HKEY_CURRENT_USER, keyPath) == ERROR_SUCCESS ||
           GetLastError() == ERROR_FILE_NOT_FOUND;
}

bool DeleteRegistryValue(const wchar_t* keyPath, const wchar_t* valueName) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return true;  // Nothing to remove.
    }
    LONG status = RegDeleteValueW(key, valueName);
    RegCloseKey(key);
    if (status == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    return status == ERROR_SUCCESS;
}

bool CreateShortcut(const std::wstring& shortcutPath, const std::wstring& target,
                    const std::wstring& workDir) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&link))) ||
        link == nullptr) {
        return false;
    }
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(workDir.c_str());
    link->SetDescription(L"Umi Calendar - Windows 11 taskbar date popover");
    link->SetIconLocation(target.c_str(), 0);

    IPersistFile* persist = nullptr;
    const bool ok =
        SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist))) &&
        persist != nullptr && SUCCEEDED(persist->Save(shortcutPath.c_str(), TRUE));
    if (persist != nullptr) {
        persist->Release();
    }
    link->Release();
    return ok;
}

bool CopySelf(const std::wstring& dest) {
    wchar_t self[MAX_PATH * 2]{};
    const DWORD length = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    if (length == 0 || length >= std::size(self)) {
        return false;
    }
    const std::wstring source(self, length);
    if (_wcsicmp(source.c_str(), dest.c_str()) == 0) {
        return true;  // Already running from the install directory.
    }
    return CopyFileW(source.c_str(), dest.c_str(), FALSE) != 0;
}

std::wstring Quoted(const std::wstring& path) {
    return L"\"" + path + L"\"";
}

}  // namespace

bool Install(HINSTANCE instance, const ProgressCallback& progress) {
    // Shell link creation needs COM on this (worker) thread.
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    struct ComGuard {
        HRESULT status;
        ~ComGuard() {
            if (SUCCEEDED(status)) {
                CoUninitialize();
            }
        }
    } comGuard{comInit};

    const auto report = [&](float value) {
        if (progress) {
            progress(std::clamp(value, 0.0F, 1.0F));
        }
    };

    const std::wstring dir = InstallDir();
    if (dir.empty() || !EnsureDirectory(dir)) {
        return false;
    }

    const std::wstring appExe = JoinPath(dir, kAppExeName);
    const std::wstring uninstallerExe = JoinPath(dir, kUninstallExeName);

    // Payload copy dominates the bar; the remaining steps share the tail.
    if (!WritePayload(appExe, 0.80F, report)) {
        return false;
    }

    const int tailSteps = 4;
    int tailDone = 0;
    const auto tail = [&]() {
        ++tailDone;
        report(0.80F + 0.20F * (static_cast<float>(tailDone) / tailSteps));
    };

    CopySelf(uninstallerExe);
    tail();

    // Only a Start Menu shortcut is created; the desktop stays clean.
    const std::wstring startMenuDir = KnownFolder(FOLDERID_StartMenu);
    bool shortcutsOk = true;
    if (!startMenuDir.empty()) {
        shortcutsOk &= CreateShortcut(JoinPath(JoinPath(startMenuDir, L"Programs"), kShortcutName),
                                      appExe, dir);
    }
    tail();

    // Start with Windows: same Run value the app's tray menu manages, plus the
    // app's own preference flag so it does not remove the entry on next launch.
    SetRegistryString(kRunKeyPath, kRunValueName, Quoted(appExe));
    SetRegistryDword(kSettingsKeyPath, kStartAtLogonValue, 1);
    tail();

    // Uninstall registration. The uninstaller is the setup exe copied into the
    // install dir, invoked with /uninstall.
    SetRegistryString(kUninstallKeyPath, L"DisplayName", kProductName);
    SetRegistryString(kUninstallKeyPath, L"DisplayVersion", kVersion);
    SetRegistryString(kUninstallKeyPath, L"Publisher", kPublisher);
    SetRegistryString(kUninstallKeyPath, L"InstallLocation", Quoted(dir));
    SetRegistryString(kUninstallKeyPath, L"DisplayIcon", appExe);
    SetRegistryString(kUninstallKeyPath, L"UninstallString",
                      Quoted(uninstallerExe) + L" /uninstall");
    SetRegistryDword(kUninstallKeyPath, L"NoModify", 1);
    SetRegistryDword(kUninstallKeyPath, L"NoRepair", 1);
    tail();

    report(1.0F);
    return shortcutsOk;
}

void Uninstall(const ProgressCallback& progress) {
    // Make sure no console is attached to this process or inherited by the
    // helper processes below; the splash window is the only UI.
    FreeConsole();
    const auto report = [&](float value) {
        if (progress) {
            progress(std::clamp(value, 0.0F, 1.0F));
        }
    };

    // A running segah.exe would keep its image locked; stop it first.
    STARTUPINFOW killStartup{};
    killStartup.cb = sizeof(killStartup);
    killStartup.dwFlags = STARTF_USESHOWWINDOW;
    killStartup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION killProcess{};
    wchar_t killCommand[] = L"taskkill /f /im umi-calendar.exe";
    if (CreateProcessW(nullptr, killCommand, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                       nullptr, &killStartup, &killProcess)) {
        WaitForSingleObject(killProcess.hProcess, 5000);
        CloseHandle(killProcess.hThread);
        CloseHandle(killProcess.hProcess);
    }
    report(0.15F);

    const std::wstring dir = InstallDir();
    const std::wstring appExe = JoinPath(dir, kAppExeName);

    const std::wstring desktopDir = KnownFolder(FOLDERID_Desktop);
    const std::wstring startMenuDir = KnownFolder(FOLDERID_StartMenu);
    if (!desktopDir.empty()) {
        DeleteFileW(JoinPath(desktopDir, kShortcutName).c_str());
    }
    if (!startMenuDir.empty()) {
        DeleteFileW(JoinPath(JoinPath(startMenuDir, L"Programs"), kShortcutName).c_str());
    }
    report(0.35F);

    DeleteRegistryValue(kRunKeyPath, kRunValueName);
    DeleteRegistryKey(kSettingsKeyPath);
    DeleteRegistryKey(kUninstallKeyPath);
    report(0.55F);

    // The running image cannot delete itself, so hand the job to a hidden cmd
    // that waits a moment and then removes the uninstaller. The original
    // setup.exe the user downloaded is left untouched.
    wchar_t self[MAX_PATH * 2]{};
    const DWORD selfLength = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    // ping -n 5 waits ~4 seconds: long enough for the splash fade-out and
    // process exit, so the running image is unlocked before del executes.
    std::wstring command = L"cmd.exe /c ping 127.0.0.1 -n 5 >nul & del /f /q \"";
    if (selfLength > 0 && selfLength < std::size(self)) {
        command += std::wstring(self, selfLength);
    }
    command += L"\"";
    if (!dir.empty()) {
        command += L" & rd /s /q \"" + dir + L"\"";
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> commandLine(command.begin(), command.end());
    commandLine.push_back(L'\0');
    if (CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    report(0.75F);

    // Everything else can go now; failures are fine (files may be locked).
    DeleteFileW(appExe.c_str());
    report(0.9F);
    RemoveDirectoryW(dir.c_str());
    report(1.0F);
}

}  // namespace segah::setup
