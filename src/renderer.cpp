// CapturePipeline - renderer.cpp
// Implémentation du renderer Direct3D 11 (API native)

#include "renderer.h"
#include <dxgi1_2.h>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

// Fonctions GDI (lecture de l'image du curseur).
#pragma comment(lib, "gdi32.lib")

// Shaders compilés par fxc (voir CapturePipeline.vcxproj).
#include "shaders/fullscreen_vs.h"
#include "shaders/bilinear_ps.h"
#include "shaders/easu_ps.h"
#include "shaders/rcas_ps.h"
#include "shaders/cas_ps.h"
#include "shaders/cursor_ps.h"
#include "shaders/nis_cs.h"
#include "shaders/fg_luma_cs.h"
#include "shaders/fg_motion_cs.h"
#include "shaders/fg_refine_cs.h"
#include "shaders/fg_interp_cs.h"

// Réglages et tables de coefficients de NIS (SDK NVIDIA, licence MIT).
#include "third_party/nis/NIS_Config.h"

namespace CapturePipeline {

namespace {

// Le frame pool WGC (capture.cpp) produit des textures en
// DirectXPixelFormat::B8G8R8A8UIntNormalized. Notre texture source
// utilise le même format pour que CopySubresourceRegion soit légal.
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

// Même organisation que "cbuffer Params" dans common.hlsli.
struct ShaderParams {
    float inputSize[2];
    float outputSize[2];
    float offset[2];
    float sharpness;
    float pad;
};
static_assert(sizeof(ShaderParams) % 16 == 0, "Un cbuffer fait un multiple de 16 octets");

// Même organisation que "cbuffer FgParams" dans fg_common.hlsli.
struct FgParams {
    UINT inSize[2];
    UINT outSize[2];
    UINT blocks[2];
    UINT isColor;
    float time;
};
static_assert(sizeof(FgParams) % 16 == 0, "Un cbuffer fait un multiple de 16 octets");

// Un bloc de recherche du mouvement fait 16 x 16 pixels pleine taille.
constexpr UINT kFgBlockSize = 16;

UINT DivideRoundUp(UINT value, UINT divisor)
{
    return (value + divisor - 1) / divisor;
}

} // namespace anonyme interne

Renderer::Renderer(HWND hwnd, UINT width, UINT height)
    : m_width(width), m_height(height)
{
    D3D_FEATURE_LEVEL featureLevelRequested = D3D_FEATURE_LEVEL_11_0;

    // Swapchain "flip model" : le mode moderne recommandé par Windows.
    // Il faut au moins 2 buffers.
    DXGI_SWAP_CHAIN_DESC swapChainDesc = {};
    swapChainDesc.BufferCount = 2;
    swapChainDesc.BufferDesc.Width = width;
    swapChainDesc.BufferDesc.Height = height;
    swapChainDesc.BufferDesc.Format = kFormat;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.OutputWindow = hwnd;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.Windowed = TRUE;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    // BGRA_SUPPORT est requis par WGC.
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        &featureLevelRequested,
        1,
        D3D11_SDK_VERSION,
        &swapChainDesc,
        &m_swapChain,
        &m_device,
        nullptr,
        &m_context
    );

    if (FAILED(hr)) {
        return;
    }

    CreateBackBufferView();
    CreatePipeline();
    CreateNis();
    CreateFrameGeneration();
    CreateCursorResources();
}

Renderer::~Renderer() = default;

const wchar_t* Renderer::GetModeName() const
{
    switch (m_mode) {
    case ScalingMode::Bilinear:    return L"Bilinéaire";
    case ScalingMode::BilinearCas: return L"Bilinéaire + CAS";
    case ScalingMode::Fsr:         return L"FSR 1";
    case ScalingMode::Nis:         return L"NIS";
    default:                       return L"?";
    }
}

void Renderer::SetSharpness(float sharpness)
{
    if (sharpness < 0.0f) sharpness = 0.0f;
    if (sharpness > 1.0f) sharpness = 1.0f;
    m_sharpness = sharpness;
}

bool Renderer::CreateBackBufferView()
{
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr)) {
        return false;
    }

    hr = m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_renderTargetView);
    return SUCCEEDED(hr);
}

