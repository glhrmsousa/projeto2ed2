/* Imprime a contagem de cada linha. Uso: contar <dados> <raiz> [-v] linha... */
#include "../src/fita.h"

#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    Leitor l;
    Fita f;
    if (argc < 4 || !leitor_abrir(&l, argv[1], argv[2]) || !fita_criar(&f, &l))
        return 1;
    bool v = strcmp(argv[3], "-v") == 0;
    for (int i = 3 + v; i < argc; i++) {
        fita_pedir(&f, atoi(argv[i]));
        fita_esperar(&f);
        Contagem c = f.contagem;
        printf("%d E %d O %d\n", f.estado.linha, c.por_sentido[APROXIMA],
               c.por_sentido[AFASTA]);
        for (int j = 0; v && j < c.total; j++)
            printf("   %c quadros %d-%d, x %d-%d\n",
                   c.veiculos[j].sentido == APROXIMA ? 'E' : 'O',
                   c.veiculos[j].t0, c.veiculos[j].t1, c.veiculos[j].x0,
                   c.veiculos[j].x1);
    }
    fita_destruir(&f);
    leitor_fechar(&l);
    return 0;
}
