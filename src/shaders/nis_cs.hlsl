// NVIDIA Image Scaling (NIS) - compute shader
// Adapté de NIS_Main.hlsl du SDK NVIDIA Image Scaling v1.0.3 (licence MIT,
// voir src/third_party/nis/LICENSE.txt).
//
// Agrandit l'image (de 1x à 2x) avec un filtre à 6 coefficients qui suit
// les contours, et la rend plus nette en même temps, en une seule passe.
// Contrairement aux autres shaders, c'est un compute shader : il écrit
// directement dans une texture (out_texture) au lieu de dessiner.

#define NIS_HLSL 1
#define NIS_SCALER 1
#define NIS_HDR_MODE 0

// Taille des blocs traités par groupe de threads (valeurs conseillées
// par NVIDIA pour l'agrandissement, toutes cartes : 32 x 24, 256 threads).
#define NIS_BLOCK_WIDTH 32
#define NIS_BLOCK_HEIGHT 24
#define NIS_THREAD_GROUP_SIZE 256

// Doit correspondre à NISConfig (NIS_Config.h), rempli par le renderer.
cbuffer cb : register(b0)
{
    float kDetectRatio;
    float kDetectThres;
    float kMinContrastRatio;
    float kRatioNorm;

    float kContrastBoost;
    float kEps;
    float kSharpStartY;
    float kSharpScaleY;

    float kSharpStrengthMin;
    float kSharpStrengthScale;
    float kSharpLimitMin;
    float kSharpLimitScale;

    float kScaleX;
    float kScaleY;

    float kDstNormX;
    float kDstNormY;
    float kSrcNormX;
    float kSrcNormY;

    uint kInputViewportOriginX;
    uint kInputViewportOriginY;
    uint kInputViewportWidth;
    uint kInputViewportHeight;

    uint kOutputViewportOriginX;
    uint kOutputViewportOriginY;
    uint kOutputViewportWidth;
    uint kOutputViewportHeight;

    float reserved0;
    float reserved1;
};

SamplerState        samplerLinearClamp : register(s0);
Texture2D           in_texture         : register(t0);
Texture2D           coef_scaler        : register(t1);
Texture2D           coef_usm           : register(t2);
RWTexture2D<float4> out_texture        : register(u0);

#include "../third_party/nis/NIS_Scaler.h"

[numthreads(NIS_THREAD_GROUP_SIZE, 1, 1)]
void main(uint3 blockIdx : SV_GroupID, uint3 threadIdx : SV_GroupThreadID)
{
    NVScaler(blockIdx.xy, threadIdx.x);
}
