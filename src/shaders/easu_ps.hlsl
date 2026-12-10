// FSR 1 - EASU (Edge Adaptive Spatial Upsampling)
// Adapté de AMD FidelityFX Super Resolution 1.0 (licence MIT).
//
// Idée : pour chaque pixel de sortie, on regarde 12 pixels de l'entrée.
// On cherche la direction des bords (contours). Puis on mélange les
// pixels avec un filtre (Lanczos) étiré le long du bord.
// Résultat : des bords nets, sans escaliers ni flou.
//
// Position des 12 pixels autour de f (le pixel source le plus proche) :
//      b c
//    e f g h
//    i j k l
//      n o

#include "common.hlsli"

// Luminosité approchée (rapide), comme dans FSR.
float Luma(float3 c)
{
    return c.g + 0.5 * (c.r + c.b);
}

// Analyse un des 4 pixels centraux (f, g, j ou k).
// Ajoute sa direction de bord et sa "force" de bord, pondérées
// par sa distance au point échantillonné (w).
void EasuSet(inout float2 dir, inout float len, float w,
             float lA, float lB, float lC, float lD, float lE)
{
    //       A
    //     B C D
    //       E
    float dc = lD - lC;
    float cb = lC - lB;
    float lenX = max(abs(dc), abs(cb));
    lenX = 1.0 / max(lenX, 1.0 / 65536.0);
    float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = saturate(abs(dirX) * lenX);
    lenX *= lenX;
    len += lenX * w;

    float ec = lE - lC;
    float ca = lC - lA;
    float lenY = max(abs(ec), abs(ca));
    lenY = 1.0 / max(lenY, 1.0 / 65536.0);
    float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = saturate(abs(dirY) * lenY);
    lenY *= lenY;
    len += lenY * w;
}

// Ajoute un pixel au mélange, avec un poids Lanczos-2 approché.
void EasuTap(inout float3 aC, inout float aW, float2 off, float2 dir,
             float2 len, float lob, float clp, float3 c)
{
    // Tourne le décalage pour l'aligner sur la direction du bord.
    float2 v;
    v.x = (off.x * dir.x) + (off.y * dir.y);
    v.y = (off.x * -dir.y) + (off.y * dir.x);
    v *= len;

    float d2 = min(v.x * v.x + v.y * v.y, clp);

    // Approximation de Lanczos-2 sans sin() ni sqrt().
    float wB = (2.0 / 5.0) * d2 - 1.0;
    float wA = lob * d2 - 1.0;
    wB *= wB;
    wA *= wA;
    wB = (25.0 / 16.0) * wB - (25.0 / 16.0 - 1.0);
    float w = wB * wA;

    aC += c * w;
    aW += w;
}

float4 main(VSOut i) : SV_Target
{
    // Position du pixel de sortie dans l'image d'entrée.
    float2 pp = (float2(OutputPixel(i.pos)) + 0.5) * gInputSize / gOutputSize - 0.5;
    float2 fp = floor(pp);
    pp -= fp;
    int2 p = int2(fp);

    float3 b = LoadClamped(p + int2( 0, -1));
    float3 c = LoadClamped(p + int2( 1, -1));
    float3 e = LoadClamped(p + int2(-1,  0));
    float3 f = LoadClamped(p + int2( 0,  0));
    float3 g = LoadClamped(p + int2( 1,  0));
    float3 h = LoadClamped(p + int2( 2,  0));
    float3 ii = LoadClamped(p + int2(-1,  1));
    float3 j = LoadClamped(p + int2( 0,  1));
    float3 k = LoadClamped(p + int2( 1,  1));
    float3 l = LoadClamped(p + int2( 2,  1));
    float3 n = LoadClamped(p + int2( 0,  2));
    float3 o = LoadClamped(p + int2( 1,  2));

    float bL = Luma(b), cL = Luma(c), eL = Luma(e), fL = Luma(f);
    float gL = Luma(g), hL = Luma(h), iL = Luma(ii), jL = Luma(j);
    float kL = Luma(k), lL = Luma(l), nL = Luma(n), oL = Luma(o);

    // 1. Direction et force des bords autour du point.
    float2 dir = 0.0;
    float len = 0.0;
    EasuSet(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);
    EasuSet(dir, len, pp.x * (1.0 - pp.y),         cL, fL, gL, hL, kL);
    EasuSet(dir, len, (1.0 - pp.x) * pp.y,         fL, iL, jL, kL, nL);
    EasuSet(dir, len, pp.x * pp.y,                 gL, jL, kL, lL, oL);

    // 2. Normalise la direction (pas de bord : direction par défaut).
    float dirR = dir.x * dir.x + dir.y * dir.y;
    bool zro = dirR < (1.0 / 32768.0);
    dirR = zro ? 1.0 : rsqrt(dirR);
    dir.x = zro ? 1.0 : dir.x;
    dir *= dirR;

    // 3. Forme du filtre : plus le bord est fort, plus on l'étire.
    len = len * 0.5;
    len *= len;
    float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
    float2 len2 = float2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = 1.0 / lob;

    // 4. Mélange des 12 pixels.
    float3 aC = 0.0;
    float aW = 0.0;
    EasuTap(aC, aW, float2( 0, -1) - pp, dir, len2, lob, clp, b);
    EasuTap(aC, aW, float2( 1, -1) - pp, dir, len2, lob, clp, c);
    EasuTap(aC, aW, float2(-1,  1) - pp, dir, len2, lob, clp, ii);
    EasuTap(aC, aW, float2( 0,  1) - pp, dir, len2, lob, clp, j);
    EasuTap(aC, aW, float2( 0,  0) - pp, dir, len2, lob, clp, f);
    EasuTap(aC, aW, float2(-1,  0) - pp, dir, len2, lob, clp, e);
    EasuTap(aC, aW, float2( 1,  1) - pp, dir, len2, lob, clp, k);
    EasuTap(aC, aW, float2( 2,  1) - pp, dir, len2, lob, clp, l);
    EasuTap(aC, aW, float2( 2,  0) - pp, dir, len2, lob, clp, h);
    EasuTap(aC, aW, float2( 1,  0) - pp, dir, len2, lob, clp, g);
    EasuTap(aC, aW, float2( 1,  2) - pp, dir, len2, lob, clp, o);
    EasuTap(aC, aW, float2( 0,  2) - pp, dir, len2, lob, clp, n);

    // 5. Anti-halo : on reste entre le min et le max des 4 pixels proches.
    float3 mn = min(min(f, g), min(j, k));
    float3 mx = max(max(f, g), max(j, k));
    float3 color = clamp(aC / aW, mn, mx);

    return float4(color, 1.0);
}
