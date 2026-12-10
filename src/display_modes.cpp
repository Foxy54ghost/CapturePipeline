// CapturePipeline - display_modes.cpp
// Fenêtré, plein écran, et overlay (comme Lossless Scaling).

#include "display_modes.h"

namespace CapturePipeline {

void DisplayModes::SaveWindowedPlacement()
{
    // On ne retient la position que si on est en mode fenêtré :
    // sinon on retiendrait la taille plein écran.
    if (m_mode == DisplayMode::Windowed) {
        GetWindowPlacement(m_hwnd, &m_windowedPlacement);
    }
}

void DisplayModes::CoverMonitor(HMONITOR monitor, HWND insertAfter)
{
    MONITORINFO info = { sizeof(MONITORINFO) };
    GetMonitorInfoW(monitor, &info);

    SetWindowPos(m_hwnd, insertAfter,
                 info.rcMonitor.left, info.rcMonitor.top,
                 info.rcMonitor.right - info.rcMonitor.left,
                 info.rcMonitor.bottom - info.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
}

void DisplayModes::SetWindowed()
{
    if (m_mode == DisplayMode::Windowed) {
        return;
    }

    SetWindowLongPtrW(m_hwnd, GWL_STYLE, kWindowedStyle | WS_VISIBLE);
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, 0);
    SetWindowPlacement(m_hwnd, &m_windowedPlacement);

    // HWND_NOTOPMOST : on n'est plus "toujours au-dessus".
    SetWindowPos(m_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER);

    m_mode = DisplayMode::Windowed;
}

void DisplayModes::SetFullscreen()
{
    SaveWindowedPlacement();

    SetWindowLongPtrW(m_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, 0);
    CoverMonitor(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), HWND_NOTOPMOST);

    m_mode = DisplayMode::Fullscreen;
}

void DisplayModes::SetOverlay(HWND target)
{
    SaveWindowedPlacement();

    // WS_EX_LAYERED + WS_EX_TRANSPARENT : la souris "traverse" la fenêtre
    //   et clique sur ce qui est en dessous.
    // WS_EX_NOACTIVATE : cliquer ne nous donne jamais le focus.
    // WS_EX_TOOLWINDOW : pas de bouton dans la barre des tâches ni dans Alt+Tab.
    SetWindowLongPtrW(m_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE,
                      WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);

    // Une fenêtre "layered" est invisible tant qu'on ne lui donne pas
    // d'opacité. 255 = complètement opaque.
    SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);

    // Sur l'écran du jeu, et au-dessus de tout (HWND_TOPMOST).
    CoverMonitor(MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST), HWND_TOPMOST);

    m_mode = DisplayMode::Overlay;
}

} // namespace CapturePipeline
