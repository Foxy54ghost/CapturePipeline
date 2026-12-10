// Code partagé par tous les shaders.

// Paramètres envoyés par le renderer à chaque passe.
cbuffer Params : register(b0)
{
    float2 gInputSize;   // taille de la texture lue (en pixels)
    float2 gOutputSize;  // taille de la zone dessinée (en pixels)
    float2 gOffset;      // coin haut-gauche de la zone dessinée
    float  gSharpness;   // netteté, déjà convertie pour le shader
    float  gPad;         // remplissage (un cbuffer fait un multiple de 16 octets)
};

Texture2D    gInput  : register(t0);
SamplerState gLinear : register(s0);

struct VSOut
{
    float4 pos : SV_Position;
};

// Numéro du pixel de sortie, en partant de 0 dans la zone dessinée.
int2 OutputPixel(float4 pos)
{
    return int2(pos.xy - gOffset);
}

// Lit un pixel de l'entrée. Hors de l'image : on prend le bord.
float3 LoadClamped(int2 p)
{
    p = clamp(p, int2(0, 0), int2(gInputSize) - 1);
    return gInput.Load(int3(p, 0)).rgb;
}
