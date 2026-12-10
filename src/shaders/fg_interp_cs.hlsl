// Génération d'images - passe 4 : crée l'image intermédiaire, pleine taille.
// Pour chaque pixel p, on lit le mouvement v (lissé entre les blocs voisins
// grâce au filtrage bilinéaire) et on mélange A(p - v) et B(p + v).
// Là où le mouvement est mal trouvé (grosse différence), on revient
// à un simple mélange de A et B, moins net mais sans déformation.

#include "fg_common.hlsli"

Texture2D           gPrev    : register(t0);  // A, couleur, pleine taille
Texture2D           gCur     : register(t1);  // B, couleur, pleine taille
Texture2D<float4>   gMotion  : register(t2);  // sortie de fg_refine_cs
SamplerState        gLinear  : register(s0);
RWTexture2D<float4> gOutput  : register(u0);

// Différence moyenne (0 à 1) à partir de laquelle on se méfie du mouvement.
static const float kTrustLimit = 0.03;
static const float kTrustRange = 0.06;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gOutSize)) {
        return;
    }

    float2 size = float2(gOutSize);
    float2 pos = float2(id.xy) + 0.5;

    // Un bloc fait 16 pixels pleine taille.
    float2 motionUv = pos / (float2(gBlocks) * 16.0);
    float4 motion = gMotion.SampleLevel(gLinear, motionUv, 0);
    float2 v = motion.xy * 2.0; // pixels à la moitié -> pleine taille

    float3 a = gPrev.SampleLevel(gLinear, (pos - v) / size, 0).rgb;
    float3 b = gCur.SampleLevel(gLinear, (pos + v) / size, 0).rgb;
    float3 compensated = (a + b) * 0.5;

    float3 a0 = gPrev.Load(int3(id.xy, 0)).rgb;
    float3 b0 = gCur.Load(int3(id.xy, 0)).rgb;
    float3 blended = (a0 + b0) * 0.5;

    float distrust = saturate((motion.z - kTrustLimit) / kTrustRange);
    gOutput[id.xy] = float4(lerp(compensated, blended, distrust), 1.0);
}
