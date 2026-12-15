#include "cache.h"

#include <stdlib.h>
#include <string.h>

#define NENHUM (-1)

/* Dispersao multiplicativa de Knuth: usa os bits altos do produto. */
static int balde(const Cache *c, int pagina)
{
    return (int)(((uint32_t)pagina * UINT32_C(2654435769)) >> (32 - c->bits));
}

bool cache_criar(Cache *c, const Leitor *l, int capacidade)
{
    memset(c, 0, sizeof *c);
    c->leitor = l;
    c->capacidade = capacidade;
    c->bits = 1;
    while ((1 << c->bits) < 2 * capacidade) /* fator de carga de ate 0,5 */
        c->bits++;
    c->nos = malloc((size_t)capacidade * sizeof *c->nos);
    c->entradas = malloc((size_t)capacidade * sizeof *c->entradas);
    c->baldes = malloc(((size_t)1 << c->bits) * sizeof *c->baldes);
    if (!c->nos || !c->entradas || !c->baldes) {
        cache_destruir(c);
        return false;
    }
    cache_esvaziar(c);
    return true;
}

void cache_destruir(Cache *c)
{
    free(c->nos);
    free(c->entradas);
    free(c->baldes);
    memset(c, 0, sizeof *c);
}

void cache_esvaziar(Cache *c)
{
    for (int i = 0; i < 1 << c->bits; i++)
        c->baldes[i] = NENHUM;
    c->usadas = 0;
    c->recente = c->antiga = NENHUM;
    c->acertos = c->faltas = 0;
}

static void tirar_da_lista(Cache *c, int i)
{
    EntradaCache *e = &c->entradas[i];
    if (e->anterior != NENHUM)
        c->entradas[e->anterior].seguinte = e->seguinte;
    else
        c->recente = e->seguinte;
    if (e->seguinte != NENHUM)
        c->entradas[e->seguinte].anterior = e->anterior;
    else
        c->antiga = e->anterior;
}

static void por_na_frente(Cache *c, int i)
{
    c->entradas[i].anterior = NENHUM;
    c->entradas[i].seguinte = c->recente;
    if (c->recente != NENHUM)
        c->entradas[c->recente].anterior = i;
    else
        c->antiga = i;
    c->recente = i;
}

static void tirar_da_tabela(Cache *c, int i)
{
    int *elo = &c->baldes[balde(c, c->entradas[i].pagina)];
    while (*elo != i)
        elo = &c->entradas[*elo].prox_balde;
    *elo = c->entradas[i].prox_balde;
}

const No *cache_obter(Cache *c, int pagina)
{
    int b = balde(c, pagina);
    for (int i = c->baldes[b]; i != NENHUM; i = c->entradas[i].prox_balde) {
        if (c->entradas[i].pagina == pagina) {
            c->acertos++;
            if (i != c->recente) {
                tirar_da_lista(c, i);
                por_na_frente(c, i);
            }
            return &c->nos[i];
        }
    }

    c->faltas++;
    int i;
    if (c->usadas < c->capacidade) {
        i = c->usadas;
    } else {
        i = c->antiga;
        if (c->entradas[i].pagina != NENHUM)
            tirar_da_tabela(c, i);
        c->entradas[i].pagina = NENHUM;
    }
    /* Em erro, a entrada fica na lista, vazia, e sera a proxima a sair. */
    if (!leitor_ler_no(c->leitor, pagina, &c->nos[i]))
        return NULL;
    if (i == c->usadas)
        c->usadas++;
    else
        tirar_da_lista(c, i);
    c->entradas[i].pagina = pagina;
    c->entradas[i].prox_balde = c->baldes[b];
    c->baldes[b] = i;
    por_na_frente(c, i);
    return &c->nos[i];
}

const tItem *cache_buscar(Cache *c, int chave)
{
    int pagina = c->leitor->arvore.raiz;
    for (int nivel = 0; nivel < c->leitor->niveis; nivel++) {
        const No *no = cache_obter(c, pagina);
        if (!no)
            return NULL;
        if (no->eh_folha) {
            int i = leitor_posicao_item(no, chave);
            return i >= 0 ? &no->itens[i] : NULL;
        }
        int i = 0;
        while (i < no->n && chave >= no->chaves[i])
            i++;
        pagina = no->filhos[i];
    }
    return NULL;
}