bool Renderer::CreatePipeline()
{
    if (FAILED(m_device->CreateVertexShader(g_fullscreen_vs, sizeof(g_fullscreen_vs), nullptr, &m_fullscreenVS)) ||
        FAILED(m_device->CreatePixelShader(g_bilinear_ps, sizeof(g_bilinear_ps), nullptr, &m_bilinearPS)) ||
        FAILED(m_device->CreatePixelShader(g_easu_ps, sizeof(g_easu_ps), nullptr, &m_easuPS)) ||
        FAILED(m_device->CreatePixelShader(g_rcas_ps, sizeof(g_rcas_ps), nullptr, &m_rcasPS)) ||
        FAILED(m_device->CreatePixelShader(g_cas_ps, sizeof(g_cas_ps), nullptr, &m_casPS))) {
        return false;
    }

    // Filtrage bilinéaire, utilisé par bilinear_ps.
    D3D11_SAMPLER_DESC samplerDesc = {};
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(m_device->CreateSamplerState(&samplerDesc, &m_linearSampler))) {
        return false;
    }

    // Paramètres des shaders, réécrits à chaque passe (DYNAMIC + Map).
    D3D11_BUFFER_DESC bufferDesc = {};
    bufferDesc.ByteWidth = sizeof(ShaderParams);
    bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(m_device->CreateBuffer(&bufferDesc, nullptr, &m_params));
}

bool Renderer::EnsureIntermediate(UINT width, UINT height)
{
    if (m_intermediate && width == m_intermediateWidth && height == m_intermediateHeight) {
        return true;
    }

    m_intermediateSRV.Reset();
    m_intermediateRTV.Reset();
    m_intermediate.Reset();

    // Texture dans laquelle on dessine (passe 1) puis qu'on lit (passe 2).
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = kFormat;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_intermediate)) ||
        FAILED(m_device->CreateRenderTargetView(m_intermediate.Get(), nullptr, &m_intermediateRTV)) ||
        FAILED(m_device->CreateShaderResourceView(m_intermediate.Get(), nullptr, &m_intermediateSRV))) {
        m_intermediateSRV.Reset();
        m_intermediateRTV.Reset();
        m_intermediate.Reset();
        return false;
    }

    m_intermediateWidth = width;
    m_intermediateHeight = height;
    return true;
}

bool Renderer::CreateNis()
{
    if (FAILED(m_device->CreateComputeShader(g_nis_cs, sizeof(g_nis_cs), nullptr, &m_nisCS))) {
        return false;
    }

    // Paramètres de NIS : même organisation que NISConfig.
    D3D11_BUFFER_DESC bufferDesc = {};
    bufferDesc.ByteWidth = sizeof(NISConfig);
    bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(m_device->CreateBuffer(&bufferDesc, nullptr, &m_nisParams))) {
        return false;
    }

    // Les deux tables de coefficients de NIS, rangées en textures :
    // 64 lignes (phases) de 8 coefficients = 2 pixels RGBA float.
    auto createCoefTexture = [this](const void* data,
                                    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& srv) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = kFilterSize / 4;
        desc.Height = kPhaseCount;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init = {};
        init.pSysMem = data;
        init.SysMemPitch = kFilterSize * sizeof(float);

        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        return SUCCEEDED(m_device->CreateTexture2D(&desc, &init, &texture)) &&
               SUCCEEDED(m_device->CreateShaderResourceView(texture.Get(), nullptr, &srv));
    };

    if (!createCoefTexture(coef_scale, m_nisCoefScaleSRV) ||
        !createCoefTexture(coef_usm, m_nisCoefUsmSRV)) {
        m_nisCS.Reset();
        return false;
    }
    return true;
}

bool Renderer::EnsureNisOutput(UINT width, UINT height)
{
    if (m_nisOutput && width == m_nisOutputWidth && height == m_nisOutputHeight) {
        return true;
    }

    m_nisOutputSRV.Reset();
    m_nisOutputUAV.Reset();
    m_nisOutput.Reset();

    // RGBA (et pas BGRA) : c'est le format que toutes les cartes
    // savent écrire depuis un compute shader.
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_nisOutput)) ||
        FAILED(m_device->CreateUnorderedAccessView(m_nisOutput.Get(), nullptr, &m_nisOutputUAV)) ||
        FAILED(m_device->CreateShaderResourceView(m_nisOutput.Get(), nullptr, &m_nisOutputSRV))) {
        m_nisOutputSRV.Reset();
        m_nisOutputUAV.Reset();
        m_nisOutput.Reset();
        return false;
    }

    m_nisOutputWidth = width;
    m_nisOutputHeight = height;
    return true;
}

