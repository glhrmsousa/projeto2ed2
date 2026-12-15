#include "filtros.h"
#include "leitor.h"

#include <stdlib.h>
#include <string.h>

#define Y_BYTES (LARGURA * ALTURA)
#define PRETO 16   /* faixa de video: 16 a 235 */
#define BRANCO 235

const char *filtro_nome(Filtro f)
{
    static const char *nomes[FILTROS] = {"sem filtro", "cinza", "negativo",
                                         "bordas", "movimento"};
    return nomes[f];
}

static uint8_t limitar(int v)
{
    return (uint8_t)(v > BRANCO ? BRANCO : v);
}

/* Gradiente de Sobel, com |gx| + |gy| como magnitude. */
static void bordas(const uint8_t *restrict y, uint8_t *restrict s)
{
    memset(s, PRETO, LARGURA);
    memset(s + Y_BYTES - LARGURA, PRETO, LARGURA);
    for (int l = 1; l < ALTURA - 1; l++) {
        const uint8_t *b = y + l * LARGURA, *a = b - LARGURA, *c = b + LARGURA;
        uint8_t *d = s + l * LARGURA;
        d[0] = d[LARGURA - 1] = PRETO;
        for (int x = 1; x < LARGURA - 1; x++) {
            int gx = a[x + 1] + 2 * b[x + 1] + c[x + 1]
                   - a[x - 1] - 2 * b[x - 1] - c[x - 1];
            int gy = c[x - 1] + 2 * c[x] + c[x + 1]
                   - a[x - 1] - 2 * a[x] - a[x + 1];
            d[x] = limitar(PRETO + (abs(gx) + abs(gy)) / 2);
        }
    }
}

static void movimento(const uint8_t *restrict y, const uint8_t *restrict ant,
                      uint8_t *restrict s)
{
    for (int i = 0; i < Y_BYTES; i++) {
        int d = abs(y[i] - ant[i]) - 4; /* desconta o ruido do sensor */
        s[i] = limitar(PRETO + (d > 0 ? 5 * d : 0));
    }
}

void filtro_aplicar(Filtro f, const uint8_t *quadro, const uint8_t *y_anterior,
                    uint8_t *saida)
{
    if (f == FILTRO_NEGATIVO) {
        for (int i = 0; i < Y_BYTES; i++)
            saida[i] = (uint8_t)(255 - quadro[i]);
        for (int i = Y_BYTES; i < QUADRO_BYTES; i++)
            saida[i] = (uint8_t)(-quadro[i]); /* 256 - v: espelha em 128 */
        return;
    }
    if (f == FILTRO_NENHUM) {
        memcpy(saida, quadro, QUADRO_BYTES);
        return;
    }
    if (f == FILTRO_BORDAS)
        bordas(quadro, saida);
    else if (f == FILTRO_MOVIMENTO)
        movimento(quadro, y_anterior, saida);
    else
        memcpy(saida, quadro, Y_BYTES);
    memset(saida + Y_BYTES, 128, QUADRO_BYTES - Y_BYTES); /* sem cor */
}
