/* Compara o leitor com bmais_buscar. Uso: teste_leitor <dados> <raiz> [passo] */
#include "../src/leitor.h"

#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    Leitor l;
    if (argc < 3 || !leitor_abrir(&l, argv[1], argv[2]))
        return 1;
    int passo = argc > 3 ? atoi(argv[3]) : 1, testadas = 0, ausentes = 0;
    No *no = malloc(sizeof *no);

    for (int i = 1; i < l.total_folhas; i++)
        if (l.folhas[i].chave <= l.folhas[i - 1].chave)
            return puts("indice fora de ordem"), 1;

    for (int k = 0; k < l.total_chaves; k += passo, testadas++) {
        tItem a, b;
        bool x = bmais_buscar(&l.arvore, k, &a);
        bool y = leitor_ler_item(&l, k, &b);
        if (!leitor_ler_no(&l, l.folhas[leitor_indice_folha(&l, k)].pagina, no))
            return puts("folha ilegivel"), 1;
        int p = leitor_posicao_item(no, k);
        ausentes += !x;
        if (x != y || x != (p >= 0)
            || (x && (memcmp(&a, &b, sizeof a)
                      || memcmp(&a, &no->itens[p], sizeof a))))
            return printf("diferenca na chave %d\n", k), 1;
    }
    tItem fora;
    if (leitor_ler_item(&l, -1, &fora)
        || leitor_ler_item(&l, l.total_chaves, &fora))
        return puts("aceitou chave fora do intervalo"), 1;
    printf("%d chaves, %d folhas, %d niveis; %d comparadas, %d ausentes\n",
           l.total_chaves, l.total_folhas, l.niveis, testadas, ausentes);
    free(no);
    leitor_fechar(&l);
    return 0;
}
