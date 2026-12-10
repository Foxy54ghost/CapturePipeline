// CapturePipeline - main.cpp
// Entrée de l'application Win32 avec boucle de rendu Direct3D 11 + capture WGC

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winuser.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <cmath>
#include <cstdio>
#include <winrt/base.h>
#include "renderer.h"
#include "window_enum.h"
#include "capture.h"
#include "window_picker.h"
#include "display_modes.h"
#include "cursor_control.h"
#include "game_settings.h"

// Style Windows moderne pour les boutons et la liste.
#pragma comment(linker, "\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace CapturePipeline;

namespace {

// Le renderer est créé après la fenêtre : WndProc le retrouve ici.
Renderer* g_renderer = nullptr;

// Changement de mode d'affichage (fenêtré, plein écran, overlay).
DisplayModes* g_displayModes = nullptr;

// La fenêtre capturée (le jeu).
HWND g_targetWindow = nullptr;

// Réglages enregistrés du jeu capturé.
GameSettingsStore* g_settingsStore = nullptr;

// Mis à true quand le titre doit être réécrit tout de suite.
bool g_titleDirty = true;

// Identifiant du raccourci global Ctrl+Alt+S.
constexpr int kOverlayHotkeyId = 1;

// Enregistre les réglages actuels pour le jeu capturé.
void SaveGameSettings()
{
    if (!g_settingsStore || !g_renderer || !g_displayModes) {
        return;
    }
    GameSettings settings;
    settings.scalingMode = g_renderer->GetMode();
    settings.sharpness = g_renderer->GetSharpness();
    settings.displayMode = g_displayModes->Get();
    settings.frameGeneration = g_renderer->GetFrameGenerationFactor();
    g_settingsStore->Save(settings);
}

// Passe en overlay par-dessus le jeu.
void EnterOverlay()
{
    // Si le jeu est réduit dans la barre des tâches, on le rouvre.
    if (IsIconic(g_targetWindow)) {
        ShowWindow(g_targetWindow, SW_RESTORE);
    }
    g_displayModes->SetOverlay(g_targetWindow);

    // On rend le clavier au jeu. Windows l'autorise ici parce
    // qu'on vient de recevoir un raccourci clavier (ou, au démarrage,
    // parce que notre fenêtre est au premier plan).
    SetForegroundWindow(g_targetWindow);
}

// Ctrl+Alt+S : active ou coupe l'overlay.
// En overlay, notre fenêtre ne reçoit plus le clavier (il va au jeu),
// donc on passe par un raccourci global, qui marche partout.
void ToggleOverlay(HWND hwnd)
{
    if (g_displayModes->Get() == DisplayMode::Overlay) {
        g_displayModes->SetWindowed();
        SetForegroundWindow(hwnd);
    }
    else {
        EnterOverlay();
    }
    SaveGameSettings();
    g_titleDirty = true;
}

void OnKeyDown(HWND hwnd, WPARAM key)
{
    if (!g_renderer) {
        return;
    }

    switch (key) {
    case VK_F1:
        g_renderer->SetMode(ScalingMode::Bilinear);
        break;
    case VK_F2:
        g_renderer->SetMode(ScalingMode::BilinearCas);
        break;
    case VK_F3:
        g_renderer->SetMode(ScalingMode::Fsr);
        break;
    case VK_F4:
        g_renderer->SetMode(ScalingMode::Nis);
        break;
    case VK_F5:
        // Coupée -> x2 -> x3 -> coupée.
        g_renderer->SetFrameGenerationFactor(
            g_renderer->GetFrameGenerationFactor() >= 3 ? 1 : g_renderer->GetFrameGenerationFactor() + 1);
        break;
    case VK_ADD:
    case VK_OEM_PLUS:
        g_renderer->SetSharpness(g_renderer->GetSharpness() + 0.1f);
        break;
    case VK_SUBTRACT:
    case VK_OEM_MINUS:
        g_renderer->SetSharpness(g_renderer->GetSharpness() - 0.1f);
        break;
    case VK_F11:
        if (g_displayModes->Get() == DisplayMode::Fullscreen) {
            g_displayModes->SetWindowed();
        }
        else {
            g_displayModes->SetFullscreen();
        }
        break;
    case VK_ESCAPE:
        g_displayModes->SetWindowed();
        break;
    default:
        return;
    }
    SaveGameSettings();
    g_titleDirty = true;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
    case WM_SIZE:
        if (g_renderer) {
            g_renderer->Resize(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;

    case WM_KEYDOWN:
        OnKeyDown(hwnd, wParam);
        return 0;

    case WM_HOTKEY:
        if (wParam == kOverlayHotkeyId && g_displayModes) {
            ToggleOverlay(hwnd);
        }
        return 0;

    case WM_DESTROY:
        UnregisterHotKey(hwnd, kOverlayHotkeyId);
        // Sans ça, fermer la fenêtre ne termine pas la boucle principale.
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// Fréquence de l'écran où se trouve la fenêtre, en Hz (60 si inconnue).
int GetRefreshRate(HWND hwnd)
{
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info)) {
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
            mode.dmDisplayFrequency > 1) {
            return static_cast<int>(mode.dmDisplayFrequency);
        }
    }
    return 60;
}

// Temps actuel en millisecondes, précis (pour mesurer l'écart entre images).
double NowMs()
{
    static LARGE_INTEGER frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return counter.QuadPart * 1000.0 / frequency.QuadPart;
}

} // namespace anonyme interne

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    (void)hPrevInstance;
    (void)lpCmdLine;

    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    // Texte net sur les écrans avec zoom (125 %, 150 %...).
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    HWND targetWindow = nullptr;

    if (argc <= 1) {
        // Lancement normal (double-clic) : fenêtre de choix.
        if (argv) {
            LocalFree(argv);
        }

        targetWindow = PickWindowToCapture(hInstance);
        if (!targetWindow) {
            return 0; // fermé sans choisir
        }
    }
    else {
        // Lancement en ligne de commande : CapturePipeline.exe notepad
        std::wstring searchTerm = argv[1];
        targetWindow = FindWindowByTitleSubstring(searchTerm);

        if (argv) {
            LocalFree(argv);
        }

        if (!targetWindow) {
            MessageBoxW(nullptr, L"Aucune fenêtre correspondante trouvée.",
                        L"CapturePipeline - Erreur", MB_OK | MB_ICONERROR);
            return -1;
        }
    }

    wchar_t targetTitle[256] = {};
    GetWindowTextW(targetWindow, targetTitle, 256);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hInstance = hInstance;
    wc.lpszClassName = L"CapturePipeline";

    if (!RegisterClassExW(&wc)) {
        return -1;
    }

    wchar_t title[640] = {};
    swprintf_s(title, L"CapturePipeline - %s", targetTitle);

    // 1280 x 720 à 100 %, agrandi selon le zoom de l'écran.
    UINT dpi = GetDpiForSystem();
    RECT rect = { 100, 100, 100 + MulDiv(1280, dpi, 96), 100 + MulDiv(720, dpi, 96) };
    AdjustWindowRectExForDpi(&rect, DisplayModes::kWindowedStyle, FALSE, 0, dpi);

    HWND hwnd = CreateWindowW(
        L"CapturePipeline",
        title,
        DisplayModes::kWindowedStyle,
        rect.left, rect.top,
        rect.right - rect.left,
        rect.bottom - rect.top,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );

    if (!hwnd) {
        return -1;
    }

    ShowWindow(hwnd, nShowCmd);
    UpdateWindow(hwnd);

    DisplayModes displayModes(hwnd);
    g_displayModes = &displayModes;
    g_targetWindow = targetWindow;

    // Raccourci global : marche même quand le jeu a le clavier.
    // Échoue si un autre programme l'utilise déjà (ex. Lossless Scaling).
    if (!RegisterHotKey(hwnd, kOverlayHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'S')) {
        MessageBoxW(hwnd, L"Le raccourci Ctrl+Alt+S est déjà utilisé par un autre programme "
                    L"(Lossless Scaling ?).\nLe mode overlay ne sera pas disponible.",
                    L"CapturePipeline - Avertissement", MB_OK | MB_ICONWARNING);
    }

    RECT clientRect = {};
    GetClientRect(hwnd, &clientRect);
    Renderer renderer(hwnd, clientRect.right - clientRect.left, clientRect.bottom - clientRect.top);
    g_renderer = &renderer;

    // Réglages enregistrés pour ce jeu (s'il y en a).
    GameSettingsStore settingsStore(targetWindow);
    GameSettings settings;
    if (settingsStore.Load(settings)) {
        renderer.SetMode(settings.scalingMode);
        renderer.SetSharpness(settings.sharpness);
        renderer.SetFrameGenerationFactor(settings.frameGeneration);
        if (settings.displayMode == DisplayMode::Fullscreen) {
            displayModes.SetFullscreen();
        }
        else if (settings.displayMode == DisplayMode::Overlay) {
            EnterOverlay();
        }
    }
    g_settingsStore = &settingsStore;

    CaptureSystem capture(targetWindow, renderer.GetDevice());
    bool captureStarted = capture.Start();

    if (!captureStarted) {
        MessageBoxW(hwnd, L"Échec du démarrage de la capture. "
                    L"L'application continue avec le fond bleu uniquement.",
                    L"CapturePipeline - Avertissement", MB_OK | MB_ICONWARNING);
    }

    CursorControl cursorControl;

    MSG msg = {};
    int framesThisSecond = 0;
    int capturedFps = 0;
    int shownThisSecond = 0;   // images générées
    int shownFps = 0;
    int refreshRate = GetRefreshRate(hwnd);
    // Rythme de la génération d'images (voir plus bas).
    double captureMs = NowMs();      // arrivée de la dernière image capturée
    double avgIntervalMs = 0.0;      // écart moyen entre deux images capturées
    int slots = 1;                   // images à afficher par image capturée
    bool generationReady = false;    // mouvement prêt pour la paire actuelle
    int shownSlot = 0;               // dernière image créée pour cette paire
    ULONGLONG lastSecond = GetTickCount64();

    while (true) {
        if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        } else {
            // Le jeu a été fermé : on s'arrête aussi.
            // Sinon l'overlay resterait affiché par-dessus tout.
            if (!IsWindow(targetWindow)) {
                DestroyWindow(hwnd);
                continue;
            }

            // Souris : seulement en overlay ET quand le jeu a le focus.
            // Si on fait Alt+Tab vers une autre appli, la souris est libérée.
            bool overlayActive = displayModes.Get() == DisplayMode::Overlay &&
                                 GetForegroundWindow() == targetWindow;
            cursorControl.Update(overlayActive, targetWindow);

            // En overlay, le vrai curseur est caché : on le dessine nous-mêmes
            // par-dessus l'image agrandie, à la bonne place. (On ne compte pas
            // sur la capture : quand le curseur est caché, elle ne le montre pas.)
            // En mode fenêtré, il ferait doublon avec le vrai.
            HCURSOR cursor = nullptr;
            int cursorX = 0;
            int cursorY = 0;
            if (displayModes.Get() == DisplayMode::Overlay) {
                CURSORINFO cursorInfo = { sizeof(CURSORINFO) };
                RECT frameBounds = {};
                // L'image capturée couvre exactement ce rectangle de la fenêtre du jeu.
                if (GetCursorInfo(&cursorInfo) &&
                    SUCCEEDED(DwmGetWindowAttribute(targetWindow, DWMWA_EXTENDED_FRAME_BOUNDS,
                                                    &frameBounds, sizeof(frameBounds)))) {
                    cursor = cursorInfo.hCursor; // nullptr si le jeu cache la souris
                    cursorX = cursorInfo.ptScreenPos.x - frameBounds.left;
                    cursorY = cursorInfo.ptScreenPos.y - frameBounds.top;
                }
            }
            renderer.SetCursor(cursor, cursorX, cursorY);

            // Nouvelle image ? On la copie. Sinon on réaffiche la précédente.
            CapturedFrame frame;
            if (captureStarted && capture.TakeLatestFrame(frame)) {
                renderer.UpdateSource(frame.texture.Get(), frame.width, frame.height);
                framesThisSecond++;

                // Écart moyen entre deux images du jeu (lissé, pour ne pas
                // sauter à chaque image un peu en retard). Au-delà de 250 ms
                // (jeu en pause...), on ne compte pas.
                double nowMs = NowMs();
                double intervalMs = nowMs - captureMs;
                intervalMs = (intervalMs < 250.0) ? intervalMs : 250.0;
                captureMs = nowMs;
                avgIntervalMs = (avgIntervalMs <= 0.0) ? intervalMs
                                                       : avgIntervalMs * 0.8 + intervalMs * 0.2;

                // En xN, chaque image capturée est remplacée par N images
                // affichées. Chacune doit rester au moins une synchro
                // verticale à l'écran : si le jeu va trop vite pour xN,
                // on fait moins d'images.
                double refreshMs = 1000.0 / refreshRate;
                slots = renderer.GetFrameGenerationFactor();
                while (slots >= 2 && avgIntervalMs < (slots - 0.25) * refreshMs) {
                    slots--;
                }
                generationReady = slots >= 2 && renderer.PrepareGeneration();
                shownSlot = 0;
            }

            // Une fois par seconde : nombre d'images capturées.
            ULONGLONG now = GetTickCount64();
            if (now - lastSecond >= 1000) {
                capturedFps = framesThisSecond;
                framesThisSecond = 0;
                // Images différentes affichées = capturées + générées.
                shownFps = capturedFps + shownThisSecond;
                shownThisSecond = 0;
                refreshRate = GetRefreshRate(hwnd); // la fenêtre a pu changer d'écran
                lastSecond = now;
                g_titleDirty = true;
            }

            if (g_titleDirty) {
                g_titleDirty = false;
                wchar_t fgText[64] = L"";
                if (renderer.GetFrameGenerationFactor() >= 2) {
                    swprintf_s(fgText, L" | Génération x%d : %d img/s affichées",
                               renderer.GetFrameGenerationFactor(), shownFps);
                }
                swprintf_s(title, L"%s | %s | Netteté %d %% | %d img/s%s"
                                  L"   [F1-F4 mode, +/- netteté, F5 génération, F11 plein écran, Ctrl+Alt+S overlay]",
                           targetTitle, renderer.GetModeName(),
                           static_cast<int>(std::lround(renderer.GetSharpness() * 100.0f)),
                           capturedFps, fgText);
                SetWindowTextW(hwnd, title);
            }

            // Génération d'images : entre deux images du jeu, on répartit
            // les images affichées régulièrement dans le temps. En x3 avec
            // 50 ms entre deux images du jeu : l'image à 1/3 pendant
            // ~17 ms, puis celle à 2/3 pendant ~17 ms, puis la vraie.
            // (Avant, elles partaient d'un coup, puis la vraie restait
            // affichée tout le reste du temps : moins fluide.)
            int slot = slots;
            if (generationReady) {
                double phase = (NowMs() - captureMs) / (avgIntervalMs / slots);
                slot = 1 + static_cast<int>(phase);
            }

            // Chaque Render fait un Present (attend la synchro verticale).
            if (generationReady && slot < slots) {
                if (slot != shownSlot) {
                    renderer.RenderGeneratedAt(static_cast<float>(slot) / slots);
                    shownSlot = slot;
                    shownThisSecond++;
                }
                else {
                    renderer.RenderLastGenerated();
                }
            }
            else {
                renderer.Render();
            }
        }
    }

    g_settingsStore = nullptr;
    g_displayModes = nullptr;
    g_renderer = nullptr;
    return static_cast<int>(msg.wParam);
}