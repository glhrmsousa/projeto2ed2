#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L

#include "leitor.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

_Static_assert(sizeof(int) == 4, "o arquivo usa int de 32 bits");
_Static_assert(sizeof(tItem) == 1032, "layout de tItem diferente do arquivo");
_Static_assert(sizeof(No) == 104016, "layout do no diferente do arquivo");
_Static_assert(QUADRO_BYTES % BLOCO_BYTES == 0, "quadro nao alinhado ao bloco");

/* pread nao mexe na posicao do FILE, usada por bmais_buscar. */
static bool ler_trecho(const Leitor *l, int pagina, size_t deslocamento,
                       void *destino, size_t bytes)
{
    if (pagina < 0 || pagina >= l->total_paginas)
        return false;
    int fd = fileno(l->arvore.dados);
    off_t inicio = (off_t)pagina * (off_t)sizeof(No) + (off_t)deslocamento;
    size_t lidos = 0;
    while (lidos < bytes) {
        ssize_t r = pread(fd, (char *)destino + lidos, bytes - lidos,
                          inicio + (off_t)lidos);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        lidos += (size_t)r;
    }
    return true;
}

bool leitor_ler_no(const Leitor *l, int pagina, No *no)
{
    return ler_trecho(l, pagina, 0, no, sizeof *no)
        && no->n >= 0 && no->n <= BMAIS_MAX;
}

int leitor_posicao_item(const No *folha, int chave)
{
    /* As chaves sao sequenciais: quase sempre acerta de primeira. */
    if (folha->n > 0) {
        long palpite = (long)chave - folha->itens[0].chave;
        if (palpite >= 0 && palpite < folha->n
            && folha->itens[palpite].chave == chave)
            return (int)palpite;
    }
    int a = 0, b = folha->n - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        if (folha->itens[m].chave == chave)
            return m;
        if (folha->itens[m].chave < chave)
            a = m + 1;
        else
            b = m - 1;
    }
    return -1;
}

int leitor_indice_folha(const Leitor *l, int chave)
{
    int a = 0, b = l->total_folhas - 1;
    while (a < b) {
        int m = a + (b - a + 1) / 2;
        if (l->folhas[m].chave <= chave)
            a = m;
        else
            b = m - 1;
    }
    return a;
}

bool leitor_ler_item(const Leitor *l, int chave, tItem *item)
{
    if (chave < 0 || chave >= l->total_chaves)
        return false;
    EntradaFolha e = l->folhas[leitor_indice_folha(l, chave)];

    long palpite = (long)chave - e.chave;
    if (e.chave != INT_MIN && palpite >= 0 && palpite < BMAIS_MAX) {
        int n;
        if (!ler_trecho(l, e.pagina, offsetof(No, n), &n, sizeof n))
            return false;
        if (palpite < n
            && ler_trecho(l, e.pagina, offsetof(No, itens)
                              + (size_t)palpite * sizeof *item,
                          item, sizeof *item)
            && item->chave == chave)
            return true;
    }

    No *no = malloc(sizeof *no);
    bool ok = no && leitor_ler_no(l, e.pagina, no);
    int i = ok ? leitor_posicao_item(no, chave) : -1;
    if (i >= 0)
        *item = no->itens[i];
    free(no);
    return i >= 0;
}

/*
 * Visita so os nos internos, lendo apenas cabecalho, chaves e filhos
 * (cerca de 800 bytes de cada no de 104 KB).
 */
static bool indexar(Leitor *l, int pagina, int nivel, int menor)
{
    if (nivel == l->niveis - 1) {
        if (l->total_folhas == l->total_paginas)
            return false; /* mais folhas que paginas: ha um ciclo */
        l->folhas[l->total_folhas++] = (EntradaFolha){menor, pagina};
        return true;
    }

    struct {
        unsigned char eh_folha;
        int n;
        int proxima;
        int chaves[BMAIS_MAX];
    } topo;
    int filhos[BMAIS_MAX + 1];
    _Static_assert(sizeof topo == offsetof(No, itens), "cabecalho do no");
    if (!ler_trecho(l, pagina, 0, &topo, sizeof topo)
        || topo.eh_folha || topo.n < 0 || topo.n > BMAIS_MAX
        || !ler_trecho(l, pagina, offsetof(No, filhos), filhos, sizeof filhos))
        return false;

    for (int i = 0; i <= topo.n; i++)
        if (!indexar(l, filhos[i], nivel + 1, i ? topo.chaves[i - 1] : menor))
            return false;
    return true;
}

static bool montar_indice(Leitor *l)
{
    No *no = malloc(sizeof *no);
    l->folhas = malloc((size_t)l->total_paginas * sizeof *l->folhas);
    bool ok = no && l->folhas;

    /* Desce pela esquerda para conhecer a altura e a menor chave. */
    int pagina = l->arvore.raiz;
    l->niveis = 0;
    while (ok) {
        ok = ++l->niveis <= NIVEIS_MAX && leitor_ler_no(l, pagina, no);
        if (!ok || no->eh_folha)
            break;
        pagina = no->filhos[0];
    }
    ok = ok && no->n > 0
        && indexar(l, l->arvore.raiz, 0, no->itens[0].chave)
        && leitor_ler_no(l, l->folhas[l->total_folhas - 1].pagina, no)
        && no->eh_folha && no->n > 0;
    if (ok) {
        int maior = no->itens[no->n - 1].chave;
        ok = maior >= 0 && maior < INT_MAX;
        l->total_chaves = ok ? maior + 1 : 0;
    }
    free(no);
    return ok;
}

bool leitor_abrir(Leitor *l, const char *dados, const char *raiz)
{
    memset(l, 0, sizeof *l);

    /* bmais_abrir nao e usada: abre para escrita e cria o arquivo se faltar. */
    FILE *f = fopen(raiz, "rb");
    if (!f) {
        fprintf(stderr, "Falha ao abrir %s: %s\n", raiz, strerror(errno));
        return false;
    }
    bool ok = fread(&l->arvore.raiz, sizeof l->arvore.raiz, 1, f) == 1;
    fclose(f);
    if (!ok) {
        fprintf(stderr, "Arquivo de raiz invalido: %s\n", raiz);
        return false;
    }

    l->arvore.dados = fopen(dados, "rb");
    if (!l->arvore.dados) {
        fprintf(stderr, "Falha ao abrir %s: %s\n", dados, strerror(errno));
        return false;
    }

    struct stat st;
    if (fstat(fileno(l->arvore.dados), &st) != 0 || st.st_size <= 0
        || st.st_size % (off_t)sizeof(No) != 0
        || st.st_size / (off_t)sizeof(No) > INT_MAX) {
        fprintf(stderr, "%s nao tem um numero inteiro de nos da arvore "
                        "(copia incompleta?)\n", dados);
        leitor_fechar(l);
        return false;
    }
    l->total_paginas = (int)(st.st_size / (off_t)sizeof(No));

    if (!montar_indice(l)) {
        fprintf(stderr, "Arvore invalida: %s com a raiz %d de %s\n",
                dados, l->arvore.raiz, raiz);
        leitor_fechar(l);
        return false;
    }
    return true;
}

void leitor_fechar(Leitor *l)
{
    if (l->arvore.dados)
        fclose(l->arvore.dados);
    free(l->folhas);
    memset(l, 0, sizeof *l);
}
