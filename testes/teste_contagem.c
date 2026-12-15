/* Fita sintetica com veiculos em posicoes conhecidas e camera em movimento. */
#include "../src/contagem.h"
#include "../src/leitor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define QUADROS 300

static uint8_t fita[QUADROS * LARGURA];

static void retangulo(int x, int l, int q, int d, uint8_t valor)
{
    for (int i = q; i < q + d; i++)
        memset(fita + i * LARGURA + x, valor, (size_t)l);
}

static int conferir(const char *nome, int linha, int aproxima, int afasta)
{
    Contagem c;
    /* Desloca os primeiros quadros, como a camera faz no video. */
    static uint8_t movida[sizeof fita];
    memcpy(movida, fita, sizeof fita);
    for (int q = 0; q < 50; q++)
        memmove(movida + q * LARGURA, fita + q * LARGURA + (50 - q),
                (size_t)(LARGURA - (50 - q)));
    if (!contar_veiculos(movida, QUADROS, linha, &c)
        || c.por_sentido[APROXIMA] != aproxima
        || c.por_sentido[AFASTA] != afasta) {
        printf("FALHOU %s: %d e %d, esperado %d e %d\n", nome,
               c.por_sentido[APROXIMA], c.por_sentido[AFASTA], aproxima,
               afasta);
        return 1;
    }
    return 0;
}

int main(void)
{
    /* Areas fixas com textura; pistas lisas. */
    srand(1);
    for (int x = 0; x < LARGURA; x++) {
        bool pista = (x > 850 && x < 2190) || x > 2560;
        int v = pista ? 100 : 60 + rand() % 120;
        for (int q = 0; q < QUADROS; q++)
            fita[q * LARGURA + x] = (uint8_t)v;
    }
    int erros = conferir("pista vazia", 1640, 0, 0);

    /* Que se aproximam: sombra e depois a carroceria clara. */
    static const int carros[][2] = {{1000, 20}, {1500, 60}, {1900, 100},
                                    {1200, 150}, {1700, 230}};
    for (int i = 0; i < 5; i++) {
        retangulo(carros[i][0], 160, carros[i][1], 6, 25);
        retangulo(carros[i][0], 160, carros[i][1] + 6, 25, 200);
    }
    erros += conferir("cinco se aproximando", 1640, 5, 0);

    /* Que se afastam: carroceria, vidro (3 quadros) e sombra no fim. */
    retangulo(3000, 180, 80, 30, 110);
    retangulo(3000, 180, 85, 3, 25);
    retangulo(3000, 180, 110, 12, 25);
    erros += conferir("um se afastando", 1640, 5, 1);

    /* Estreito demais para ser um veiculo. */
    retangulo(2900, 30, 200, 12, 25);
    erros += conferir("moto ignorada", 1640, 5, 1);
    erros += conferir("linha fora da pista", 400, 0, 0);
    return erros != 0;
}
