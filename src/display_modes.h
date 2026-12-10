#pragma once
#include <windows.h>

namespace CapturePipeline {

// Les façons d'afficher notre fenêtre.
enum class DisplayMode {
    Windowed,    // fenêtre normale, avec bordure
    Fullscreen,  // plein écran sans bordure (pour regarder)
    Overlay,     // plein écran par-dessus le jeu, les clics passent à travers
};

// Passe la fenêtre d'un mode à l'autre, et se souvient de la position
// en mode fenêtré pour pouvoir y revenir.
class DisplayModes {
public:
    explicit DisplayModes(HWND hwnd) : m_hwnd(hwnd) {}

    DisplayMode Get() const { return m_mode; }

    void SetWindowed();
    void SetFullscreen();

    // Couvre l'écran où se trouve 'target', reste au-dessus de tout,
    // et laisse passer les clics. 'target' garde le clavier.
    void SetOverlay(HWND target);

    // Style de la fenêtre en mode normal (à utiliser aussi à la création).
    static constexpr DWORD kWindowedStyle = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS;

private:
    void SaveWindowedPlacement();
    void CoverMonitor(HMONITOR monitor, HWND insertAfter);

    HWND m_hwnd;
    DisplayMode m_mode = DisplayMode::Windowed;
    WINDOWPLACEMENT m_windowedPlacement = { sizeof(WINDOWPLACEMENT) };
};

} // namespace CapturePipeline
