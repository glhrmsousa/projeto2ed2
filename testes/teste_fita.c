/* Compara a fita com o video original. Uso: teste_fita <dados> <raiz> <yuv> */
#define _POSIX_C_SOURCE 200809L
#include "../src/fita.h"

#include <stdlib.h>
#include <string.h>

static bool igual(FILE *o, int q, long desl, const uint8_t *d, size_t n)
{
    uint8_t b[LARGURA];
    return fseeko(o, (off_t)q * QUADRO_BYTES + desl, SEEK_SET) == 0
        && fread(b, 1, n, o) == n && memcmp(b, d, n) == 0;
}

int main(int argc, char **argv)
{
    static const int linhas[] = {0, 1080, 1300, 1501, 1750, 2159};
    Leitor l;
    Fita f;
    FILE *o = argc > 3 ? fopen(argv[3], "rb") : NULL;
    if (!o || !leitor_abrir(&l, argv[1], argv[2]) || !fita_criar(&f, &l))
        return 1;
    for (int i = 0; i < 6; i++) {
        fita_pedir(&f, 600); /* deve ser abandonada */
        fita_pedir(&f, linhas[i]);
        fita_esperar(&f);
        EstadoFita e = f.estado;
        long y = e.linha, u = LARGURA * ALTURA, v = u + u / 4;
        if (!e.completa || e.linha != linhas[i] / 2 * 2)
            return puts("FALHOU: fita incompleta"), 1;
        for (int q = 0; q < f.quadros; q++)
            if (!igual(o, q, y * LARGURA, f.y + q * LARGURA, LARGURA)
                || (q % 2 == 0
                    && (!igual(o, q, u + y / 2 * 1920, f.u + q / 2 * 1920, 1920)
                        || !igual(o, q, v + y / 2 * 1920, f.v + q / 2 * 1920,
                                  1920))))
                return printf("FALHOU: linha %ld, quadro %d\n", y, q), 1;
        printf("linha %4d: %d buscas (%.3f%% das chaves), %.0f ms\n", e.linha,
               e.buscas, 100.0 * e.buscas / l.total_chaves, e.ms);
    }
    fita_destruir(&f);
    leitor_fechar(&l);
    fclose(o);
    return 0;
}
