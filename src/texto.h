#ifndef TEXTO_H
#define TEXTO_H

#include <SDL2/SDL.h>
#include <stdbool.h>

bool texto_iniciar(SDL_Renderer *r);
void texto_encerrar(void);
int texto_largura(const char *utf8);
int texto_altura(void);
void texto(SDL_Renderer *r, int x, int y, SDL_Color cor, const char *formato,
           ...) __attribute__((format(printf, 5, 6)));

#endif
