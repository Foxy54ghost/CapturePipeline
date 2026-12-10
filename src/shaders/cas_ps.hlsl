// CAS (Contrast Adaptive Sharpening)
// Adapté de AMD FidelityFX CAS (licence MIT).
//
// Rend l'image plus nette. Il regarde 9 pixels :
//    a b c
//    d e f
//    g h i
// Là où le contraste est déjà fort, il renforce moins.
// Là où il est faible, il renforce plus.
//
// gSharpness : 0.0 = léger, 1.0 = fort.

#include "common.hlsli"

float4 main(VSOut i) : SV_Target
{
    int2 p = OutputPixel(i.pos);

    float3 a = LoadClamped(p + int2(-1, -1));
    float3 b = LoadClamped(p + int2( 0, -1));
    float3 c = LoadClamped(p + int2( 1, -1));
    float3 d = LoadClamped(p + int2(-1,  0));
    float3 e = LoadClamped(p);
    float3 f = LoadClamped(p + int2( 1,  0));
    float3 g = LoadClamped(p + int2(-1,  1));
    float3 h = LoadClamped(p + int2( 0,  1));
    float3 ii = LoadClamped(p + int2( 1,  1));

    // Min et max "doux" : la croix compte, plus les coins.
    float3 mnRGB = min(min(min(d, e), min(f, b)), h);
    float3 mnRGB2 = min(mnRGB, min(min(a, c), min(g, ii)));
    mnRGB += mnRGB2;

    float3 mxRGB = max(max(max(d, e), max(f, b)), h);
    float3 mxRGB2 = max(mxRGB, max(max(a, c), max(g, ii)));
    mxRGB += mxRGB2;

    // Combien on peut renforcer sans saturer.
    float3 ampRGB = saturate(min(mnRGB, 2.0 - mxRGB) / max(mxRGB, 1.0 / 65536.0));
    ampRGB = sqrt(ampRGB);

    float peak = -1.0 / lerp(8.0, 5.0, gSharpness);
    float3 wRGB = ampRGB * peak;

    float3 window = (b + d) + (f + h);
    float3 color = saturate((window * wRGB + e) / (1.0 + 4.0 * wRGB));
    return float4(color, 1.0);
}
