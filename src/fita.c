#define _POSIX_C_SOURCE 200809L

#include "fita.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static double agora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Le bytes do quadro a partir de um deslocamento. Conta os itens lidos. */
static bool ler_trecho(const Leitor *l, int quadro, int deslocamento,
                       uint8_t *destino, int bytes, int *buscas)
{
    int fim = deslocamento + bytes;
    for (int b = deslocamento / BLOCO_BYTES; b * BLOCO_BYTES < fim; b++) {
        tItem item;
        if (!leitor_ler_item(l, quadro * BLOCOS_POR_QUADRO + b, &item)
            || item.tamanhoDados != BLOCO_BYTES)
            return false;
        ++*buscas;
        int a = b * BLOCO_BYTES, de = a > deslocamento ? a : deslocamento;
        int ate = a + BLOCO_BYTES < fim ? a + BLOCO_BYTES : fim;
        memcpy(destino + (de - deslocamento), item.dados + (de - a),
               (size_t)(ate - de));
    }
    return true;
}

/* Devolve falso se outra linha foi pedida ou se a leitura falhou. */
static bool montar(Fita *f, int linha)
{
    uint8_t y[LARGURA], u[LARGURA / 2], v[LARGURA / 2];
    const int base_u = LARGURA * ALTURA, base_v = base_u + base_u / 4;
    const int croma = linha / 2 * (LARGURA / 2);
    double inicio = agora();
    int buscas = 0;

    for (int q = 0; q < f->quadros; q++) {
        bool cor = q % 2 == 0;
        bool ok = ler_trecho(f->leitor, q, linha * LARGURA, y,
                                  sizeof y, &buscas)
            && (!cor
                || (ler_trecho(f->leitor, q, base_u + croma, u,
                                    sizeof u, &buscas)
                    && ler_trecho(f->leitor, q, base_v + croma, v,
                                       sizeof v, &buscas)));

        pthread_mutex_lock(&f->trava);
        bool seguir = ok && f->pedida < 0 && !f->sair;
        if (ok) {
            memcpy(f->y + (size_t)q * LARGURA, y, sizeof y);
            if (cor) {
                memcpy(f->u + (size_t)q / 2 * sizeof u, u, sizeof u);
                memcpy(f->v + (size_t)q / 2 * sizeof v, v, sizeof v);
            }
            f->estado.prontos = q + 1;
        }
        f->estado.erro = !ok;
        f->estado.buscas = buscas;
        f->estado.ms = (agora() - inicio) * 1000;
        f->versao++;
        pthread_mutex_unlock(&f->trava);
        if (!seguir)
            return false;
    }
    return true;
}

static void *trabalhar(void *arg)
{
    Fita *f = arg;
    pthread_mutex_lock(&f->trava);
    for (;;) {
        while (f->pedida < 0 && !f->sair)
            pthread_cond_wait(&f->ha_pedido, &f->trava);
        if (f->sair)
            break;
        int linha = f->pedida;
        f->pedida = -1;
        f->estado = (EstadoFita){.linha = linha};
        memset(&f->contagem, 0, sizeof f->contagem);
        pthread_mutex_unlock(&f->trava);

        bool ok = montar(f, linha);
        Contagem c = {0};
        if (ok) /* so esta thread escreve em f->y */
            contar_veiculos(f->y, f->quadros, linha, &c);

        pthread_mutex_lock(&f->trava);
        f->contagem = c;
        f->estado.completa = ok;
        f->versao++;
        pthread_cond_broadcast(&f->ha_resultado);
    }
    pthread_mutex_unlock(&f->trava);
    return NULL;
}

bool fita_criar(Fita *f, const Leitor *l)
{
    memset(f, 0, sizeof *f);
    f->leitor = l;
    f->quadros = l->total_chaves / BLOCOS_POR_QUADRO;
    f->altura = (f->quadros + 1) / 2 * 2;
    f->pedida = -1;
    pthread_mutex_init(&f->trava, NULL);
    pthread_cond_init(&f->ha_pedido, NULL);
    pthread_cond_init(&f->ha_resultado, NULL);
    size_t n = (size_t)LARGURA * (size_t)f->altura;
    f->y = malloc(n);
    f->u = malloc(n / 4);
    f->v = malloc(n / 4);
    if (f->y && f->u && f->v) {
        memset(f->y, 16, n); /* preto em YUV */
        memset(f->u, 128, n / 4);
        memset(f->v, 128, n / 4);
        f->tem_thread = pthread_create(&f->thread, NULL, trabalhar, f) == 0;
    }
    if (!f->tem_thread)
        fita_destruir(f);
    return f->tem_thread;
}

void fita_destruir(Fita *f)
{
    if (!f->leitor)
        return;
    if (f->tem_thread) {
        pthread_mutex_lock(&f->trava);
        f->sair = true;
        pthread_cond_broadcast(&f->ha_pedido);
        pthread_mutex_unlock(&f->trava);
        pthread_join(f->thread, NULL);
    }
    free(f->y);
    free(f->u);
    free(f->v);
    pthread_cond_destroy(&f->ha_pedido);
    pthread_cond_destroy(&f->ha_resultado);
    pthread_mutex_destroy(&f->trava);
    memset(f, 0, sizeof *f);
}

void fita_pedir(Fita *f, int linha)
{
    if (linha < 0)
        linha = 0;
    if (linha > ALTURA - 2)
        linha = ALTURA - 2;
    pthread_mutex_lock(&f->trava);
    f->pedida = linha / 2 * 2;
    pthread_cond_broadcast(&f->ha_pedido);
    pthread_mutex_unlock(&f->trava);
}

void fita_esperar(Fita *f)
{
    pthread_mutex_lock(&f->trava);
    while (f->pedida >= 0 || (!f->estado.completa && !f->estado.erro))
        pthread_cond_wait(&f->ha_resultado, &f->trava);
    pthread_mutex_unlock(&f->trava);
}
