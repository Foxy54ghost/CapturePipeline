// Agrandissement simple : filtrage bilinéaire du GPU.
// Sert de référence, et pour réduire une image trop grande.

#include "common.hlsli"

float4 main(VSOut i) : SV_Target
{
    float2 uv = (i.pos.xy - gOffset) / gOutputSize;
    return float4(gInput.Sample(gLinear, uv).rgb, 1.0);
}
