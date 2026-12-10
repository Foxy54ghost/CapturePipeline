// Génération d'images - passe 4 : crée l'image intermédiaire, pleine taille.
//
// Pour chaque pixel p, on essaie plusieurs déplacements v :
//   - "immobile" (v = 0) : indispensable pour l'interface du jeu (HUD,
//     viseur, mini-carte...), qui ne bouge pas même quand le décor bouge ;
//   - le mouvement des 4 blocs les plus proches : pour les bords des
//     objets, qui sont à cheval entre deux blocs.
// v est le déplacement de A jusqu'au milieu (de A à B : 2v). Pour une image
// au moment t (0 = A, 1 = B ; 0,5 pour x2, 1/3 et 2/3 pour x3), le point
// p vient de A(p - 2t.v) et va vers B(p + 2(1-t).v).
// Pour chaque candidat, on compare ces deux points sur les 3 x 3 pixels
// autour de p, et on garde celui qui colle le mieux. L'image vaut alors
// le mélange des deux, pondéré par t.
// Si même le meilleur colle mal, on revient à un simple mélange de A et B,
// moins net mais sans déformation.

#include "fg_common.hlsli"

Texture2D           gPrev    : register(t0);  // A, couleur, pleine taille
Texture2D           gCur     : register(t1);  // B, couleur, pleine taille
Texture2D<float4>   gMotion  : register(t2);  // sortie de fg_refine_cs
SamplerState        gLinear  : register(s0);
RWTexture2D<float4> gOutput  : register(u0);

// Différence moyenne (0 à 1) à partir de laquelle on se méfie du mouvement.
static const float kTrustLimit = 0.04;
static const float kTrustRange = 0.08;

// Petit avantage donné à "immobile" : à ressemblance presque égale,
// on garde l'interface parfaitement nette.
static const float kStaticBonus = 0.004;

// Lit une image à une position en pixels (pas forcément entière).
float3 SampleColor(Texture2D tex, float2 p)
{
    return tex.SampleLevel(gLinear, (p + 0.5) / float2(gOutSize), 0).rgb;
}

float Luma(float3 c)
{
    return dot(c, float3(0.299, 0.587, 0.114));
}

// Différence moyenne entre A(q - 2t.v) et B(q + 2(1-t).v) sur les 3 x 3
// pixels autour de p.
float LocalError(int2 p, float2 v)
{
    float2 va = v * (2.0 * gTime);
    float2 vb = v * (2.0 * (1.0 - gTime));
    float error = 0.0;
    [unroll]
    for (int y = -1; y <= 1; y++) {
        [unroll]
        for (int x = -1; x <= 1; x++) {
            float2 q = float2(p + int2(x, y));
            error += abs(Luma(SampleColor(gPrev, q - va)) - Luma(SampleColor(gCur, q + vb)));
        }
    }
    return error / 9.0;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gOutSize)) {
        return;
    }

    int2 p = int2(id.xy);

    // Les 4 blocs les plus proches (un bloc = 16 pixels).
    float2 blockPos = (float2(p) + 0.5) / 16.0 - 0.5;
    int2 b0 = int2(floor(blockPos));
    int2 maxBlock = int2(gBlocks) - 1;

    // Candidat 0 : immobile.
    float2 bestV = float2(0.0, 0.0);
    float bestError = LocalError(p, bestV) - kStaticBonus;

    [unroll]
    for (int i = 0; i < 4; i++) {
        int2 b = clamp(b0 + int2(i & 1, i >> 1), int2(0, 0), maxBlock);
        // Mouvement en pixels à la moitié -> pleine taille.
        float2 v = gMotion.Load(int3(b, 0)).xy * 2.0;
        float error = LocalError(p, v);
        if (error < bestError) {
            bestError = error;
            bestV = v;
        }
    }

    float2 pos = float2(p);
    float3 a = SampleColor(gPrev, pos - bestV * (2.0 * gTime));
    float3 b = SampleColor(gCur, pos + bestV * (2.0 * (1.0 - gTime)));
    float3 compensated = lerp(a, b, gTime);

    float3 blended = lerp(SampleColor(gPrev, pos), SampleColor(gCur, pos), gTime);

    float distrust = saturate((max(bestError, 0.0) - kTrustLimit) / kTrustRange);
    gOutput[id.xy] = float4(lerp(compensated, blended, distrust), 1.0);
}
