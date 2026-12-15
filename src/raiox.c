#include "raiox.h"

bool raiox_caminho(Cache *c, int chave, CaminhoChave *caminho)
{
    int pagina = c->leitor->arvore.raiz;
    caminho->chave = chave;
    caminho->niveis = 0;
    while (caminho->niveis < NIVEIS_MAX) {
        const No *no = cache_obter(c, pagina);
        if (!no)
            return false;
        Nivel *n = &caminho->nivel[caminho->niveis++];
        n->pagina = pagina;
        if (no->eh_folha) {
            n->opcoes = no->n;
            n->escolhida = leitor_posicao_item(no, chave);
            return n->escolhida >= 0;
        }
        int i = 0;
        while (i < no->n && chave >= no->chaves[i])
            i++;
        n->opcoes = no->n + 1;
        n->escolhida = i;
        pagina = no->filhos[i];
    }
    return false;
}
