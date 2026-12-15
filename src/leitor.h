#ifndef LEITOR_H
#define LEITOR_H

#include "bmais/bmais.h"

#include <stdbool.h>

#define BLOCO_BYTES 1024
#define LARGURA 3840
#define ALTURA 2160
#define QUADRO_BYTES (LARGURA * ALTURA * 3 / 2)
#define BLOCOS_POR_QUADRO (QUADRO_BYTES / BLOCO_BYTES)
#define NIVEIS_MAX 16

/*
 * Mesmo layout em disco do tNo, que e privado em bmais.c. eh_folha e lido
 * como byte para que um arquivo corrompido nao gere um bool invalido.
 */
typedef struct {
    unsigned char eh_folha;
    int n;
    int proxima;
    int chaves[BMAIS_MAX];
    tItem itens[BMAIS_MAX];
    int filhos[BMAIS_MAX + 1];
} No;

/* Uma folha e a menor chave que pode estar nela. */
typedef struct {
    int chave;
    int pagina;
} EntradaFolha;

/* Acesso somente leitura a uma arvore B+ existente. */
typedef struct {
    BMais arvore;         /* serve para bmais_buscar, nunca para escrita */
    int total_paginas;
    int total_chaves;     /* maior chave + 1 */
    int niveis;
    EntradaFolha *folhas; /* em ordem de chave */
    int total_folhas;
} Leitor;

/* Em caso de falha, escreve o motivo em stderr. */
bool leitor_abrir(Leitor *l, const char *dados, const char *raiz);
void leitor_fechar(Leitor *l);

/* Le e valida um no. Pode ser chamada por varias threads ao mesmo tempo. */
bool leitor_ler_no(const Leitor *l, int pagina, No *no);

/* Posicao, em folhas[], da folha onde a chave deveria estar. */
int leitor_indice_folha(const Leitor *l, int chave);

/* Posicao do item na folha, ou -1. */
int leitor_posicao_item(const No *folha, int chave);

/* Le so os 1032 bytes de um item, sem trazer a folha inteira. */
bool leitor_ler_item(const Leitor *l, int chave, tItem *item);

#endif
