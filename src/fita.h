#ifndef FITA_H
#define FITA_H

#include "contagem.h"
#include "leitor.h"

#include <pthread.h>
#include <stdint.h>

/*
 * Fita do tempo: a mesma linha de pixels de todos os quadros, empilhada.
 * O eixo x e o do video e o eixo y e o tempo. Como cada chave e acessada
 * diretamente pela arvore, so se leem os poucos blocos que contem a linha.
 */
typedef struct {
    int linha;      /* linha do video, sempre par */
    int prontos;    /* quadros ja lidos */
    int buscas;     /* itens lidos da arvore */
    double ms;
    bool completa, erro;
} EstadoFita;

typedef struct {
    const Leitor *leitor;
    int quadros;
    int altura;     /* quadros, arredondado para par (exigencia do 4:2:0) */
    uint8_t *y;     /* LARGURA x altura */
    uint8_t *u, *v; /* LARGURA/2 x altura/2 */
    EstadoFita estado;
    Contagem contagem; /* valida so com a fita completa */
    int pedida;     /* -1 quando nao ha pedido pendente */
    unsigned versao; /* muda sempre que o conteudo muda */
    bool sair, tem_thread;
    pthread_t thread;
    pthread_mutex_t trava; /* protege todos os campos acima */
    pthread_cond_t ha_pedido, ha_resultado;
} Fita;

bool fita_criar(Fita *f, const Leitor *l);
void fita_destruir(Fita *f);

/* Comeca a montar a fita de outra linha, abandonando a anterior. */
void fita_pedir(Fita *f, int linha);
void fita_esperar(Fita *f);

#endif
