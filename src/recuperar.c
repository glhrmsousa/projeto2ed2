/* Recria o arquivo armazenado na arvore B+, a partir da chave 0. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L

#include "leitor.h"

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

typedef enum { MODO_FOLHAS, MODO_BUSCA } Modo;

typedef struct {
    FILE *arquivo; /* NULL quando so verifica */
    uint64_t hash; /* FNV-1a de 64 bits do conteudo */
    uint64_t bytes;
    int inicio;
    int proxima;   /* proxima chave esperada */
    int fim;
    double t_inicio;
    double t_aviso;
} Saida;

static double agora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void uso(const char *programa)
{
    fprintf(stderr,
        "Uso: %s [opcoes] <arquivo.dat> <raiz.dat> <saida.yuv | ->\n"
        "     %s [opcoes] --verificar <arquivo.dat> <raiz.dat>\n\n"
        "  --modo folhas   segue o encadeamento das folhas (padrao)\n"
        "  --modo busca    usa bmais_buscar para cada chave\n"
        "  --quadros A:B   recupera so os quadros de A ate B, inclusive\n"
        "  --verificar     percorre a arvore e calcula o hash sem gravar\n\n"
        "Com '-' o video vai para a saida padrao.\n", programa, programa);
}

static void progresso(Saida *s, bool final)
{
    if (!isatty(STDERR_FILENO))
        return;
    double t = agora(), seg = t - s->t_inicio;
    if (!final && t - s->t_aviso < 0.25)
        return;
    s->t_aviso = t;
    fprintf(stderr, "\r%5.1f%%  %d/%d chaves  %.0f MB/s ",
            100.0 * (s->proxima - s->inicio) / (s->fim - s->inicio),
            s->proxima - s->inicio, s->fim - s->inicio,
            seg > 0 ? (double)s->bytes / 1e6 / seg : 0.0);
    if (final)
        fputc('\n', stderr);
}

/* Confere a sequencia das chaves e entrega os bytes do item. */
static bool emitir(Saida *s, const tItem *item)
{
    if (item->chave != s->proxima) {
        fprintf(stderr, "\nEsperava a chave %d, mas encontrei %d.\n",
                s->proxima, item->chave);
        return false;
    }
    if (item->tamanhoDados < 0 || item->tamanhoDados > BLOCO_BYTES) {
        fprintf(stderr, "\nChave %d com tamanho invalido: %d.\n",
                item->chave, item->tamanhoDados);
        return false;
    }
    size_t n = (size_t)item->tamanhoDados;
    if (s->arquivo && fwrite(item->dados, 1, n, s->arquivo) != n) {
        fprintf(stderr, "\nFalha ao gravar: %s\n", strerror(errno));
        return false;
    }
    for (size_t i = 0; i < n; i++)
        s->hash = (s->hash ^ item->dados[i]) * UINT64_C(1099511628211);
    s->bytes += n;
    s->proxima++;
    return true;
}

static bool por_busca(Leitor *l, Saida *s)
{
    tItem item;
    while (s->proxima < s->fim) {
        if (!bmais_buscar(&l->arvore, s->proxima, &item)) {
            fprintf(stderr, "\nChave %d nao encontrada.\n", s->proxima);
            return false;
        }
        if (!emitir(s, &item))
            return false;
        progresso(s, false);
    }
    return true;
}

static bool por_folhas(Leitor *l, Saida *s)
{
    No *no = malloc(sizeof *no);
    int pagina = l->folhas[leitor_indice_folha(l, s->proxima)].pagina;
    bool ok = no != NULL;

    while (ok && s->proxima < s->fim) {
        int antes = s->proxima;
        if (!leitor_ler_no(l, pagina, no) || !no->eh_folha) {
            fprintf(stderr, "\nFolha invalida na pagina %d, antes da chave "
                            "%d.\n", pagina, s->proxima);
            ok = false;
            break;
        }
        for (int i = 0; ok && i < no->n && s->proxima < s->fim; i++)
            if (no->itens[i].chave >= antes)
                ok = emitir(s, &no->itens[i]);
        /* Sem avanco ha um ciclo no encadeamento ou uma chave ausente. */
        if (ok && s->proxima == antes) {
            fprintf(stderr, "\nChave %d ausente.\n", antes);
            ok = false;
        }
        pagina = no->proxima;
        progresso(s, false);
    }
    free(no);
    return ok;
}

static bool ler_intervalo(const char *texto, int *a, int *b)
{
    char *fim;
    errno = 0;
    long x = strtol(texto, &fim, 10);
    if (fim == texto || *fim != ':')
        return false;
    const char *resto = fim + 1;
    long y = strtol(resto, &fim, 10);
    if (fim == resto || *fim != '\0' || errno != 0
        || x < 0 || y < x || y >= INT32_MAX / BLOCOS_POR_QUADRO - 1)
        return false;
    *a = (int)x;
    *b = (int)y;
    return true;
}

