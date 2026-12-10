#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

namespace CapturePipeline {

// Les façons d'agrandir l'image.
enum class ScalingMode {
    Bilinear,     // filtrage GPU simple (référence)
    BilinearCas,  // bilinéaire + netteté CAS
    Fsr,          // AMD FSR 1 : EASU (agrandir) + RCAS (netteté)
    Nis,          // NVIDIA Image Scaling : agrandir + netteté en une passe
    Count,
};

class Renderer {
public:
    Renderer(HWND hwnd, UINT width, UINT height);
    ~Renderer();

    // Copie l'image capturée dans notre texture source.
    // Seule la zone utile (width x height) est copiée.
    void UpdateSource(ID3D11Texture2D* frameTexture, UINT width, UINT height);

    // Dessine la texture source agrandie dans la fenêtre (proportions
    // gardées, bandes noires) avec le mode choisi, puis fait le Present.
    // Sans source : fond bleu.
    void Render();

    // A appeler sur WM_SIZE.
    void Resize(UINT width, UINT height);

    void SetMode(ScalingMode mode) { m_mode = mode; }
    ScalingMode GetMode() const { return m_mode; }
    const wchar_t* GetModeName() const;

    // Netteté entre 0.0 (douce) et 1.0 (maximale).
    void SetSharpness(float sharpness);
    float GetSharpness() const { return m_sharpness; }

    ID3D11Device* GetDevice() const { return m_device.Get(); }
    ID3D11DeviceContext* GetContext() const { return m_context.Get(); }

private:
    bool CreateBackBufferView();
    bool CreatePipeline();
    bool EnsureIntermediate(UINT width, UINT height);
    bool CreateNis();
    bool EnsureNisOutput(UINT width, UINT height);

    // NIS : agrandit la source dans m_nisOutput (width x height).
    // Renvoie false si NIS ne peut pas (rapport hors de 1x à 2x).
    bool RunNis(UINT width, UINT height);

    // Une passe = un triangle plein écran avec un pixel shader.
    // Lit 'input' (inputWidth x inputHeight) et dessine dans 'target',
    // dans le rectangle (x, y, width, height).
    void DrawPass(ID3D11RenderTargetView* target, ID3D11ShaderResourceView* input,
                  ID3D11PixelShader* shader, UINT inputWidth, UINT inputHeight,
                  UINT x, UINT y, UINT width, UINT height, float sharpness);

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGISwapChain> m_swapChain;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_renderTargetView;
    UINT m_width = 0;
    UINT m_height = 0;

    ScalingMode m_mode = ScalingMode::Fsr;
    float m_sharpness = 0.8f;

    // Shaders (compilés à la compilation du projet, voir src\shaders).
    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_fullscreenVS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_bilinearPS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_easuPS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_rcasPS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_casPS;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linearSampler;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_params;

    // Notre copie de la dernière image capturée.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_sourceTexture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_sourceView;
    UINT m_sourceWidth = 0;
    UINT m_sourceHeight = 0;

    // Image agrandie, avant la passe de netteté.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_intermediate;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_intermediateRTV;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_intermediateSRV;
    UINT m_intermediateWidth = 0;
    UINT m_intermediateHeight = 0;

    // NIS : compute shader, ses paramètres et ses tables de coefficients.
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_nisCS;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_nisParams;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_nisCoefScaleSRV;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_nisCoefUsmSRV;

    // Image agrandie par NIS (écrite par le compute shader).
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_nisOutput;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_nisOutputUAV;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_nisOutputSRV;
    UINT m_nisOutputWidth = 0;
    UINT m_nisOutputHeight = 0;
};

} // namespace CapturePipeline
