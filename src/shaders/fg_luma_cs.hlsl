// Génération d'images - passe 1 : image en niveaux de gris, deux fois
// plus petite. Utilisée deux fois : pleine taille -> moitié (gIsColor = 1),
// puis moitié -> quart (gIsColor = 0).

#include "fg_common.hlsli"

Texture2D          gInput  : register(t0);
RWTexture2D<float> gOutput : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gOutSize)) {
        return;
    }

    // Moyenne des 4 pixels (2 x 2) correspondants.
    float sum = 0.0;
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 2; x++) {
            int2 p = min(int2(id.xy) * 2 + int2(x, y), int2(gInSize) - 1);
            float4 c = gInput.Load(int3(p, 0));
            sum += gIsColor ? dot(c.rgb, float3(0.299, 0.587, 0.114)) : c.r;
        }
    }
    gOutput[id.xy] = sum * 0.25;
}
