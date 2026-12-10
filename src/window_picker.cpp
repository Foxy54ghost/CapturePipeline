// CapturePipeline - window_picker.cpp
// Fenêtre de choix : liste des fenêtres + boutons "Actualiser" et "Capturer".
// Faite en Win32 pur, en attendant l'UI WPF.

#include "window_picker.h"
#include "window_enum.h"
#include <vector>

namespace CapturePipeline {

namespace {

constexpr wchar_t kClassName[] = L"CapturePipelinePicker";

enum ControlId {
    IdLabel = 100,
    IdList,
    IdRefresh,
    IdCapture,
};

struct PickerState {
    std::vector<CapturableWindow> windows;
    HWND label = nullptr;
    HWND list = nullptr;
    HWND refreshButton = nullptr;
    HWND captureButton = nullptr;
    HFONT font = nullptr;
    HWND result = nullptr;
    bool done = false;
};

// Convertit une taille "à 100 %" en pixels réels selon le zoom de l'écran.
int Scale(int value, UINT dpi)
{
    return MulDiv(value, static_cast<int>(dpi), 96);
}

// Police Windows standard (Segoe UI), à la bonne taille pour ce DPI.
void UpdateFont(PickerState& state, UINT dpi)
{
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    metrics.lfMessageFont.lfHeight = -MulDiv(11, static_cast<int>(dpi), 72);

    HFONT newFont = CreateFontIndirectW(&metrics.lfMessageFont);
    for (HWND control : { state.label, state.list, state.refreshButton, state.captureButton }) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(newFont), TRUE);
    }

    if (state.font) {
        DeleteObject(state.font);
    }
    state.font = newFont;
}

void RefreshList(PickerState& state)
{
    state.windows = EnumCapturableWindows();

    SendMessageW(state.list, LB_RESETCONTENT, 0, 0);
    for (const auto& w : state.windows) {
        SendMessageW(state.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(w.title.c_str()));
    }
    if (!state.windows.empty()) {
        SendMessageW(state.list, LB_SETCURSEL, 0, 0);
    }
}

void Layout(HWND hwnd, PickerState& state)
{
    UINT dpi = GetDpiForWindow(hwnd);
    RECT client = {};
    GetClientRect(hwnd, &client);

    const int margin = Scale(14, dpi);
    const int labelHeight = Scale(24, dpi);
    const int buttonWidth = Scale(120, dpi);
    const int buttonHeight = Scale(34, dpi);
    const int width = client.right - 2 * margin;

    int y = margin;
    MoveWindow(state.label, margin, y, width, labelHeight, TRUE);
    y += labelHeight + Scale(6, dpi);

    int listHeight = client.bottom - y - buttonHeight - 2 * margin;
    MoveWindow(state.list, margin, y, width, listHeight, TRUE);

    int buttonY = client.bottom - margin - buttonHeight;
    MoveWindow(state.refreshButton, margin, buttonY, buttonWidth, buttonHeight, TRUE);
    MoveWindow(state.captureButton, client.right - margin - buttonWidth, buttonY,
               buttonWidth, buttonHeight, TRUE);
}

// Valide la ligne sélectionnée et ferme la fenêtre.
void ConfirmSelection(HWND hwnd, PickerState& state)
{
    LRESULT index = SendMessageW(state.list, LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || static_cast<size_t>(index) >= state.windows.size()) {
        MessageBeep(MB_ICONWARNING);
        return;
    }

    HWND target = state.windows[index].hwnd;
    if (!IsWindow(target)) {
        // La fenêtre a été fermée entre-temps.
        MessageBoxW(hwnd, L"Cette fenêtre n'existe plus. La liste va être actualisée.",
                    L"CapturePipeline", MB_OK | MB_ICONWARNING);
        RefreshList(state);
        return;
    }

    state.result = target;
    DestroyWindow(hwnd);
}

LRESULT CALLBACK PickerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<PickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (message) {
    case WM_CREATE: {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = static_cast<PickerState*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

        HINSTANCE instance = create->hInstance;
        state->label = CreateWindowW(L"STATIC", L"Choisis la fenêtre à agrandir :",
                                     WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                     reinterpret_cast<HMENU>(IdLabel), instance, nullptr);
        state->list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP |
                                      LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                      0, 0, 0, 0, hwnd,
                                      reinterpret_cast<HMENU>(IdList), instance, nullptr);
        state->refreshButton = CreateWindowW(L"BUTTON", L"Actualiser",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0, 0, 0, 0, hwnd,
                                             reinterpret_cast<HMENU>(IdRefresh), instance, nullptr);
        state->captureButton = CreateWindowW(L"BUTTON", L"Capturer",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                             0, 0, 0, 0, hwnd,
                                             reinterpret_cast<HMENU>(IdCapture), instance, nullptr);

        UpdateFont(*state, GetDpiForWindow(hwnd));
        RefreshList(*state);
        Layout(hwnd, *state);
        SetFocus(state->list);
        return 0;
    }

    case WM_SIZE:
        if (state) {
            Layout(hwnd, *state);
        }
        return 0;

    case WM_DPICHANGED: {
        // L'utilisateur a déplacé la fenêtre sur un écran avec un autre zoom.
        auto* suggested = reinterpret_cast<RECT*>(lParam);
        UpdateFont(*state, HIWORD(wParam));
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        UINT dpi = GetDpiForWindow(hwnd);
        info->ptMinTrackSize.x = Scale(360, dpi);
        info->ptMinTrackSize.y = Scale(260, dpi);
        return 0;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IdRefresh:
            RefreshList(*state);
            return 0;
        case IdCapture:
        case IDOK: // touche Entrée
            ConfirmSelection(hwnd, *state);
            return 0;
        case IDCANCEL: // touche Echap
            DestroyWindow(hwnd);
            return 0;
        case IdList:
            if (HIWORD(wParam) == LBN_DBLCLK) {
                ConfirmSelection(hwnd, *state);
            }
            return 0;
        }
        break;

    case WM_DESTROY:
        if (state) {
            state->done = true;
        }
        return 0;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace anonyme interne

HWND PickWindowToCapture(HINSTANCE hInstance)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PickerProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    PickerState state;

    UINT dpi = GetDpiForSystem();
    int width = Scale(520, dpi);
    int height = Scale(440, dpi);

    // Centrée sur l'écran principal.
    int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    HWND hwnd = CreateWindowExW(0, kClassName, L"CapturePipeline - Choisir une fenêtre",
                                WS_OVERLAPPEDWINDOW, x, y, width, height,
                                nullptr, nullptr, hInstance, &state);
    if (!hwnd) {
        return nullptr;
    }

    ShowWindow(hwnd, SW_SHOW);

    // Boucle de messages locale : on reste ici jusqu'à la fermeture.
    // IsDialogMessage gère Tab, Entrée et Echap comme dans une boîte de dialogue.
    MSG msg = {};
    while (!state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (state.font) {
        DeleteObject(state.font);
    }
    return state.result;
}

} // namespace CapturePipeline