static bool cabe_no_disco(const char *saida, uint64_t bytes)
{
    char pasta[4096];
    snprintf(pasta, sizeof pasta, "%s", saida);
    char *barra = strrchr(pasta, '/');
    if (!barra)
        strcpy(pasta, ".");
    else
        barra[barra == pasta] = '\0';

    struct statvfs v;
    if (statvfs(pasta, &v) != 0)
        return true; /* sem informacao: o erro aparece ao criar a saida */
    uint64_t livre = (uint64_t)v.f_bavail * v.f_frsize;
    if (livre >= bytes)
        return true;
    fprintf(stderr, "Espaco insuficiente: precisa de %.2f GB, ha %.2f GB.\n",
            (double)bytes / 1e9, (double)livre / 1e9);
    return false;
}

/* Grava em <saida>.parcial; o nome final so aparece no arquivo completo. */
static bool preparar_saida(Saida *s, const char *saida, char *parcial, size_t t)
{
    if (access(saida, F_OK) == 0) {
        fprintf(stderr, "%s ja existe; nao vou sobrescrever.\n", saida);
        return false;
    }
    int n = snprintf(parcial, t, "%s.parcial", saida);
    if (n < 0 || (size_t)n >= t) {
        fprintf(stderr, "Nome de saida muito longo.\n");
        return false;
    }
    if (!cabe_no_disco(saida, (uint64_t)(s->fim - s->inicio) * BLOCO_BYTES))
        return false;
    s->arquivo = fopen(parcial, "wb");
    if (!s->arquivo)
        fprintf(stderr, "Falha ao criar %s: %s\n", parcial, strerror(errno));
    return s->arquivo != NULL;
}

int main(int argc, char **argv)
{
    Modo modo = MODO_FOLHAS;
    bool verificar = false, tem_intervalo = false;
    int qa = 0, qb = 0, npos = 0;
    const char *pos[3] = {0};

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--verificar") == 0) {
            verificar = true;
        } else if (strcmp(a, "--modo") == 0 && i + 1 < argc
                   && (strcmp(argv[i + 1], "busca") == 0
                       || strcmp(argv[i + 1], "folhas") == 0)) {
            modo = argv[++i][0] == 'b' ? MODO_BUSCA : MODO_FOLHAS;
        } else if (strcmp(a, "--quadros") == 0 && i + 1 < argc) {
            if (!ler_intervalo(argv[++i], &qa, &qb)) {
                fprintf(stderr, "Intervalo invalido: %s\n", argv[i]);
                return 2;
            }
            tem_intervalo = true;
        } else if ((a[0] == '-' && a[1] != '\0') || npos == 3) {
            uso(argv[0]);
            return 2;
        } else {
            pos[npos++] = a;
        }
    }
    if (npos != (verificar ? 2 : 3)) {
        uso(argv[0]);
        return 2;
    }

    Leitor l;
    if (!leitor_abrir(&l, pos[0], pos[1]))
        return 1;

    Saida s = {.hash = UINT64_C(14695981039346656037), .fim = l.total_chaves};
    if (tem_intervalo) {
        int quadros = l.total_chaves / BLOCOS_POR_QUADRO;
        if (qb >= quadros) {
            fprintf(stderr, "A arvore tem %d quadros completos.\n", quadros);
            leitor_fechar(&l);
            return 1;
        }
        s.inicio = qa * BLOCOS_POR_QUADRO;
        s.fim = (qb + 1) * BLOCOS_POR_QUADRO;
    }
    s.proxima = s.inicio;

    const char *saida = pos[2];
    bool padrao = saida && strcmp(saida, "-") == 0;
    char parcial[4096];
    if (padrao) {
        s.arquivo = stdout;
    } else if (saida && !preparar_saida(&s, saida, parcial, sizeof parcial)) {
        leitor_fechar(&l);
        return 1;
    }

    s.t_inicio = agora();
    bool ok = modo == MODO_BUSCA ? por_busca(&l, &s) : por_folhas(&l, &s);
    progresso(&s, true);
    leitor_fechar(&l);

    if (s.arquivo && (padrao ? fflush(stdout) : fclose(s.arquivo)) != 0) {
        fprintf(stderr, "Falha ao concluir a gravacao: %s\n", strerror(errno));
        ok = false;
    }
    if (saida && !padrao) {
        if (ok && rename(parcial, saida) != 0) {
            fprintf(stderr, "Falha ao criar %s: %s\n", saida, strerror(errno));
            ok = false;
        }
        if (!ok)
            remove(parcial);
    }
    if (!ok)
        return 1;

    fprintf(stderr, "%s: %d chaves, %" PRIu64 " bytes, %.2f quadros 4K, "
                    "%.1f s\nhash FNV-1a: %016" PRIx64 "\n",
            verificar ? "Verificado" : "Recuperado", s.fim - s.inicio, s.bytes,
            (double)s.bytes / QUADRO_BYTES, agora() - s.t_inicio, s.hash);
    return 0;
}
