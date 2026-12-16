#include "texto.h"
#include "glifos.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static SDL_Texture *atlas;

bool texto_iniciar(SDL_Renderer *r)
{
    Uint32 *px = malloc(sizeof *px * GLIFOS * GLIFO_L * GLIFO_A);
    if (!px)
        return false;
    int i = 0;
    for (int g = 0; g < GLIFOS; g++)
        for (int y = 0; y < GLIFO_A; y++)
            for (int x = 0; x < GLIFO_L; x++, i++) {
                int v = glifo_pixels[i / 2];
                Uint32 a = (Uint32)(i % 2 ? v & 15 : v >> 4) * 17;
                px[y * GLIFOS * GLIFO_L + g * GLIFO_L + x] = a << 24 | 0xFFFFFF;
            }
    atlas = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888,
                              SDL_TEXTUREACCESS_STATIC,
                              GLIFOS * GLIFO_L, GLIFO_A);
    bool ok = atlas
        && SDL_UpdateTexture(atlas, NULL, px, GLIFOS * GLIFO_L * 4) == 0
        && SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND) == 0;
    free(px);
    return ok;
}

void texto_encerrar(void)
{
    if (atlas)
        SDL_DestroyTexture(atlas);
    atlas = NULL;
}

/* Decodifica UTF-8 de ate tres bytes, suficiente para os glifos usados. */
static int proximo_codigo(const unsigned char **p)
{
    int c = *(*p)++;
    int extras = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (extras)
        c &= extras == 2 ? 0x0F : 0x1F;
    while (extras-- > 0 && (**p & 0xC0) == 0x80)
        c = c << 6 | (*(*p)++ & 0x3F);
    return c;
}

static int glifo(int codigo)
{
    int a = 0, b = GLIFOS - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        if (glifo_codigos[m] == codigo)
            return m;
        if (glifo_codigos[m] < codigo)
            a = m + 1;
        else
            b = m - 1;
    }
    return '?' - ' ';
}

int texto_largura(const char *utf8)
{
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)utf8; *p;)
        n += glifo_larguras[glifo(proximo_codigo(&p))];
    return n;
}

int texto_altura(void)
{
    return GLIFO_A;
}

void texto(SDL_Renderer *r, int x, int y, SDL_Color cor,
           const char *formato, ...)
{
    char linha[512];
    va_list args;
    va_start(args, formato);
    vsnprintf(linha, sizeof linha, formato, args);
    va_end(args);

    SDL_SetTextureColorMod(atlas, cor.r, cor.g, cor.b);
    SDL_SetTextureAlphaMod(atlas, cor.a);
    for (const unsigned char *p = (const unsigned char *)linha; *p;) {
        int g = glifo(proximo_codigo(&p));
        SDL_Rect de = {g * GLIFO_L, 0, GLIFO_L, GLIFO_A};
        SDL_Rect para = {x - 1, y, GLIFO_L, GLIFO_A}; /* 1 pixel de folga */
        SDL_RenderCopy(r, atlas, &de, &para);
        x += glifo_larguras[g];
    }
}
