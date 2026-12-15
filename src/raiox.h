#ifndef RAIOX_H
#define RAIOX_H

#include "cache.h"

/* Um no do caminho da raiz ate a folha. */
typedef struct {
    int pagina;
    int opcoes;    /* filhos do no interno ou itens da folha */
    int escolhida;
} Nivel;

typedef struct {
    int chave;
    int niveis;
    Nivel nivel[NIVEIS_MAX];
} CaminhoChave;

/* Refaz a busca da chave registrando por onde passou. */
bool raiox_caminho(Cache *c, int chave, CaminhoChave *caminho);

#endif
