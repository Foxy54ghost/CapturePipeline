// CapturePipeline - game_settings.cpp
// Réglages enregistrés par jeu (fichier .ini).

#include "game_settings.h"
#include <cmath>
#include <cwctype>

namespace CapturePipeline {

namespace {

// Noms écrits dans le .ini. On écrit des noms plutôt que des numéros :
// le fichier reste lisible et l'ajout d'un mode ne décale rien.
struct ScalingModeName { ScalingMode mode; const wchar_t* name; };
constexpr ScalingModeName kScalingModeNames[] = {
    { ScalingMode::Bilinear,    L"bilinear" },
    { ScalingMode::BilinearCas, L"bilinear_cas" },
    { ScalingMode::Fsr,         L"fsr" },
    { ScalingMode::Nis,         L"nis" },
};

struct DisplayModeName { DisplayMode mode; const wchar_t* name; };
constexpr DisplayModeName kDisplayModeNames[] = {
    { DisplayMode::Windowed,   L"windowed" },
    { DisplayMode::Fullscreen, L"fullscreen" },
    { DisplayMode::Overlay,    L"overlay" },
};

// Nom du .exe qui possède la fenêtre, en minuscules. Vide en cas d'échec
// (par ex. un jeu lancé en administrateur alors que nous non).
std::wstring GetProcessExeName(HWND hwnd)
{
    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId == 0) {
        return {};
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) {
        return {};
    }

    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok) {
        return {};
    }

    std::wstring name = path;
    size_t slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        name = name.substr(slash + 1);
    }
    for (wchar_t& c : name) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return name;
}

// Chemin de CapturePipeline.ini, dans le même dossier que notre exe.
std::wstring GetIniPath()
{
    wchar_t path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }

    std::wstring iniPath = path;
    size_t slash = iniPath.find_last_of(L"\\/");
    iniPath = (slash == std::wstring::npos) ? std::wstring() : iniPath.substr(0, slash + 1);
    return iniPath + L"CapturePipeline.ini";
}

std::wstring ReadString(const std::wstring& ini, const std::wstring& section, const wchar_t* key)
{
    wchar_t value[64] = {};
    GetPrivateProfileStringW(section.c_str(), key, L"", value, 64, ini.c_str());
    return value;
}

} // namespace

GameSettingsStore::GameSettingsStore(HWND target)
    : m_iniPath(GetIniPath()), m_section(GetProcessExeName(target))
{
}

bool GameSettingsStore::Load(GameSettings& settings) const
{
    if (m_iniPath.empty() || m_section.empty()) {
        return false;
    }

    std::wstring scaling = ReadString(m_iniPath, m_section, L"scaling");
    if (scaling.empty()) {
        return false; // rien d'enregistré pour ce jeu
    }

    for (const auto& entry : kScalingModeNames) {
        if (scaling == entry.name) {
            settings.scalingMode = entry.mode;
        }
    }

    // Netteté en pourcentage entier : pas de souci de virgule/point.
    int sharpnessPercent = static_cast<int>(GetPrivateProfileIntW(
        m_section.c_str(), L"sharpness",
        static_cast<int>(std::lround(settings.sharpness * 100.0f)), m_iniPath.c_str()));
    settings.sharpness = static_cast<float>(sharpnessPercent) / 100.0f;

    std::wstring display = ReadString(m_iniPath, m_section, L"display");
    for (const auto& entry : kDisplayModeNames) {
        if (display == entry.name) {
            settings.displayMode = entry.mode;
        }
    }

    // framegen : 0 = coupée, 2 = x2, 3 = x3 (1 = x2, ancienne version).
    int framegen = static_cast<int>(GetPrivateProfileIntW(
        m_section.c_str(), L"framegen", 0, m_iniPath.c_str()));
    settings.frameGeneration = (framegen == 1) ? 2 : (framegen >= 2 && framegen <= 3) ? framegen : 1;
    return true;
}

void GameSettingsStore::Save(const GameSettings& settings) const
{
    if (m_iniPath.empty() || m_section.empty()) {
        return;
    }

    for (const auto& entry : kScalingModeNames) {
        if (entry.mode == settings.scalingMode) {
            WritePrivateProfileStringW(m_section.c_str(), L"scaling", entry.name, m_iniPath.c_str());
        }
    }

    std::wstring sharpness = std::to_wstring(std::lround(settings.sharpness * 100.0f));
    WritePrivateProfileStringW(m_section.c_str(), L"sharpness", sharpness.c_str(), m_iniPath.c_str());

    for (const auto& entry : kDisplayModeNames) {
        if (entry.mode == settings.displayMode) {
            WritePrivateProfileStringW(m_section.c_str(), L"display", entry.name, m_iniPath.c_str());
        }
    }

    std::wstring framegen = std::to_wstring(settings.frameGeneration >= 2 ? settings.frameGeneration : 0);
    WritePrivateProfileStringW(m_section.c_str(), L"framegen", framegen.c_str(), m_iniPath.c_str());
}

} // namespace CapturePipeline
