#pragma once
#include <windows.h>
#include <vector>
#include <string>

namespace CapturePipeline {

struct CapturableWindow {
    HWND hwnd;
    std::wstring title;
};

std::vector<CapturableWindow> EnumCapturableWindows();
HWND FindWindowByTitleSubstring(const std::wstring& substring);

} // namespace CapturePipeline