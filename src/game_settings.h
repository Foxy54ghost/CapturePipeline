#pragma once
#include <windows.h>
#include <string>
#include "renderer.h"
#include "display_modes.h"

namespace CapturePipeline {

// Les réglages qu'on retient pour un jeu.
struct GameSettings {
    ScalingMode scalingMode = ScalingMode::Fsr;
    float sharpness = 0.5f;
    DisplayMode displayMode = DisplayMode::Windowed;
    int frameGeneration = 1; // 1 = coupée, 2 = x2, 3 = x3
};

// Réglages enregistrés par jeu, dans CapturePipeline.ini à côté de l'exe.
// Un jeu est reconnu par le nom de son .exe (ex. "eldenring.exe"),
// qui ne change pas d'une partie à l'autre, contrairement au titre.
class GameSettingsStore {
public:
    // 'target' : la fenêtre du jeu capturé.
    explicit GameSettingsStore(HWND target);

    // Nom du jeu (son .exe), ou vide si on n'a pas pu le trouver.
    const std::wstring& GetGameName() const { return m_section; }

    // Lit les réglages du jeu. Renvoie false si le jeu n'a encore
    // rien d'enregistré ('settings' garde alors les valeurs par défaut).
    bool Load(GameSettings& settings) const;

    // Enregistre les réglages du jeu (écrase les précédents).
    void Save(const GameSettings& settings) const;

private:
    std::wstring m_iniPath;
    std::wstring m_section;
};

} // namespace CapturePipeline
