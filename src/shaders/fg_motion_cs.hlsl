// Génération d'images - passe 2 : recherche grossière du mouvement,
// sur les images au quart de la taille.
// Un thread par bloc. On essaie tous les déplacements de -8 à +8 pixels
// (au quart), soit jusqu'à 64 pixels pleine taille entre A et B.
// Sortie : xy = déplacement v (en pixels au quart), z = différence.

#include "fg_common.hlsli"

Texture2D<float>    gPrev   : register(t0);  // A, au quart
Texture2D<float>    gCur    : register(t1);  // B, au quart
RWTexture2D<float4> gMotion : register(u0);

static const int kRange = 8;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gBlocks)) {
        return;
    }

    int2 size = int2(gInSize);
    int2 origin = int2(id.xy) * kBlockQuarter;

    int2 best = int2(0, 0);
    float bestSad = BlockSad(gPrev, gCur, size, origin, kBlockQuarter, best);
    float bestScore = bestSad;

    [loop]
    for (int dy = -kRange; dy <= kRange; dy++) {
        for (int dx = -kRange; dx <= kRange; dx++) {
            int2 v = int2(dx, dy);
            float sad = BlockSad(gPrev, gCur, size, origin, kBlockQuarter, v);
            float score = sad + MotionPenalty(v);
            if (score < bestScore) {
                bestScore = score;
                bestSad = sad;
                best = v;
            }
        }
    }

    gMotion[id.xy] = float4(best, bestSad, 0.0);
}
