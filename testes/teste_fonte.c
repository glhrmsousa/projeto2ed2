/*
 * Compara os quadros montados em cada modo com o arquivo original e mede o
 * ritmo. Uso: teste_fonte <dados> <raiz> <original.yuv> [quadros] [frio]
 */
#define _POSIX_C_SOURCE 200809L
#include "../src/fonte.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *original;
static uint8_t *esperado;

static double agora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void conferir(Fonte *f, int q, int passo)
{
    bool erro;
    fonte_posicionar(f, q, passo);
    const uint8_t *d = fonte_obter(f, q, true, &erro);
    if (!d || fseeko(original, (off_t)q * QUADRO_BYTES, SEEK_SET) != 0
        || fread(esperado, 1, QUADRO_BYTES, original) != QUADRO_BYTES
        || memcmp(d, esperado, QUADRO_BYTES) != 0) {
        printf("FALHOU: quadro %d\n", q);
        exit(1);
    }
    fonte_soltar(f, q);
}

int main(int argc, char **argv)
{
    static const char *nomes[] = {"original", "dispersao", "folhas"};
    Leitor l;
    Fonte f;
    if (argc < 4 || !(original = fopen(argv[3], "rb"))
        || !leitor_abrir(&l, argv[1], argv[2]) || !fonte_criar(&f, &l, 16, 3))
        return 1;
    esperado = malloc(QUADRO_BYTES);
    int n = argc > 4 ? atoi(argv[4]) : 6, t = f.total_quadros;
    bool frio = argc > 5;

    for (int m = 0; m < LEITURAS; m++) {
        fonte_leitura(&f, (Leitura)m);
        srand(7);
        for (int i = 0; i < n; i++)
            conferir(&f, i % t, 1);
        for (int i = 0; i < n; i++)
            conferir(&f, t - 1 - i % t, -1);
        for (int i = 0; i < n; i++)
            conferir(&f, rand() % t, rand() % 2 ? 3 : -2);

        if (frio)
            posix_fadvise(fileno(l.arvore.dados), 0, 0, POSIX_FADV_DONTNEED);
        fonte_leitura(&f, (Leitura)m);
        int base = t / 2;
        double inicio = agora();
        for (int i = 0; i < n; i++) {
            bool erro;
            int q = (base + i) % t;
            fonte_posicionar(&f, q, 1);
            fonte_obter(&f, q, true, &erro);
            fonte_soltar(&f, q);
        }
        double s = agora() - inicio;
        Medidas md = fonte_medidas(&f);
        printf("%-9s %6.1f fps  %6.1f ms/quadro  %8.0f nos/quadro",
               nomes[m], n / s, md.ms_por_quadro,
               (double)md.nos_lidos / (double)md.quadros);
        if (m == LEITURA_DISPERSAO)
            printf("  %.2f%% de acertos",
                   100.0 * (double)md.acertos / (double)(md.acertos + md.faltas));
        putchar('\n');
    }
    fonte_destruir(&f);
    leitor_fechar(&l);
    free(esperado);
    fclose(original);
    return 0;
}
