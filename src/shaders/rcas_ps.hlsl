// FSR 1 - RCAS (Robust Contrast Adaptive Sharpening)
// Adapté de AMD FidelityFX Super Resolution 1.0 (licence MIT).
//
// Deuxième passe de FSR : rend l'image plus nette après EASU.
// Il regarde 5 pixels en croix :
//      b
//    d e f
//      h
// Il renforce la différence entre e et ses voisins, mais limite
// l'effet pour ne jamais sortir de l'intervalle des voisins (pas de halo).
//
// gSharpness : 1.0 = netteté max, plus petit = moins net.

#include "common.hlsli"

// Limite de netteté de FSR (évite les artefacts).
static const float kRcasLimit = 0.25 - (1.0 / 16.0);

float4 main(VSOut i) : SV_Target
{
    int2 p = OutputPixel(i.pos);

    float3 b = LoadClamped(p + int2( 0, -1));
    float3 d = LoadClamped(p + int2(-1,  0));
    float3 e = LoadClamped(p);
    float3 f = LoadClamped(p + int2( 1,  0));
    float3 h = LoadClamped(p + int2( 0,  1));

    float3 mn4 = min(min(b, d), min(f, h));
    float3 mx4 = max(max(b, d), max(f, h));

    // Poids max possible sans dépasser le min ou le max des voisins.
    float3 hitMin = min(mn4, e) / max(4.0 * mx4, 1.0 / 65536.0);
    float3 hitMax = (1.0 - max(mx4, e)) / min(4.0 * min(mn4, e) - 4.0, -1.0 / 65536.0);
    float3 lobeRGB = max(-hitMin, hitMax);
    float lobe = max(-kRcasLimit, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * gSharpness;

    float3 color = (lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0);
    return float4(color, 1.0);
}
