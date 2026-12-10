// Génération d'images - passe 3 : on affine le mouvement sur les images
// à la moitié de la taille (deux fois plus précis).
// Pour chaque bloc, on essaie le mouvement grossier du bloc et de ses
// 8 voisins (ça corrige les blocs qui se sont trompés), puis on cherche
// à +/- 2 pixels autour du meilleur.
// Sortie : xy = déplacement v (en pixels à la moitié), z = différence.

#include "fg_common.hlsli"

Texture2D<float>  gPrev   : register(t0);  // A, à la moitié
Texture2D<float>  gCur    : register(t1);  // B, à la moitié
Texture2D<float4> gCoarse : register(t2);  // sortie de fg_motion_cs
RWTexture2D<float4> gMotion : register(u0);

static const int kRefineRange = 2;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gBlocks)) {
        return;
    }

    int2 size = int2(gInSize);
    int2 origin = int2(id.xy) * kBlockHalf;

    // 1. Le meilleur des mouvements voisins (x2 : quart -> moitié).
    int2 center = int2(0, 0);
    float bestScore = BlockSad(gPrev, gCur, size, origin, kBlockHalf, center);
    [loop]
    for (int ny = -1; ny <= 1; ny++) {
        for (int nx = -1; nx <= 1; nx++) {
            int2 n = clamp(int2(id.xy) + int2(nx, ny), int2(0, 0), int2(gBlocks) - 1);
            int2 v = int2(gCoarse.Load(int3(n, 0)).xy) * 2;
            float score = BlockSad(gPrev, gCur, size, origin, kBlockHalf, v) + MotionPenalty(v);
            if (score < bestScore) {
                bestScore = score;
                center = v;
            }
        }
    }

    // 2. Petite recherche autour.
    int2 best = center;
    float bestSad = BlockSad(gPrev, gCur, size, origin, kBlockHalf, best);
    bestScore = bestSad + MotionPenalty(best);
    [loop]
    for (int dy = -kRefineRange; dy <= kRefineRange; dy++) {
        for (int dx = -kRefineRange; dx <= kRefineRange; dx++) {
            int2 v = center + int2(dx, dy);
            float sad = BlockSad(gPrev, gCur, size, origin, kBlockHalf, v);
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
