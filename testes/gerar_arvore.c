/*
 * Gera um arquivo conhecido e a arvore B+ correspondente com a implementacao
 * original. Uso: gerar_arvore <dados> <raiz> <original> <bytes> [chave]
 * A chave opcional e removida, para simular uma arvore incompleta.
 */
#include "../src/bmais/bmais.h"

#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 5)
        return 2;
    long restante = atol(argv[4]);
    BMais a;
    FILE *f = fopen(argv[3], "wb");
    if (!f || !bmais_abrir(&a, argv[1], argv[2]))
        return 1;

    srand(42);
    for (int chave = 0; restante > 0; chave++) {
        tItem item = {.chave = chave};
        item.tamanhoDados = restante < 1024 ? (int)restante : 1024;
        for (int i = 0; i < item.tamanhoDados; i++)
            item.dados[i] = (unsigned char)(rand() >> 7);
        if (fwrite(item.dados, 1, (size_t)item.tamanhoDados, f)
                != (size_t)item.tamanhoDados
            || !bmais_inserir(&a, item))
            return 1;
        restante -= item.tamanhoDados;
    }
    if (argc > 5 && !bmais_remover(&a, atoi(argv[5])))
        return 1;
    bmais_fechar(&a);
    return fclose(f) != 0;
}