bool Renderer::RunNis(ID3D11ShaderResourceView* input, UINT width, UINT height)
{
    if (!m_nisCS) {
        return false;
    }

    // NIS ne sait agrandir que de 1x à 2x : la fonction refuse sinon.
    NISConfig config = {};
    if (!NVScalerUpdateConfig(config, m_sharpness,
                              0, 0, m_sourceWidth, m_sourceHeight, m_sourceWidth, m_sourceHeight,
                              0, 0, width, height, width, height,
                              NISHDRMode::None)) {
        return false;
    }
    if (!EnsureNisOutput(width, height)) {
        return false;
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(m_context->Map(m_nisParams.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    memcpy(mapped.pData, &config, sizeof(config));
    m_context->Unmap(m_nisParams.Get(), 0);

    ID3D11ShaderResourceView* inputs[] = {
        input, m_nisCoefScaleSRV.Get(), m_nisCoefUsmSRV.Get()
    };
    ID3D11UnorderedAccessView* output = m_nisOutputUAV.Get();
    ID3D11Buffer* params = m_nisParams.Get();
    ID3D11SamplerState* sampler = m_linearSampler.Get();

    m_context->CSSetShader(m_nisCS.Get(), nullptr, 0);
    m_context->CSSetConstantBuffers(0, 1, &params);
    m_context->CSSetSamplers(0, 1, &sampler);
    m_context->CSSetShaderResources(0, 3, inputs);
    m_context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);

    // Un groupe de threads par bloc de 32 x 24 pixels (voir nis_cs.hlsl).
    constexpr UINT kBlockWidth = 32;
    constexpr UINT kBlockHeight = 24;
    m_context->Dispatch((width + kBlockWidth - 1) / kBlockWidth,
                        (height + kBlockHeight - 1) / kBlockHeight, 1);

    // On détache tout : la sortie va être lue par la passe suivante.
    ID3D11ShaderResourceView* nullViews[3] = {};
    ID3D11UnorderedAccessView* nullUav = nullptr;
    m_context->CSSetShaderResources(0, 3, nullViews);
    m_context->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    m_context->CSSetShader(nullptr, nullptr, 0);
    return true;
}

void Renderer::UpdateSource(ID3D11Texture2D* frameTexture, UINT width, UINT height)
{
    if (!m_device || !frameTexture || width == 0 || height == 0) {
        return;
    }

    // L'image actuelle devient la précédente (pour la génération d'images) :
    // on échange simplement les deux textures, sans copie.
    bool sameSize = m_sourceTexture && width == m_sourceWidth && height == m_sourceHeight;
    if (sameSize && m_prevSourceTexture) {
        m_sourceTexture.Swap(m_prevSourceTexture);
        m_sourceView.Swap(m_prevSourceView);
        m_hasPrevious = true;
    }

    // La taille a changé (ou premier appel) : on recrée nos textures.
    if (!sameSize || !m_prevSourceTexture) {
        m_sourceView.Reset();
        m_sourceTexture.Reset();
        m_prevSourceView.Reset();
        m_prevSourceTexture.Reset();
        m_hasPrevious = false;

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_sourceTexture)) ||
            FAILED(m_device->CreateShaderResourceView(m_sourceTexture.Get(), nullptr, &m_sourceView)) ||
            FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_prevSourceTexture)) ||
            FAILED(m_device->CreateShaderResourceView(m_prevSourceTexture.Get(), nullptr, &m_prevSourceView))) {
            m_sourceView.Reset();
            m_sourceTexture.Reset();
            m_prevSourceView.Reset();
            m_prevSourceTexture.Reset();
            return;
        }

        m_sourceWidth = width;
        m_sourceHeight = height;
    }

    // La texture WGC peut être plus grande que la zone utile
    // (le temps que le pool soit recréé) : on ne copie que la zone utile.
    D3D11_TEXTURE2D_DESC frameDesc = {};
    frameTexture->GetDesc(&frameDesc);

    D3D11_BOX box = {};
    box.right = (width < frameDesc.Width) ? width : frameDesc.Width;
    box.bottom = (height < frameDesc.Height) ? height : frameDesc.Height;
    box.back = 1;

    m_context->CopySubresourceRegion(m_sourceTexture.Get(), 0, 0, 0, 0, frameTexture, 0, &box);
}

