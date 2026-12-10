// Vertex shader : un triangle qui couvre tout le viewport.
// Pas de vertex buffer : on utilise juste SV_VertexID = 0, 1, 2.

#include "common.hlsli"

VSOut main(uint id : SV_VertexID)
{
    float2 uv = float2((id << 1) & 2, id & 2);

    VSOut o;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
