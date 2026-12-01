#include <windows.h>

#include <objbase.h>
#include <shellapi.h>

#include <cwchar>

#include "app_messages.hpp"
#include "clock_app.hpp"

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE previousInstance,
                    _In_ PWSTR commandLine,
                    _In_ int showCommand) {  // NOLINT(readability-non-const-parameter)
    UNREFERENCED_PARAMETER(previousInstance);
    UNREFERENCED_PARAMETER(commandLine);
    UNREFERENCED_PARAMETER(showCommand);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    bool revealOnStart = false;
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (arguments != nullptr) {
        for (int i = 1; i < argumentCount; ++i) {
            if (wcscmp(arguments[i], L"--after-install") == 0) {
                revealOnStart = true;
            }
        }
        LocalFree(static_cast<HLOCAL>(arguments));
    }

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE) {
        return 1;
    }

    HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, segah::kInstanceMutexName);
    if (instanceMutex == nullptr) {
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(instanceMutex);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 0;
    }

    bool initialized = false;
    int result = 1;
    {
        segah::ClockApp app(instance);
        if (revealOnStart) {
            app.SetRevealOnStart();
        }
        if (app.Initialize()) {
            initialized = true;
            result = app.Run();
        } else {
            MessageBoxW(nullptr, L"Umi Calendar could not start.",
                        L"Umi Calendar", MB_OK | MB_ICONERROR);
        }
    }

    CloseHandle(instanceMutex);
    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
    return initialized ? result : 1;
}