void Renderer::DrawPass(ID3D11RenderTargetView* target, ID3D11ShaderResourceView* input,
                        ID3D11PixelShader* shader, UINT inputWidth, UINT inputHeight,
                        UINT x, UINT y, UINT width, UINT height, float sharpness)
{
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(m_context->Map(m_params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ShaderParams params = {};
        params.inputSize[0] = static_cast<float>(inputWidth);
        params.inputSize[1] = static_cast<float>(inputHeight);
        params.outputSize[0] = static_cast<float>(width);
        params.outputSize[1] = static_cast<float>(height);
        params.offset[0] = static_cast<float>(x);
        params.offset[1] = static_cast<float>(y);
        params.sharpness = sharpness;
        memcpy(mapped.pData, &params, sizeof(params));
        m_context->Unmap(m_params.Get(), 0);
    }

    m_context->OMSetRenderTargets(1, &target, nullptr);

    D3D11_VIEWPORT viewport = {};
    viewport.TopLeftX = static_cast<float>(x);
    viewport.TopLeftY = static_cast<float>(y);
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MaxDepth = 1.0f;
    m_context->RSSetViewports(1, &viewport);

    m_context->PSSetShader(shader, nullptr, 0);
    m_context->PSSetShaderResources(0, 1, &input);
    m_context->Draw(3, 0);

    // On détache l'entrée : elle pourra servir de cible à la passe suivante.
    ID3D11ShaderResourceView* nullView = nullptr;
    m_context->PSSetShaderResources(0, 1, &nullView);
}

void Renderer::Render()
{
    RenderFrom(m_sourceView.Get());
}

void Renderer::RenderFrom(ID3D11ShaderResourceView* input)
{
    if (!m_swapChain || !m_renderTargetView) {
        return;
    }

    ID3D11RenderTargetView* backBuffer = m_renderTargetView.Get();

    if (!input || !m_casPS) {
        // Pas encore d'image : fond bleu.
        const FLOAT blue[] = { 0.1f, 0.1f, 0.3f, 1.0f };
        m_context->ClearRenderTargetView(backBuffer, blue);
        m_swapChain->Present(1, 0);
        return;
    }

    // Fond noir pour les bandes autour de l'image.
    const FLOAT black[] = { 0.0f, 0.0f, 0.0f, 1.0f };
    m_context->ClearRenderTargetView(backBuffer, black);

    // On agrandit au maximum en gardant les proportions de la source.
    // Taille en pixels entiers : les shaders travaillent pixel par pixel.
    float scaleX = static_cast<float>(m_width) / m_sourceWidth;
    float scaleY = static_cast<float>(m_height) / m_sourceHeight;
    float scale = (scaleX < scaleY) ? scaleX : scaleY;

    UINT outWidth = static_cast<UINT>(std::lround(m_sourceWidth * scale));
    UINT outHeight = static_cast<UINT>(std::lround(m_sourceHeight * scale));
    if (outWidth == 0 || outHeight == 0) {
        m_swapChain->Present(1, 0);
        return;
    }
    UINT outX = (m_width - outWidth) / 2;
    UINT outY = (m_height - outHeight) / 2;

    // Réglages communs à toutes les passes.
    m_context->IASetInputLayout(nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
    ID3D11Buffer* params = m_params.Get();
    m_context->PSSetConstantBuffers(0, 1, &params);
    ID3D11SamplerState* sampler = m_linearSampler.Get();
    m_context->PSSetSamplers(0, 1, &sampler);

    // NIS : agrandit et rend net en une passe (compute shader), puis on
    // copie le résultat dans la fenêtre. NIS va au plus jusqu'à 2x : au-delà,
    // il agrandit à 2x et le bilinéaire fait le reste.
    if (m_mode == ScalingMode::Nis) {
        UINT nisWidth = (outWidth < m_sourceWidth * 2) ? outWidth : m_sourceWidth * 2;
        UINT nisHeight = (outHeight < m_sourceHeight * 2) ? outHeight : m_sourceHeight * 2;
        if (RunNis(input, nisWidth, nisHeight)) {
            DrawPass(backBuffer, m_nisOutputSRV.Get(), m_bilinearPS.Get(),
                     nisWidth, nisHeight, outX, outY, outWidth, outHeight, 0.0f);
            DrawCursorAndPresent(scale, outX, outY);
            return;
        }
        // Sinon (fenêtre plus petite que le jeu...) : bilinéaire, plus bas.
    }

    // Passe 1 (agrandir) : EASU est fait pour agrandir. Si la fenêtre
    // est plus petite que la source, on réduit en bilinéaire.
    bool upscaling = outWidth > m_sourceWidth || outHeight > m_sourceHeight;
    ID3D11PixelShader* upscaleShader =
        (m_mode == ScalingMode::Fsr && upscaling) ? m_easuPS.Get() : m_bilinearPS.Get();

    // Passe 2 (netteté) : RCAS pour FSR, CAS sinon.
    ID3D11PixelShader* sharpenShader = nullptr;
    float sharpenValue = 0.0f;
    if (m_mode == ScalingMode::Fsr) {
        sharpenShader = m_rcasPS.Get();
        // RCAS compte en "stops" : 0 = max, 2 = très doux.
        sharpenValue = std::exp2(-(1.0f - m_sharpness) * 2.0f);
    }
    else if (m_mode == ScalingMode::BilinearCas) {
        sharpenShader = m_casPS.Get();
        sharpenValue = m_sharpness;
    }

    if (!sharpenShader || !EnsureIntermediate(outWidth, outHeight)) {
        // Une seule passe, directement dans la fenêtre.
        DrawPass(backBuffer, input, upscaleShader,
                 m_sourceWidth, m_sourceHeight, outX, outY, outWidth, outHeight, 0.0f);
    }
    else {
        DrawPass(m_intermediateRTV.Get(), input, upscaleShader,
                 m_sourceWidth, m_sourceHeight, 0, 0, outWidth, outHeight, 0.0f);
        DrawPass(backBuffer, m_intermediateSRV.Get(), sharpenShader,
                 outWidth, outHeight, outX, outY, outWidth, outHeight, sharpenValue);
    }

    DrawCursorAndPresent(scale, outX, outY);
}

bool Renderer::CreateCursorResources()
{
    if (FAILED(m_device->CreatePixelShader(g_cursor_ps, sizeof(g_cursor_ps), nullptr, &m_cursorPS))) {
        return false;
    }

    // Mélange classique : couleur * alpha + fond * (1 - alpha).
    D3D11_BLEND_DESC blendDesc = {};
    D3D11_RENDER_TARGET_BLEND_DESC& rt = blendDesc.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(m_device->CreateBlendState(&blendDesc, &m_alphaBlend));
}

void Renderer::SetCursor(HCURSOR cursor, int x, int y)
{
    m_cursor = cursor;
    m_cursorX = x;
    m_cursorY = y;
}

bool Renderer::UpdateCursorTexture(HCURSOR cursor)
{
    m_cursorView.Reset();
    m_cursorLoaded = cursor;

    ICONINFO iconInfo = {};
    if (!GetIconInfo(cursor, &iconInfo)) {
        return false;
    }

    // Taille : celle de l'image couleur, ou du masque (deux fois plus
    // haut pour les curseurs noir et blanc : masque ET + masque OU).
    BITMAP bitmap = {};
    int width = 0;
    int height = 0;
    if (iconInfo.hbmColor && GetObjectW(iconInfo.hbmColor, sizeof(bitmap), &bitmap)) {
        width = bitmap.bmWidth;
        height = bitmap.bmHeight;
    }
    else if (iconInfo.hbmMask && GetObjectW(iconInfo.hbmMask, sizeof(bitmap), &bitmap)) {
        width = bitmap.bmWidth;
        height = bitmap.bmHeight / 2;
    }
    if (iconInfo.hbmColor) DeleteObject(iconInfo.hbmColor);
    if (iconInfo.hbmMask) DeleteObject(iconInfo.hbmMask);
    if (width <= 0 || height <= 0) {
        return false;
    }

    // On dessine le curseur deux fois, sur fond noir puis sur fond blanc.
    // La différence entre les deux donne la transparence de chaque pixel,
    // quel que soit le type de curseur (couleur, noir et blanc, inversé).
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // lignes de haut en bas
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC dc = CreateCompatibleDC(nullptr);
    void* blackBits = nullptr;
    void* whiteBits = nullptr;
    HBITMAP black = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &blackBits, nullptr, 0);
    HBITMAP white = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &whiteBits, nullptr, 0);
    bool ok = dc && black && white;

    std::vector<uint8_t> pixels;
    if (ok) {
        size_t byteCount = static_cast<size_t>(width) * height * 4;
        HGDIOBJ old = SelectObject(dc, black);
        memset(blackBits, 0x00, byteCount);
        DrawIconEx(dc, 0, 0, cursor, width, height, 0, nullptr, DI_NORMAL);
        SelectObject(dc, white);
        memset(whiteBits, 0xFF, byteCount);
        DrawIconEx(dc, 0, 0, cursor, width, height, 0, nullptr, DI_NORMAL);
        SelectObject(dc, old);
        GdiFlush();

        // Pixel = couleur * a + fond * (1 - a)
        // sur noir : couleur * a ; sur blanc : couleur * a + (1 - a).
        // Donc a = 1 - (blanc - noir), et couleur = noir / a.
        const uint8_t* b = static_cast<const uint8_t*>(blackBits);
        const uint8_t* w = static_cast<const uint8_t*>(whiteBits);
        pixels.resize(byteCount);
        for (size_t i = 0; i < byteCount; i += 4) {
            int alpha = 0;
            for (int c = 0; c < 3; c++) {
                int a = 255 - (w[i + c] - b[i + c]);
                alpha = (a > alpha) ? a : alpha;
            }
            alpha = (alpha > 255) ? 255 : alpha;
            for (int c = 0; c < 3; c++) {
                int color = alpha > 0 ? b[i + c] * 255 / alpha : 0;
                // Pixel "inversé" (ex. curseur texte) : blanc sur noir et
                // noir sur blanc. On le dessine en blanc opaque.
                if (w[i + c] < b[i + c]) {
                    color = 255;
                }
                pixels[i + c] = static_cast<uint8_t>(color > 255 ? 255 : color);
            }
            pixels[i + 3] = static_cast<uint8_t>(alpha);
        }
    }

    if (black) DeleteObject(black);
    if (white) DeleteObject(white);
    if (dc) DeleteDC(dc);
    if (!ok) {
        return false;
    }

    // Les octets sont dans l'ordre B, G, R, A.
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init = {};
    init.pSysMem = pixels.data();
    init.SysMemPitch = static_cast<UINT>(width) * 4;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(m_device->CreateTexture2D(&desc, &init, &texture)) ||
        FAILED(m_device->CreateShaderResourceView(texture.Get(), nullptr, &m_cursorView))) {
        m_cursorView.Reset();
        return false;
    }

    m_cursorWidth = width;
    m_cursorHeight = height;
    m_cursorHotspotX = static_cast<int>(iconInfo.xHotspot);
    m_cursorHotspotY = static_cast<int>(iconInfo.yHotspot);
    return true;
}

