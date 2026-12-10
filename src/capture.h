#pragma once

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <mutex>

namespace CapturePipeline {

// Une image capturée, prête à être copiée par le renderer.
// Tant que 'frame' est vivant, WGC ne réutilise pas sa texture.
struct CapturedFrame {
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{ nullptr };
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    UINT width = 0;   // taille utile (ContentSize), peut être < taille de la texture
    UINT height = 0;
};

class CaptureSystem {
public:
    CaptureSystem(HWND hwndTarget, ID3D11Device* device);
    ~CaptureSystem();

    bool Start();
    void Stop();

    // Récupère la dernière image arrivée depuis l'appel précédent.
    // Renvoie false s'il n'y a pas de nouvelle image.
    // A appeler depuis le thread de rendu uniquement.
    bool TakeLatestFrame(CapturedFrame& out);

    // Dessine (ou non) le curseur de la souris dans les images capturées.
    void SetCursorCaptureEnabled(bool enabled);

private:
    void OnFrameArrived(
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& sender,
        winrt::Windows::Foundation::IInspectable const& args);

    HWND m_hwndTarget;
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;

    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_winrtDevice{ nullptr };
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{ nullptr };
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_framePool{ nullptr };
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{ nullptr };
    winrt::Windows::Graphics::SizeInt32 m_poolSize{};

    // Dernière image reçue, protégée par m_mutex (le callback WGC tourne
    // sur un autre thread que la boucle de rendu).
    std::mutex m_mutex;
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame m_latestFrame{ nullptr };

    bool m_started = false;
};

} // namespace CapturePipeline
