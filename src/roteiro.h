#ifndef ROTEIRO_H
#define ROTEIRO_H

#include <SDL2/SDL.h>
#include <stdbool.h>

/*
 * Roteiro de demonstracao: cada linha tem o instante em segundos e uma acao.
 *   2.0 tecla Space      nome da tecla na SDL
 *   3.0 clique 0.5 0.7   posicao relativa a janela
 *   4.0 foto tela.bmp    salva a janela (feito por quem chama)
 *   9.0 sair
 * Linhas vazias e iniciadas por # sao ignoradas.
 */
typedef struct {
    double quando;
    char acao[16];
    char arg[200];
} PassoRoteiro;

typedef struct {
    PassoRoteiro *passos;
    int total, atual;
} Roteiro;

bool roteiro_ler(Roteiro *r, const char *arquivo);
void roteiro_liberar(Roteiro *r);

/* Envia os eventos vencidos. Devolve o nome do arquivo quando ha uma foto. */
const char *roteiro_avancar(Roteiro *r, double t, SDL_Window *janela);

#endif
