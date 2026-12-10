#pragma once
#include <windows.h>

namespace CapturePipeline {

// Gère la souris en mode overlay, comme Lossless Scaling :
// - le vrai curseur reste enfermé dans la zone du jeu (les clics
//   tombent donc toujours dans le jeu) ;
// - le vrai curseur est caché : on ne voit que celui de l'image
//   capturée, agrandi avec le reste.
class CursorControl {
public:
    CursorControl();
    ~CursorControl();

    // A appeler à chaque image.
    // active = true : on enferme et on cache. false : on rend tout normal.
    void Update(bool active, HWND target);

private:
    void Release();

    bool m_magInitialized = false;
    bool m_active = false;
};

} // namespace CapturePipeline
