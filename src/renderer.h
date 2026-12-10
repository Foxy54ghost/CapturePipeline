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

    // Génération d'images, en deux temps, juste après UpdateSource :
    // 1. PrepareGeneration cherche le mouvement entre l'image précédente
    //    et l'actuelle. Renvoie false si la génération est coupée ou pas
    //    encore possible (il faut deux images de même taille).
    // 2. RenderGeneratedAt crée l'image au moment t (entre 0 = précédente
    //    et 1 = actuelle), l'agrandit et fait le Present. Puis Render
    //    affiche la vraie image.
    bool PrepareGeneration();
    void RenderGeneratedAt(float t);

    // Réaffiche la dernière image créée par RenderGeneratedAt.
    void RenderLastGenerated() { RenderFrom(m_generated.srv.Get()); }

    // Curseur de la souris à dessiner par-dessus l'image (mode overlay).
    // (x, y) : pointe du curseur, en pixels de l'image capturée.
    // cursor = nullptr : pas de curseur.
    void SetCursor(HCURSOR cursor, int x, int y);

    // Génération d'images : 1 = coupée, 2 = x2, 3 = x3.
    void SetFrameGenerationFactor(int factor) { m_frameGenFactor = (factor >= 2 && factor <= 3) ? factor : 1; }
    int GetFrameGenerationFactor() const { return m_frameGenFactor; }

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
    bool RunNis(ID3D11ShaderResourceView* input, UINT width, UINT height);

    // Agrandit 'input' (taille de la source) dans la fenêtre et fait le Present.
    void RenderFrom(ID3D11ShaderResourceView* input);

    bool CreateCursorResources();
    bool UpdateCursorTexture(HCURSOR cursor);

    // Dessine le curseur (s'il y en a un), puis fait le Present.
    // scale, outX, outY : comment la source a été placée dans la fenêtre.
    void DrawCursorAndPresent(float scale, UINT outX, UINT outY);

    bool CreateFrameGeneration();
    bool EnsureFrameGenerationTextures();
    void RunCompute(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* const* inputs,
                    UINT inputCount, ID3D11UnorderedAccessView* output,
                    UINT inWidth, UINT inHeight, UINT outWidth, UINT outHeight,
                    UINT groupsX, UINT groupsY, UINT isColor, float time = 0.0f);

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

    // Curseur de la souris.
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_cursorPS;
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_alphaBlend;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_cursorView;
    HCURSOR m_cursor = nullptr;         // curseur à dessiner
    HCURSOR m_cursorLoaded = nullptr;   // curseur dont m_cursorView est l'image
    int m_cursorX = 0;
    int m_cursorY = 0;
    int m_cursorWidth = 0;
    int m_cursorHeight = 0;
    int m_cursorHotspotX = 0;
    int m_cursorHotspotY = 0;

    // Génération d'images.
    // Texture lisible et modifiable par un compute shader.
    struct ComputeTexture {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    };
    int m_frameGenFactor = 1;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_fgLumaCS;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_fgMotionCS;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_fgRefineCS;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_fgInterpCS;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_fgParams;

    // Image capturée précédente (même taille que la source).
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_prevSourceTexture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_prevSourceView;
    bool m_hasPrevious = false;

    // Niveaux de gris à la moitié et au quart, pour A (prev) et B (cur).
    ComputeTexture m_lumaHalf[2];
    ComputeTexture m_lumaQuarter[2];
    ComputeTexture m_motionCoarse;   // un pixel par bloc de 16 x 16
    ComputeTexture m_motion;         // idem, affiné
    ComputeTexture m_generated;      // l'image intermédiaire
    UINT m_fgWidth = 0;              // taille de source pour laquelle
    UINT m_fgHeight = 0;             // ces textures ont été créées
};

} // namespace CapturePipeline
