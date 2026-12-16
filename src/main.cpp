#include "assets.h"
#include "browser_window.h"
#include "lynxion_pages.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

#include <string>

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int nCmdShow) {
    OleInitialize(nullptr);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    lynxion::assets().initialize();

    std::string initialUrl;
    int uiThemeOverride = -1;
    bool incognito = false;
    std::wstring customDataDir;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) {
            if (!argv[i]) continue;
            std::wstring arg = argv[i];
            if (arg == L"--light-ui") {
                uiThemeOverride = 1;
            } else if (arg == L"--dark-ui") {
                uiThemeOverride = 0;
            } else if (arg == L"--incognito") {
                incognito = true;
            } else if (arg.rfind(L"--data-dir=", 0) == 0) {
                customDataDir = arg.substr(11);
            } else if (arg.rfind(L"--user-data-dir=", 0) == 0) {
                customDataDir = arg.substr(16);
            } else if (initialUrl.empty() && !arg.empty() && arg[0] != L'-') {
                lynxion::BrowserSettings tmpSettings;
                initialUrl = lynxion::resolveOmniboxInput(arg, tmpSettings);
            }
        }
        LocalFree(argv);
    }

    {
        lynxion::BrowserWindow window(hInstance);
        if (!window.create(nCmdShow, initialUrl, uiThemeOverride, customDataDir, incognito)) {
            OleUninitialize();
            return 1;
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (window.handleGlobalKey(msg)) {
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    OleUninitialize();
    return 0;
}
