#ifndef FILTROS_H
#define FILTROS_H

#include <stdint.h>

typedef enum {
    FILTRO_NENHUM, FILTRO_CINZA, FILTRO_NEGATIVO, FILTRO_BORDAS,
    FILTRO_MOVIMENTO, FILTROS
} Filtro;

const char *filtro_nome(Filtro f);

/*
 * Aplica o filtro a um quadro yuv420p 4K. y_anterior e a luminancia do quadro
 * exibido antes, usada so pelo filtro de movimento.
 */
void filtro_aplicar(Filtro f, const uint8_t *quadro, const uint8_t *y_anterior,
                    uint8_t *saida);

#endif
