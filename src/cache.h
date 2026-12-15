#ifndef CACHE_H
#define CACHE_H

#include "leitor.h"

#include <stdint.h>

/*
 * Cache de paginas da arvore. Uma tabela de dispersao com encadeamento leva
 * do numero da pagina ao no em memoria; uma lista dupla guarda a ordem de uso
 * e, com a cache cheia, sai a pagina usada ha mais tempo (LRU).
 * Nao e protegida contra acesso simultaneo: cada thread usa a sua.
 */
typedef struct {
    int pagina;
    int prox_balde;      /* proxima entrada do mesmo balde */
    int anterior, seguinte; /* ordem de uso */
} EntradaCache;

typedef struct {
    const Leitor *leitor;
    No *nos;
    EntradaCache *entradas;
    int *baldes;
    int capacidade;
    int bits;            /* a tabela tem 2^bits baldes */
    int usadas;
    int recente, antiga; /* pontas da lista de uso */
    uint64_t acertos;
    uint64_t faltas;
} Cache;

bool cache_criar(Cache *c, const Leitor *l, int capacidade);
void cache_destruir(Cache *c);
void cache_esvaziar(Cache *c);

/* O ponteiro vale ate a proxima chamada. NULL em erro de leitura. */
const No *cache_obter(Cache *c, int pagina);

/* Mesma busca de bmais_buscar, com os nos vindos da cache. */
const tItem *cache_buscar(Cache *c, int chave);

#endif
