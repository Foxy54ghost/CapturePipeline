// CapturePipeline - window_enum.cpp
// Implémentation de l'énumération des fenêtres Windows capturables

#include "window_enum.h"
#include <dwmapi.h>
#include <cwctype>

namespace CapturePipeline {

namespace {

    // Garde seulement les vraies fenêtres d'applications,
    // comme la liste de Alt+Tab.
    bool IsCapturable(HWND hwnd)
    {
        if (!IsWindowVisible(hwnd)) {
            return false;
        }

        // Fenêtre bureau ("Program Manager").
        if (hwnd == GetShellWindow()) {
            return false;
        }

        // Fenêtres enfants ou possédées par une autre (popups, menus).
        if (GetAncestor(hwnd, GA_ROOT) != hwnd || GetWindow(hwnd, GW_OWNER) != nullptr) {
            return false;
        }

        // Fenêtres outils : overlays, barres flottantes (ex. NVIDIA Overlay).
        LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (exStyle & WS_EX_TOOLWINDOW) {
            return false;
        }

        // Fenêtres "cachées" par Windows (applis UWP en arrière-plan,
        // ex. "Expérience d'entrée Windows").
        DWORD cloaked = 0;
        DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (cloaked != 0) {
            return false;
        }

        // Nos propres fenêtres (console, sélecteur...).
        DWORD processId = 0;
        GetWindowThreadProcessId(hwnd, &processId);
        if (processId == GetCurrentProcessId()) {
            return false;
        }

        RECT rect = {};
        if (!GetWindowRect(hwnd, &rect)) {
            return false;
        }
        return (rect.right - rect.left) > 0 && (rect.bottom - rect.top) > 0;
    }

    BOOL CALLBACK EnumWindowCallback(HWND hwnd, LPARAM lParam)
    {
        auto* windows = reinterpret_cast<std::vector<CapturableWindow>*>(lParam);

        if (!IsCapturable(hwnd)) {
            return TRUE;
        }

        wchar_t titleBuffer[256] = {};
        int titleLen = GetWindowTextW(hwnd, titleBuffer, 256);
        if (titleLen == 0) {
            return TRUE;
        }

        windows->push_back({ hwnd, std::wstring(titleBuffer, titleLen) });
        return TRUE;
    }

    void ToLower(std::wstring& str)
    {
        for (auto& c : str) {
            c = static_cast<wchar_t>(towlower(c));
        }
    }

} // namespace anonyme interne

std::vector<CapturableWindow> EnumCapturableWindows()
{
    std::vector<CapturableWindow> windows;
    EnumWindows(EnumWindowCallback, reinterpret_cast<LPARAM>(&windows));
    return windows;
}

HWND FindWindowByTitleSubstring(const std::wstring& substring)
{
    auto windows = EnumCapturableWindows();

    std::wstring subLower = substring;
    ToLower(subLower);

    for (auto& window : windows) {
        std::wstring titleLower = window.title;
        ToLower(titleLower);

        if (titleLower.find(subLower) != std::wstring::npos) {
            return window.hwnd;
        }
    }

    return nullptr;
}

} // namespace CapturePipeline
