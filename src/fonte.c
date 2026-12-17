#define _POSIX_C_SOURCE 200809L

#include "fonte.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PAGINAS_CACHE 512 /* cerca de 53 MB, ou dois quadros */
#define RESERVADAS 3      /* vagas fora da janela: quadros em uso */

static double agora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static bool por_original(Fonte *f, int inicio, uint8_t *destino, uint64_t *nos)
{
    tItem item;
    for (int i = 0; i < BLOCOS_POR_QUADRO; i++) {
        if (!bmais_buscar(&f->leitor->arvore, inicio + i, &item)
            || item.tamanhoDados != BLOCO_BYTES)
            return false;
        memcpy(destino + (size_t)i * BLOCO_BYTES, item.dados, BLOCO_BYTES);
    }
    *nos += (uint64_t)BLOCOS_POR_QUADRO * (uint64_t)f->leitor->niveis;
    return true;
}

static bool por_dispersao(Fonte *f, int inicio, uint8_t *destino, uint64_t *nos)
{
    uint64_t antes = f->cache.faltas;
    for (int i = 0; i < BLOCOS_POR_QUADRO; i++) {
        const tItem *item = cache_buscar(&f->cache, inicio + i);
        if (!item || item->tamanhoDados != BLOCO_BYTES)
            return false;
        memcpy(destino + (size_t)i * BLOCO_BYTES, item->dados, BLOCO_BYTES);
    }
    *nos += f->cache.faltas - antes;
    return true;
}

static bool por_folhas(Fonte *f, int inicio, uint8_t *destino, uint64_t *nos,
                       No *no)
{
    const Leitor *l = f->leitor;
    int fim = inicio + BLOCOS_POR_QUADRO, esperada = inicio;
    for (int i = leitor_indice_folha(l, inicio); esperada < fim; i++) {
        if (i >= l->total_folhas
            || !leitor_ler_no(l, l->folhas[i].pagina, no) || !no->eh_folha)
            return false;
        ++*nos;
        for (int j = 0; j < no->n && esperada < fim; j++) {
            const tItem *item = &no->itens[j];
            if (item->chave < inicio)
                continue;
            if (item->chave != esperada || item->tamanhoDados != BLOCO_BYTES)
                return false;
            memcpy(destino + (size_t)(esperada - inicio) * BLOCO_BYTES,
                   item->dados, BLOCO_BYTES);
            esperada++;
        }
    }
    return true;
}

static Vaga *vaga_do_quadro(Fonte *f, int quadro)
{
    for (int i = 0; i < f->total_vagas; i++)
        if (f->vagas[i].estado != VAGA_LIVRE && f->vagas[i].quadro == quadro)
            return &f->vagas[i];
    return NULL;
}

/* Da a volta no fim: deixa pronto o comeco, para o video recomecar logo. */
static int quadro_da_janela(const Fonte *f, int i)
{
    long q = (f->posicao + (long)i * f->passo) % f->total_quadros;
    return (int)(q < 0 ? q + f->total_quadros : q);
}

static bool esta_na_janela(const Fonte *f, int quadro)
{
    for (int i = 0; i < f->janela; i++)
        if (quadro_da_janela(f, i) == quadro)
            return true;
    return false;
}

/* Reserva uma vaga para o quadro mais urgente que ainda falta. */
static Vaga *escolher_trabalho(Fonte *f)
{
    for (int i = 0; i < f->janela; i++) {
        int quadro = quadro_da_janela(f, i);
        if (vaga_do_quadro(f, quadro))
            continue;
        for (int j = 0; j < f->total_vagas; j++) {
            Vaga *v = &f->vagas[j];
            if (v->estado == VAGA_LIVRE
                || (v->estado != VAGA_LENDO && v->usos == 0
                    && !esta_na_janela(f, v->quadro))) {
                v->quadro = quadro;
                v->estado = VAGA_LENDO;
                v->usos = 0;
                return v;
            }
        }
        return NULL;
    }
    return NULL;
}

typedef struct {
    Fonte *fonte;
    int numero;
} ArgThread;

static void *trabalhar(void *arg)
{
    ArgThread a = *(ArgThread *)arg;
    Fonte *f = a.fonte;
    free(arg);
    No *no = malloc(sizeof *no);

    pthread_mutex_lock(&f->trava);
    while (!f->sair) {
        /* O FILE de bmais_buscar e a cache sao so da thread 0. */
        Vaga *v = a.numero == 0 || f->leitura == LEITURA_FOLHAS
                      ? escolher_trabalho(f) : NULL;
        if (!v) {
            pthread_cond_wait(&f->ha_trabalho, &f->trava);
            continue;
        }
        Leitura leitura = f->leitura;
        int inicio = v->quadro * BLOCOS_POR_QUADRO;
        pthread_mutex_unlock(&f->trava);

        uint64_t nos = 0;
        bool ok;
        double t = agora();
        if (leitura == LEITURA_ORIGINAL)
            ok = por_original(f, inicio, v->dados, &nos);
        else if (leitura == LEITURA_DISPERSAO)
            ok = por_dispersao(f, inicio, v->dados, &nos);
        else
            ok = no && por_folhas(f, inicio, v->dados, &nos, no);
        double ms = (agora() - t) * 1000;

        pthread_mutex_lock(&f->trava);
        v->estado = ok ? VAGA_PRONTA : VAGA_ERRO;
        if (leitura == f->leitura) {
            Medidas *m = &f->medidas;
            m->ms_por_quadro = m->quadros
                ? 0.9 * m->ms_por_quadro + 0.1 * ms : ms;
            m->quadros++;
            m->nos_lidos += nos;
            if (leitura == LEITURA_DISPERSAO) {
                m->acertos = f->cache.acertos;
                m->faltas = f->cache.faltas;
            }
        }
        pthread_cond_broadcast(&f->ha_quadro);
    }
    pthread_mutex_unlock(&f->trava);
    free(no);
    return NULL;
}

