// Génération d'images - passe 4 : crée l'image intermédiaire, pleine taille.
//
// Pour chaque pixel p, on essaie plusieurs déplacements v :
//   - "immobile" (v = 0) : indispensable pour l'interface du jeu (HUD,
//     viseur, mini-carte...), qui ne bouge pas même quand le décor bouge ;
//   - le mouvement des 4 blocs les plus proches : pour les bords des
//     objets, qui sont à cheval entre deux blocs.
// Pour chacun, on compare A(q - v) et B(q + v) sur les 3 x 3 pixels autour
// de p, et on garde celui qui colle le mieux. L'image vaut alors
// (A(p - v) + B(p + v)) / 2.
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

float3 LoadColor(Texture2D tex, int2 p)
{
    return tex.Load(int3(clamp(p, int2(0, 0), int2(gOutSize) - 1), 0)).rgb;
}

float Luma(float3 c)
{
    return dot(c, float3(0.299, 0.587, 0.114));
}

// Différence moyenne entre A(q - v) et B(q + v) sur les 3 x 3 pixels autour de p.
float LocalError(int2 p, int2 v)
{
    float error = 0.0;
    [unroll]
    for (int y = -1; y <= 1; y++) {
        [unroll]
        for (int x = -1; x <= 1; x++) {
            int2 q = p + int2(x, y);
            error += abs(Luma(LoadColor(gPrev, q - v)) - Luma(LoadColor(gCur, q + v)));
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
    int2 bestV = int2(0, 0);
    float bestError = LocalError(p, bestV) - kStaticBonus;

    [unroll]
    for (int i = 0; i < 4; i++) {
        int2 b = clamp(b0 + int2(i & 1, i >> 1), int2(0, 0), maxBlock);
        // Mouvement en pixels à la moitié -> pleine taille.
        int2 v = int2(gMotion.Load(int3(b, 0)).xy) * 2;
        float error = LocalError(p, v);
        if (error < bestError) {
            bestError = error;
            bestV = v;
        }
    }

    float3 a = LoadColor(gPrev, p - bestV);
    float3 b = LoadColor(gCur, p + bestV);
    float3 compensated = (a + b) * 0.5;

    float3 blended = (LoadColor(gPrev, p) + LoadColor(gCur, p)) * 0.5;

    float distrust = saturate((max(bestError, 0.0) - kTrustLimit) / kTrustRange);
    gOutput[id.xy] = float4(lerp(compensated, blended, distrust), 1.0);
}
