#ifndef FORMAS_H
#define FORMAS_H

#include <SDL2/SDL.h>
#include <stdbool.h>

/* Formas com borda suavizada, que a SDL nao oferece. Usam mistura alfa. */

/* Retangulo com cantos arredondados; com raio = metade do lado, um circulo. */
void forma_caixa(SDL_Renderer *r, SDL_Rect area, int raio, SDL_Color cor);

/* Triangulo de "reproduzir", com 2 * metade + 1 pixels de altura. */
void forma_triangulo(SDL_Renderer *r, int x, int y, int metade, SDL_Color cor);

#endif
