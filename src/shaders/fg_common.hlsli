// Code partagé par les shaders de génération d'images (fg_*.hlsl).
//
// Principe : entre l'image précédente (A) et l'image actuelle (B), on
// cherche pour chaque bloc de 16 x 16 pixels le déplacement v tel que
// A(p - v) ressemble à B(p + v). L'image intermédiaire (au milieu, dans
// le temps) vaut alors (A(p - v) + B(p + v)) / 2. Chercher "des deux
// côtés" comme ça évite les trous dans l'image générée.
//
// Pour aller vite, on cherche sur des images en niveaux de gris réduites :
// d'abord au quart de la taille (grands mouvements), puis à la moitié
// (pour affiner).

cbuffer FgParams : register(b0)
{
    uint2 gInSize;    // taille de l'image lue
    uint2 gOutSize;   // taille de l'image écrite
    uint2 gBlocks;    // nombre de blocs de 16 x 16 pixels (pleine taille)
    uint  gIsColor;   // fg_luma : 1 si l'entrée est en couleur
    float gTime;      // fg_interp : moment de l'image créée, entre A (0) et B (1)
};

// Taille d'un bloc, en pixels de l'image au quart et à la moitié.
static const int kBlockQuarter = 4;
static const int kBlockHalf = 8;

// Lit une image en niveaux de gris. Hors de l'image : on prend le bord.
float LoadLuma(Texture2D<float> tex, int2 p, int2 size)
{
    return tex.Load(int3(clamp(p, int2(0, 0), size - 1), 0));
}

// Différence entre A(p - v) et B(p + v) sur un bloc, en moyenne par pixel.
// 'origin' : coin haut-gauche du bloc.
float BlockSad(Texture2D<float> a, Texture2D<float> b, int2 size,
               int2 origin, int blockSize, int2 v)
{
    float sad = 0.0;
    for (int y = 0; y < blockSize; y++) {
        for (int x = 0; x < blockSize; x++) {
            int2 p = origin + int2(x, y);
            sad += abs(LoadLuma(a, p - v, size) - LoadLuma(b, p + v, size));
        }
    }
    return sad / (blockSize * blockSize);
}

// Petit bonus pour les petits déplacements : à ressemblance égale,
// on préfère "ça ne bouge pas" (moins d'artefacts sur les zones unies).
float MotionPenalty(int2 v)
{
    return 0.002 * (abs(v.x) + abs(v.y));
}