bool fonte_criar(Fonte *f, Leitor *l, int vagas, int threads)
{
    memset(f, 0, sizeof *f);
    f->leitor = l;
    f->total_quadros = l->total_chaves / BLOCOS_POR_QUADRO;
    f->passo = 1;
    f->leitura = LEITURA_FOLHAS;
    pthread_mutex_init(&f->trava, NULL);
    pthread_cond_init(&f->ha_trabalho, NULL);
    pthread_cond_init(&f->ha_quadro, NULL);
    if (f->total_quadros < 1) {
        fprintf(stderr, "A arvore nao tem nem um quadro 4K completo.\n");
        return false;
    }

    f->total_vagas = vagas > RESERVADAS ? vagas : RESERVADAS + 1;
    f->janela = f->total_vagas - RESERVADAS;
    f->vagas = calloc((size_t)f->total_vagas, sizeof *f->vagas);
    f->threads = calloc((size_t)threads, sizeof *f->threads);
    bool ok = f->vagas && f->threads
        && cache_criar(&f->cache, l, PAGINAS_CACHE);
    for (int i = 0; ok && i < f->total_vagas; i++)
        ok = (f->vagas[i].dados = malloc(QUADRO_BYTES)) != NULL;
    for (int i = 0; ok && i < threads; i++) {
        ArgThread *a = malloc(sizeof *a);
        ok = a != NULL;
        if (!ok)
            break;
        *a = (ArgThread){f, i};
        if (pthread_create(&f->threads[i], NULL, trabalhar, a) != 0) {
            free(a);
            ok = i > 0; /* basta uma thread para funcionar */
            break;
        }
        f->total_threads++;
    }
    if (!ok) {
        fprintf(stderr, "Memoria ou threads insuficientes.\n");
        fonte_destruir(f);
    }
    return ok;
}

void fonte_destruir(Fonte *f)
{
    pthread_mutex_lock(&f->trava);
    f->sair = true;
    pthread_cond_broadcast(&f->ha_trabalho);
    pthread_mutex_unlock(&f->trava);
    for (int i = 0; i < f->total_threads; i++)
        pthread_join(f->threads[i], NULL);
    for (int i = 0; f->vagas && i < f->total_vagas; i++)
        free(f->vagas[i].dados);
    free(f->vagas);
    free(f->threads);
    cache_destruir(&f->cache);
    pthread_cond_destroy(&f->ha_trabalho);
    pthread_cond_destroy(&f->ha_quadro);
    pthread_mutex_destroy(&f->trava);
    memset(f, 0, sizeof *f);
}

void fonte_leitura(Fonte *f, Leitura leitura)
{
    pthread_mutex_lock(&f->trava);
    f->leitura = leitura;
    memset(&f->medidas, 0, sizeof f->medidas);
    for (int i = 0; i < f->total_vagas; i++)
        if (f->vagas[i].estado != VAGA_LENDO && f->vagas[i].usos == 0)
            f->vagas[i].estado = VAGA_LIVRE;
    pthread_cond_broadcast(&f->ha_trabalho);
    pthread_mutex_unlock(&f->trava);
}

void fonte_posicionar(Fonte *f, int quadro, int passo)
{
    pthread_mutex_lock(&f->trava);
    f->posicao = quadro;
    f->passo = passo ? passo : 1;
    pthread_cond_broadcast(&f->ha_trabalho);
    pthread_mutex_unlock(&f->trava);
}

const uint8_t *fonte_obter(Fonte *f, int quadro, bool esperar, bool *erro)
{
    const uint8_t *dados = NULL;
    *erro = false;
    pthread_mutex_lock(&f->trava);
    for (;;) {
        Vaga *v = vaga_do_quadro(f, quadro);
        if (v && v->estado == VAGA_PRONTA) {
            v->usos++;
            dados = v->dados;
            break;
        }
        if (v && v->estado == VAGA_ERRO) {
            *erro = true;
            break;
        }
        if (!esperar)
            break;
        pthread_cond_wait(&f->ha_quadro, &f->trava);
    }
    pthread_mutex_unlock(&f->trava);
    return dados;
}

void fonte_soltar(Fonte *f, int quadro)
{
    pthread_mutex_lock(&f->trava);
    Vaga *v = vaga_do_quadro(f, quadro);
    if (v && v->usos > 0)
        v->usos--;
    pthread_cond_broadcast(&f->ha_trabalho);
    pthread_mutex_unlock(&f->trava);
}

Medidas fonte_medidas(Fonte *f)
{
    pthread_mutex_lock(&f->trava);
    Medidas m = f->medidas;
    pthread_mutex_unlock(&f->trava);
    return m;
}
