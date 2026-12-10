#pragma once
#include <windows.h>

namespace CapturePipeline {

// Ouvre une fenêtre avec la liste des fenêtres capturables.
// Renvoie la fenêtre choisie, ou nullptr si l'utilisateur ferme sans choisir.
HWND PickWindowToCapture(HINSTANCE hInstance);

} // namespace CapturePipeline
