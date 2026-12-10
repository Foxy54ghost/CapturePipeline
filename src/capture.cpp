// CapturePipeline - capture.cpp
// Implémentation de la capture d'écran via Windows.Graphics.Capture (WGC)

#include "capture.h"
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <dxgi1_2.h>
#include <cstdio>

using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

namespace CapturePipeline {

namespace {

IDirect3DDevice GetDirect3DDeviceFromD3D11Device(ID3D11Device* device)
{
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&dxgiDevice));
    if (FAILED(hr)) {
        return nullptr;
    }

    winrt::com_ptr<::IInspectable> inspectable;
    hr = CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.Get(), inspectable.put());
    if (FAILED(hr)) {
        return nullptr;
    }

    return inspectable.as<IDirect3DDevice>();
}

GraphicsCaptureItem CreateCaptureItemForWindow(HWND hwnd)
{
    auto interopFactory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    GraphicsCaptureItem item{ nullptr };
    winrt::check_hresult(interopFactory->CreateForWindow(
        hwnd,
        winrt::guid_of<GraphicsCaptureItem>(),
        winrt::put_abi(item)));
    return item;
}

Microsoft::WRL::ComPtr<ID3D11Texture2D> GetTextureFromSurface(IDirect3DSurface const& surface)
{
    auto access = surface.as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(&texture)));
    return texture;
}

} // namespace anonyme interne

CaptureSystem::CaptureSystem(HWND hwndTarget, ID3D11Device* device)
    : m_hwndTarget(hwndTarget)
{
    m_device = device;
}

CaptureSystem::~CaptureSystem()
{
    Stop();
}

bool CaptureSystem::Start()
{
    try {
        m_item = CreateCaptureItemForWindow(m_hwndTarget);

        m_winrtDevice = GetDirect3DDeviceFromD3D11Device(m_device.Get());
        if (!m_winrtDevice) {
            return false;
        }

        m_poolSize = m_item.Size();

        m_framePool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            m_winrtDevice,
            DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            m_poolSize);

        m_framePool.FrameArrived({ this, &CaptureSystem::OnFrameArrived });

        m_session = m_framePool.CreateCaptureSession(m_item);
        // Pas de curseur au départ : en mode fenêtré il ferait doublon
        // avec le vrai. Il est activé en overlay (voir main.cpp).
        m_session.IsCursorCaptureEnabled(false);
        m_session.StartCapture();

        m_started = true;
        return true;
    }
    catch (winrt::hresult_error const& ex) {
        wchar_t buffer[256];
        swprintf_s(buffer, L"CaptureSystem::Start a echoue : 0x%08X",
                   static_cast<unsigned int>(ex.code()));
        OutputDebugStringW(buffer);
        return false;
    }
}

void CaptureSystem::Stop()
{
    if (m_session) {
        m_session.Close();
        m_session = nullptr;
    }
    if (m_framePool) {
        m_framePool.Close();
        m_framePool = nullptr;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_latestFrame = nullptr;
    m_started = false;
}

void CaptureSystem::OnFrameArrived(
    Direct3D11CaptureFramePool const& sender,
    winrt::Windows::Foundation::IInspectable const& /*args*/)
{
    auto frame = sender.TryGetNextFrame();
    if (!frame) {
        return;
    }

    // La fenêtre cible a changé de taille : on recrée le pool à la
    // nouvelle taille. Les images suivantes auront la bonne taille.
    auto contentSize = frame.ContentSize();
    if (contentSize.Width != m_poolSize.Width || contentSize.Height != m_poolSize.Height) {
        m_poolSize = contentSize;
        sender.Recreate(m_winrtDevice, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, m_poolSize);
    }

    // On garde seulement la plus récente. L'ancienne, si le renderer
    // ne l'a pas prise, est libérée ici et rendue au pool.
    std::lock_guard<std::mutex> lock(m_mutex);
    m_latestFrame = frame;
}

void CaptureSystem::SetCursorCaptureEnabled(bool enabled)
{
    if (m_session) {
        m_session.IsCursorCaptureEnabled(enabled);
    }
}

bool CaptureSystem::TakeLatestFrame(CapturedFrame& out)
{
    Direct3D11CaptureFrame frame{ nullptr };
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        frame = m_latestFrame;
        m_latestFrame = nullptr;
    }

    if (!frame) {
        return false;
    }

    try {
        auto size = frame.ContentSize();
        out.texture = GetTextureFromSurface(frame.Surface());
        out.width = static_cast<UINT>(size.Width);
        out.height = static_cast<UINT>(size.Height);
        out.frame = frame;
        return true;
    }
    catch (winrt::hresult_error const&) {
        // Ignore les erreurs de conversion ponctuelles
        return false;
    }
}

} // namespace CapturePipeline