void Renderer::DrawCursorAndPresent(float scale, UINT outX, UINT outY)
{
    if (m_cursor && m_cursorPS && m_alphaBlend) {
        // Le curseur a changé de forme : on relit son image.
        if (m_cursor != m_cursorLoaded) {
            UpdateCursorTexture(m_cursor);
        }

        if (m_cursorView) {
            // Le curseur est agrandi comme le reste de l'image.
            float x = outX + (m_cursorX - m_cursorHotspotX) * scale;
            float y = outY + (m_cursorY - m_cursorHotspotY) * scale;
            float width = m_cursorWidth * scale;
            float height = m_cursorHeight * scale;

            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(m_context->Map(m_params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                ShaderParams params = {};
                params.inputSize[0] = static_cast<float>(m_cursorWidth);
                params.inputSize[1] = static_cast<float>(m_cursorHeight);
                params.outputSize[0] = width;
                params.outputSize[1] = height;
                params.offset[0] = x;
                params.offset[1] = y;
                memcpy(mapped.pData, &params, sizeof(params));
                m_context->Unmap(m_params.Get(), 0);
            }

            ID3D11RenderTargetView* backBuffer = m_renderTargetView.Get();
            m_context->OMSetRenderTargets(1, &backBuffer, nullptr);
            m_context->OMSetBlendState(m_alphaBlend.Get(), nullptr, 0xFFFFFFFF);

            // Le rectangle peut dépasser de la fenêtre : le GPU coupe ce qui dépasse.
            D3D11_VIEWPORT viewport = {};
            viewport.TopLeftX = x;
            viewport.TopLeftY = y;
            viewport.Width = width;
            viewport.Height = height;
            viewport.MaxDepth = 1.0f;
            m_context->RSSetViewports(1, &viewport);

            ID3D11Buffer* params = m_params.Get();
            ID3D11SamplerState* sampler = m_linearSampler.Get();
            ID3D11ShaderResourceView* view = m_cursorView.Get();
            m_context->IASetInputLayout(nullptr);
            m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            m_context->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
            m_context->PSSetConstantBuffers(0, 1, &params);
            m_context->PSSetSamplers(0, 1, &sampler);
            m_context->PSSetShader(m_cursorPS.Get(), nullptr, 0);
            m_context->PSSetShaderResources(0, 1, &view);
            m_context->Draw(3, 0);

            ID3D11ShaderResourceView* nullView = nullptr;
            m_context->PSSetShaderResources(0, 1, &nullView);
            m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        }
    }

    m_swapChain->Present(1, 0);
}

bool Renderer::CreateFrameGeneration()
{
    if (FAILED(m_device->CreateComputeShader(g_fg_luma_cs, sizeof(g_fg_luma_cs), nullptr, &m_fgLumaCS)) ||
        FAILED(m_device->CreateComputeShader(g_fg_motion_cs, sizeof(g_fg_motion_cs), nullptr, &m_fgMotionCS)) ||
        FAILED(m_device->CreateComputeShader(g_fg_refine_cs, sizeof(g_fg_refine_cs), nullptr, &m_fgRefineCS)) ||
        FAILED(m_device->CreateComputeShader(g_fg_interp_cs, sizeof(g_fg_interp_cs), nullptr, &m_fgInterpCS))) {
        m_fgLumaCS.Reset();
        return false;
    }

    D3D11_BUFFER_DESC bufferDesc = {};
    bufferDesc.ByteWidth = sizeof(FgParams);
    bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(m_device->CreateBuffer(&bufferDesc, nullptr, &m_fgParams))) {
        m_fgLumaCS.Reset();
        return false;
    }
    return true;
}

