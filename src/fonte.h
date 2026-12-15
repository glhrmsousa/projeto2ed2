#ifndef FONTE_H
#define FONTE_H

#include "cache.h"

#include <pthread.h>
#include <stdint.h>

/* Como os blocos de um quadro sao buscados na arvore. */
typedef enum {
    LEITURA_ORIGINAL,  /* bmais_buscar para cada chave */
    LEITURA_DISPERSAO, /* mesma descida, com os nos na cache */
    LEITURA_FOLHAS,    /* indice de folhas, com varias threads */
    LEITURAS
} Leitura;

typedef struct {
    double ms_por_quadro; /* media movel do tempo de montagem */
    uint64_t quadros;
    uint64_t nos_lidos;   /* nos trazidos do arquivo */
    uint64_t acertos, faltas; /* da cache de paginas */
} Medidas;

typedef enum { VAGA_LIVRE, VAGA_LENDO, VAGA_PRONTA, VAGA_ERRO } EstadoVaga;

typedef struct {
    uint8_t *dados;
    int quadro;
    int usos; /* quantos obter sem soltar */
    EstadoVaga estado;
} Vaga;

/*
 * Monta quadros a partir da arvore em segundo plano, adiantando os proximos
 * no sentido da reproducao.
 */
typedef struct {
    Leitor *leitor;
    int total_quadros;
    Vaga *vagas;
    int total_vagas;
    int janela;     /* quantos quadros adiantar */
    int posicao, passo;
    Leitura leitura;
    Medidas medidas;
    Cache cache;    /* usada so pela primeira thread */
    pthread_t *threads;
    int total_threads;
    pthread_mutex_t trava;
    pthread_cond_t ha_trabalho, ha_quadro;
    bool sair;
} Fonte;

bool fonte_criar(Fonte *f, Leitor *l, int vagas, int threads);
void fonte_destruir(Fonte *f);

/* Troca o modo, descarta os quadros prontos e zera as medidas. */
void fonte_leitura(Fonte *f, Leitura leitura);

/* Informa o quadro atual e o passo (negativo ao retroceder). */
void fonte_posicionar(Fonte *f, int quadro, int passo);

/*
 * Devolve o quadro se estiver pronto; com esperar, aguarda a montagem (o
 * quadro precisa ser o posicionado). NULL se nao esta pronto ou se falhou,
 * caso em que *erro fica verdadeiro. Todo quadro obtido deve ser solto.
 */
const uint8_t *fonte_obter(Fonte *f, int quadro, bool esperar, bool *erro);
void fonte_soltar(Fonte *f, int quadro);

Medidas fonte_medidas(Fonte *f);

#endif
