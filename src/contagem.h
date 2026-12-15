#ifndef CONTAGEM_H
#define CONTAGEM_H

#include <stdbool.h>
#include <stdint.h>

#define VEICULOS_MAX 128
#define LINHA_CONTAGEM_MIN 1250
#define LINHA_CONTAGEM_MAX 2100

typedef enum { APROXIMA, AFASTA } Sentido;

/* Sombra de um veiculo na fita do tempo: x em pixels, y em quadros. */
typedef struct {
    Sentido sentido;
    int x0, x1, t0, t1;
    int cruzamento; /* quadro em que a sombra cruza a linha */
} Veiculo;

typedef struct {
    Veiculo veiculos[VEICULOS_MAX];
    int total;
    int por_sentido[2];
    bool valida; /* falso fora das linhas em que a pista e conhecida */
} Contagem;

/*
 * Estima quantos veiculos cruzaram a linha. Cada um tem, junto ao chao, uma
 * faixa quase preta (a sombra sob o para-choque) vizinha de asfalto liso.
 * fita tem LARGURA x quadros bytes de luminancia. Falso se faltar memoria.
 */
bool contar_veiculos(const uint8_t *fita, int quadros, int linha, Contagem *c);

#endif