bool Renderer::EnsureFrameGenerationTextures()
{
    if (m_generated.texture && m_fgWidth == m_sourceWidth && m_fgHeight == m_sourceHeight) {
        return true;
    }
    m_fgWidth = 0;
    m_fgHeight = 0;

    auto create = [this](ComputeTexture& t, UINT width, UINT height, DXGI_FORMAT format) {
        t = {};
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        return SUCCEEDED(m_device->CreateTexture2D(&desc, nullptr, &t.texture)) &&
               SUCCEEDED(m_device->CreateUnorderedAccessView(t.texture.Get(), nullptr, &t.uav)) &&
               SUCCEEDED(m_device->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv));
    };

    UINT halfW = DivideRoundUp(m_sourceWidth, 2);
    UINT halfH = DivideRoundUp(m_sourceHeight, 2);
    UINT quarterW = DivideRoundUp(halfW, 2);
    UINT quarterH = DivideRoundUp(halfH, 2);
    UINT blocksW = DivideRoundUp(m_sourceWidth, kFgBlockSize);
    UINT blocksH = DivideRoundUp(m_sourceHeight, kFgBlockSize);

    // Mouvement en R16G16B16A16_FLOAT : toutes les cartes savent le
    // filtrer en bilinéaire (utilisé pour lisser entre les blocs).
    bool ok = true;
    for (int i = 0; i < 2; i++) {
        ok = ok && create(m_lumaHalf[i], halfW, halfH, DXGI_FORMAT_R32_FLOAT);
        ok = ok && create(m_lumaQuarter[i], quarterW, quarterH, DXGI_FORMAT_R32_FLOAT);
    }
    ok = ok && create(m_motionCoarse, blocksW, blocksH, DXGI_FORMAT_R16G16B16A16_FLOAT);
    ok = ok && create(m_motion, blocksW, blocksH, DXGI_FORMAT_R16G16B16A16_FLOAT);
    ok = ok && create(m_generated, m_sourceWidth, m_sourceHeight, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!ok) {
        m_generated = {};
        return false;
    }

    m_fgWidth = m_sourceWidth;
    m_fgHeight = m_sourceHeight;
    return true;
}

