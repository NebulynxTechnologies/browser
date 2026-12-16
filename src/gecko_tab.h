#pragma once

#include <windows.h>

#include <string>

namespace lynxion {

// Detects installed Mozilla Gecko / Firefox runtime on Windows and provides
// Gecko compatibility injection + isolated Gecko profile execution support.
class GeckoRuntime {
public:
    static bool isInstalled();
    static std::wstring executablePath();
    static std::string runtimeSummary();
    static std::string userAgentString();
    static const char* geckoCompatScriptSource();
    static bool launchUrlInRuntime(const std::wstring& profileDir, const std::string& url);
};

} // namespace lynxion
