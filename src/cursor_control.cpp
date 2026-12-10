// CapturePipeline - cursor_control.cpp
// Curseur enfermé dans le jeu et caché en mode overlay.

#include "cursor_control.h"
#include <magnification.h>

namespace CapturePipeline {

CursorControl::CursorControl()
{
    // L'API "Magnification" (la loupe de Windows) est la seule façon
    // propre de cacher le curseur de tout le système.
    // Si notre programme plante, Windows le réaffiche tout seul.
    m_magInitialized = MagInitialize() != FALSE;
}

CursorControl::~CursorControl()
{
    Release();
    if (m_magInitialized) {
        MagUninitialize();
    }
}

void CursorControl::Release()
{
    if (!m_active) {
        return;
    }

    ClipCursor(nullptr);
    if (m_magInitialized) {
        MagShowSystemCursor(TRUE);
    }
    m_active = false;
}

void CursorControl::Update(bool active, HWND target)
{
    if (!active || !IsWindow(target)) {
        Release();
        return;
    }

    // Zone utile du jeu (sans la barre de titre), en coordonnées écran.
    RECT client = {};
    GetClientRect(target, &client);
    POINT topLeft = { client.left, client.top };
    POINT bottomRight = { client.right, client.bottom };
    ClientToScreen(target, &topLeft);
    ClientToScreen(target, &bottomRight);
    RECT clip = { topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };

    // Windows annule ClipCursor dans certains cas (changement de
    // fenêtre, verrouillage...) : on le remet à chaque image.
    ClipCursor(&clip);

    if (!m_active) {
        if (m_magInitialized) {
            MagShowSystemCursor(FALSE);
        }
        m_active = true;
    }
}

} // namespace CapturePipeline