void Renderer::RunCompute(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* const* inputs,
                          UINT inputCount, ID3D11UnorderedAccessView* output,
                          UINT inWidth, UINT inHeight, UINT outWidth, UINT outHeight,
                          UINT groupsX, UINT groupsY, UINT isColor, float time)
{
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(m_context->Map(m_fgParams.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        FgParams params = {};
        params.inSize[0] = inWidth;
        params.inSize[1] = inHeight;
        params.outSize[0] = outWidth;
        params.outSize[1] = outHeight;
        params.blocks[0] = DivideRoundUp(m_sourceWidth, kFgBlockSize);
        params.blocks[1] = DivideRoundUp(m_sourceHeight, kFgBlockSize);
        params.isColor = isColor;
        params.time = time;
        memcpy(mapped.pData, &params, sizeof(params));
        m_context->Unmap(m_fgParams.Get(), 0);
    }

    ID3D11Buffer* params = m_fgParams.Get();
    ID3D11SamplerState* sampler = m_linearSampler.Get();
    m_context->CSSetShader(shader, nullptr, 0);
    m_context->CSSetConstantBuffers(0, 1, &params);
    m_context->CSSetSamplers(0, 1, &sampler);
    m_context->CSSetShaderResources(0, inputCount, inputs);
    m_context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);

    m_context->Dispatch(groupsX, groupsY, 1);

    // On détache tout : la sortie sera l'entrée de la passe suivante.
    ID3D11ShaderResourceView* nullViews[4] = {};
    ID3D11UnorderedAccessView* nullUav = nullptr;
    m_context->CSSetShaderResources(0, 4, nullViews);
    m_context->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
}

