#include "contagem.h"
#include "leitor.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define CELULA 8                    /* pixels agrupados na horizontal */
#define COLUNAS (LARGURA / CELULA)
#define QUADROS_MIN 60
#define DESLOC_MIN (-20)
#define DESLOC_MAX 80
/* Fracoes do brilho tipico do asfalto naquela coluna. */
#define SOMBRA 0.45
#define VARIACAO_ASFALTO 0.22
/* Larguras relativas a de um carro naquela linha. */
#define LARGURA_MIN 0.36
#define CHAO_MIN 0.18
/* Ao se afastar, o vidro traseiro tambem e escuro, mas passa em 3 quadros. */
#define DURACAO_MIN_AFASTA 6

static int comparar(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static int mediana(int *v, int n)
{
    qsort(v, (size_t)n, sizeof *v, comparar);
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

/*
 * A camera se move no inicio. O deslocamento de cada quadro e o que melhor
 * alinha as areas fixas (calcada e canteiro) com a parte final do video.
 */
static void alinhar(const uint8_t *fita, int quadros, int *desloc, int *aux)
{
    enum { N = 480 };
    int coluna[N], n = 0;
    for (int x = 100; x < 700; x += 2)
        coluna[n++] = x;
    for (int x = 2200; x < 2560; x += 2)
        coluna[n++] = x;

    static const int FAIXA = DESLOC_MAX - DESLOC_MIN + 1;
    int inicio = quadros * 2 / 3;
    int ref[N][DESLOC_MAX - DESLOC_MIN + 1];
    for (int i = 0; i < n; i++)
        for (int s = 0; s < FAIXA; s++) {
            for (int q = inicio; q < quadros; q++)
                aux[q - inicio] = fita[q * LARGURA + coluna[i] + s + DESLOC_MIN];
            ref[i][s] = mediana(aux, quadros - inicio);
        }

    for (int q = 0; q < quadros; q++) {
        long melhor = LONG_MAX;
        for (int s = 0; s < FAIXA; s++) {
            long soma = 0;
            for (int i = 0; i < n; i++) {
                int d = abs(fita[q * LARGURA + coluna[i]] - ref[i][s]);
                soma += d < 25 ? d : 25;
            }
            if (soma < melhor) {
                melhor = soma;
                desloc[q] = s + DESLOC_MIN;
            }
        }
    }
}

/* Bordas das pistas, medidas no video com a camera ja parada. */
static void pista(Sentido s, int linha, int *de, int *ate)
{
    double d = linha - 1300;
    double a = s == APROXIMA ? 1390 - 1.46 * d : 2445 + 0.36 * d;
    double b = s == APROXIMA ? 2180 : 3250 + 1.6 * d;
    *de = a < 0 ? 0 : (int)(a / CELULA);
    *ate = b > LARGURA ? COLUNAS : (int)(b / CELULA);
}

/* Uniao-busca com compressao de caminho. */
static int raiz(int *pai, int i)
{
    while (pai[i] != i)
        i = pai[i] = pai[pai[i]];
    return i;
}

static void unir(int *pai, int a, int b)
{
    a = raiz(pai, a);
    b = raiz(pai, b);
    if (a < b)
        pai[b] = a;
    else
        pai[a] = b;
}

typedef struct {
    int t0, t1, x0, x1;
    int chao; /* colunas com asfalto liso do lado em que o veiculo chega */
} Regiao;

static bool eh_asfalto(const int *brilho, const int *fundo, int quadros,
                       Sentido s, int primeiro, int ultimo, int x)
{
    static const int distancias[] = {4, 7};
    for (int i = 0; i < 2; i++) {
        int q = s == APROXIMA ? primeiro - distancias[i]
                              : ultimo + distancias[i];
        if (q < 0 || q >= quadros
            || abs(brilho[q * COLUNAS + x] - fundo[x])
                   >= VARIACAO_ASFALTO * fundo[x])
            return false;
    }
    return true;
}

static void contar_pista(const int *brilho, const int *fundo, int quadros,
                         int linha, Sentido s, const int *desloc,
                         int *pai, Regiao *regioes, Contagem *c)
{
    int de, ate, n = quadros * COLUNAS;
    pista(s, linha, &de, &ate);

    for (int i = 0; i < n; i++) {
        int x = i % COLUNAS;
        bool escuro = x >= de && x < ate && brilho[i] < SOMBRA * fundo[x];
        pai[i] = escuro ? i : -1;
        if (!escuro)
            continue;
        if (x > 0 && pai[i - 1] >= 0)
            unir(pai, i, i - 1);
        for (int dx = -1; i >= COLUNAS && dx <= 1; dx++)
            if (x + dx >= 0 && x + dx < COLUNAS && pai[i - COLUNAS + dx] >= 0)
                unir(pai, i, i - COLUNAS + dx);
    }

    for (int i = 0; i < n; i++)
        regioes[i] = (Regiao){INT_MAX, -1, INT_MAX, -1, 0};
    for (int i = 0; i < n; i++) {
        if (pai[i] < 0)
            continue;
        Regiao *r = &regioes[raiz(pai, i)];
        int q = i / COLUNAS, x = i % COLUNAS;
        if (q < r->t0) r->t0 = q;
        if (q > r->t1) r->t1 = q;
        if (x < r->x0) r->x0 = x;
        if (x > r->x1) r->x1 = x;
    }
    /* Em cada coluna da regiao, olha o chao antes ou depois da sombra. */
    for (int i = 0; i < n; i++) {
        if (pai[i] != i)
            continue;
        Regiao *r = &regioes[i];
        for (int x = r->x0; x <= r->x1; x++) {
            int primeiro = -1, ultimo = -1;
            for (int q = r->t0; q <= r->t1; q++)
                if (pai[q * COLUNAS + x] >= 0
                    && raiz(pai, q * COLUNAS + x) == i) {
                    if (primeiro < 0)
                        primeiro = q;
                    ultimo = q;
                }
            if (primeiro >= 0)
                r->chao += eh_asfalto(brilho, fundo, quadros, s, primeiro,
                                      ultimo, x);
        }
    }

    double carro = (linha - 900) * 0.47 / CELULA; /* largura em celulas */
    for (int i = 0; i < n && c->total < VEICULOS_MAX; i++) {
        Regiao r = regioes[i];
        if (pai[i] != i || r.x1 - r.x0 + 1 < LARGURA_MIN * carro
            || r.chao < CHAO_MIN * carro
            || (s == AFASTA && r.t1 - r.t0 + 1 < DURACAO_MIN_AFASTA))
            continue;
        int t = s == APROXIMA ? r.t0 : r.t1;
        c->veiculos[c->total++] = (Veiculo){
            .sentido = s, .t0 = r.t0, .t1 = r.t1, .cruzamento = t,
            .x0 = r.x0 * CELULA - desloc[t],
            .x1 = (r.x1 + 1) * CELULA - desloc[t]};
        c->por_sentido[s]++;
    }
}

bool contar_veiculos(const uint8_t *fita, int quadros, int linha, Contagem *c)
{
    memset(c, 0, sizeof *c);
    if (quadros < QUADROS_MIN || linha < LINHA_CONTAGEM_MIN
        || linha > LINHA_CONTAGEM_MAX)
        return true;

    size_t n = (size_t)quadros * COLUNAS;
    int *brilho = malloc(n * sizeof *brilho);
    int *pai = malloc(n * sizeof *pai);
    Regiao *regioes = malloc(n * sizeof *regioes);
    int *desloc = malloc((size_t)quadros * sizeof *desloc);
    int *aux = malloc((size_t)quadros * sizeof *aux);
    bool ok = brilho && pai && regioes && desloc && aux;

    if (ok) {
        alinhar(fita, quadros, desloc, aux);
        for (int q = 0; q < quadros; q++)
            for (int x = 0; x < COLUNAS; x++) {
                int soma = 0;
                for (int i = 0; i < CELULA; i++) {
                    int o = x * CELULA + i - desloc[q];
                    o = o < 0 ? 0 : o >= LARGURA ? LARGURA - 1 : o;
                    soma += fita[q * LARGURA + o];
                }
                brilho[q * COLUNAS + x] = soma;
            }
        int fundo[COLUNAS];
        for (int x = 0; x < COLUNAS; x++) {
            for (int q = 0; q < quadros; q++)
                aux[q] = brilho[q * COLUNAS + x];
            fundo[x] = mediana(aux, quadros);
        }
        contar_pista(brilho, fundo, quadros, linha, APROXIMA, desloc, pai,
                     regioes, c);
        contar_pista(brilho, fundo, quadros, linha, AFASTA, desloc, pai,
                     regioes, c);
        c->valida = true;
    }
    free(brilho);
    free(pai);
    free(regioes);
    free(desloc);
    free(aux);
    return ok;
}
