#include "formas.h"

static void usar(SDL_Renderer *r, SDL_Color c, double opacidade)
{
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(c.a * opacidade + 0.5));
}

void forma_caixa(SDL_Renderer *r, SDL_Rect a, int raio, SDL_Color cor)
{
    if (a.w <= 0 || a.h <= 0)
        return;
    raio = SDL_min(raio, SDL_min(a.w, a.h) / 2);
    int direita = a.x + a.w - 1, baixo = a.y + a.h - 1;
    usar(r, cor, 1);
    if (a.h > 2 * raio) /* altura zero desenharia uma linha */
        SDL_RenderFillRect(r, &(SDL_Rect){a.x, a.y + raio, a.w,
                                          a.h - 2 * raio});

    for (int i = 0; i < raio; i++) {
        double dy = raio - i - 0.5;
        int j = 0;
        for (; j < raio; j++) {
            double dx = raio - j - 0.5;
            double cobre = raio - SDL_sqrt(dx * dx + dy * dy) + 0.5;
            if (cobre >= 1)
                break;
            if (cobre <= 0)
                continue;
            SDL_Point p[4] = {{a.x + j, a.y + i}, {direita - j, a.y + i},
                              {a.x + j, baixo - i}, {direita - j, baixo - i}};
            usar(r, cor, cobre);
            SDL_RenderDrawPoints(r, p, 4);
        }
        usar(r, cor, 1);
        SDL_Rect faixas[2] = {{a.x + j, a.y + i, a.w - 2 * j, 1},
                              {a.x + j, baixo - i, a.w - 2 * j, 1}};
        SDL_RenderFillRects(r, faixas, 2);
    }
}

void forma_triangulo(SDL_Renderer *r, int x, int y, int metade, SDL_Color cor)
{
    for (int i = -metade; i <= metade; i++) {
        double largura = (metade + 0.5 - SDL_abs(i)) * 1.7;
        int inteira = (int)largura;
        usar(r, cor, 1);
        SDL_RenderFillRect(r, &(SDL_Rect){x, y + i, inteira, 1});
        usar(r, cor, largura - inteira);
        SDL_RenderDrawPoint(r, x + inteira, y + i);
    }
}
