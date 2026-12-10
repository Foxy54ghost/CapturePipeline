// Dessine le curseur de la souris par-dessus l'image agrandie.
// La texture du curseur a de la transparence (alpha) : le mélange
// avec l'image en dessous est fait par le GPU (blend state du renderer).

#include "common.hlsli"

float4 main(VSOut i) : SV_Target
{
    float2 uv = (i.pos.xy - gOffset) / gOutputSize;
    return gInput.Sample(gLinear, uv);
}