bool Renderer::PrepareGeneration()
{
    if (m_frameGenFactor < 2 || !m_hasPrevious || !m_fgLumaCS || !m_sourceView) {
        return false;
    }
    if (!EnsureFrameGenerationTextures()) {
        return false;
    }

    UINT halfW = DivideRoundUp(m_sourceWidth, 2);
    UINT halfH = DivideRoundUp(m_sourceHeight, 2);
    UINT quarterW = DivideRoundUp(halfW, 2);
    UINT quarterH = DivideRoundUp(halfH, 2);
    UINT blocksW = DivideRoundUp(m_sourceWidth, kFgBlockSize);
    UINT blocksH = DivideRoundUp(m_sourceHeight, kFgBlockSize);

    // Les compute shaders travaillent par groupes de 8 x 8 threads.
    constexpr UINT kGroup = 8;

    // 1. Niveaux de gris, à la moitié puis au quart, pour A (0) et B (1).
    ID3D11ShaderResourceView* colors[2] = { m_prevSourceView.Get(), m_sourceView.Get() };
    for (int i = 0; i < 2; i++) {
        RunCompute(m_fgLumaCS.Get(), &colors[i], 1, m_lumaHalf[i].uav.Get(),
                   m_sourceWidth, m_sourceHeight, halfW, halfH,
                   DivideRoundUp(halfW, kGroup), DivideRoundUp(halfH, kGroup), 1);
        ID3D11ShaderResourceView* half = m_lumaHalf[i].srv.Get();
        RunCompute(m_fgLumaCS.Get(), &half, 1, m_lumaQuarter[i].uav.Get(),
                   halfW, halfH, quarterW, quarterH,
                   DivideRoundUp(quarterW, kGroup), DivideRoundUp(quarterH, kGroup), 0);
    }

    // 2. Mouvement grossier, au quart.
    ID3D11ShaderResourceView* quarters[2] = { m_lumaQuarter[0].srv.Get(), m_lumaQuarter[1].srv.Get() };
    RunCompute(m_fgMotionCS.Get(), quarters, 2, m_motionCoarse.uav.Get(),
               quarterW, quarterH, blocksW, blocksH,
               DivideRoundUp(blocksW, kGroup), DivideRoundUp(blocksH, kGroup), 0);

    // 3. Mouvement affiné, à la moitié.
    ID3D11ShaderResourceView* refineInputs[3] = {
        m_lumaHalf[0].srv.Get(), m_lumaHalf[1].srv.Get(), m_motionCoarse.srv.Get()
    };
    RunCompute(m_fgRefineCS.Get(), refineInputs, 3, m_motion.uav.Get(),
               halfW, halfH, blocksW, blocksH,
               DivideRoundUp(blocksW, kGroup), DivideRoundUp(blocksH, kGroup), 0);
    m_context->CSSetShader(nullptr, nullptr, 0);
    return true;
}

void Renderer::RenderGeneratedAt(float t)
{
    constexpr UINT kGroup = 8;

    // 4. Image intermédiaire au moment t, pleine taille.
    ID3D11ShaderResourceView* interpInputs[3] = {
        m_prevSourceView.Get(), m_sourceView.Get(), m_motion.srv.Get()
    };
    RunCompute(m_fgInterpCS.Get(), interpInputs, 3, m_generated.uav.Get(),
               m_sourceWidth, m_sourceHeight, m_sourceWidth, m_sourceHeight,
               DivideRoundUp(m_sourceWidth, kGroup), DivideRoundUp(m_sourceHeight, kGroup), 0, t);
    m_context->CSSetShader(nullptr, nullptr, 0);

    // 5. On l'agrandit et on l'affiche comme une image normale.
    RenderFrom(m_generated.srv.Get());
}

void Renderer::Resize(UINT width, UINT height)
{
    // Fenêtre minimisée : on ne touche à rien.
    if (!m_swapChain || width == 0 || height == 0) {
        return;
    }
    if (width == m_width && height == m_height) {
        return;
    }

    // Tous les liens vers le back buffer doivent être libérés
    // avant ResizeBuffers, sinon l'appel échoue.
    m_context->OMSetRenderTargets(0, nullptr, nullptr);
    m_renderTargetView.Reset();

    HRESULT hr = m_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        return;
    }

    m_width = width;
    m_height = height;
    CreateBackBufferView();
}

} // namespace CapturePipeline
