#include "roteiro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool roteiro_ler(Roteiro *r, const char *arquivo)
{
    memset(r, 0, sizeof *r);
    FILE *f = fopen(arquivo, "r");
    if (!f) {
        fprintf(stderr, "Falha ao abrir o roteiro %s\n", arquivo);
        return false;
    }
    char linha[300];
    bool ok = true;
    for (int n = 1; ok && fgets(linha, sizeof linha, f); n++) {
        PassoRoteiro p = {0};
        if (linha[strspn(linha, " \t\r\n")] == '\0' || linha[0] == '#')
            continue;
        ok = sscanf(linha, "%lf %15s %199[^\r\n]", &p.quando, p.acao, p.arg) >= 2
            && (strcmp(p.acao, "sair") == 0
                || (strcmp(p.acao, "foto") == 0 && p.arg[0])
                || (strcmp(p.acao, "clique") == 0 && p.arg[0])
                || (strcmp(p.acao, "tecla") == 0
                    && SDL_GetKeyFromName(p.arg) != SDLK_UNKNOWN));
        PassoRoteiro *novo = ok
            ? realloc(r->passos, (size_t)(r->total + 1) * sizeof p) : NULL;
        if (!novo) {
            fprintf(stderr, "%s:%d: passo invalido\n", arquivo, n);
            ok = false;
            break;
        }
        r->passos = novo;
        r->passos[r->total++] = p;
    }
    fclose(f);
    if (!ok)
        roteiro_liberar(r);
    return ok;
}

void roteiro_liberar(Roteiro *r)
{
    free(r->passos);
    memset(r, 0, sizeof *r);
}

const char *roteiro_avancar(Roteiro *r, double t, SDL_Window *janela)
{
    while (r->atual < r->total && r->passos[r->atual].quando <= t) {
        PassoRoteiro *p = &r->passos[r->atual++];
        SDL_Event e = {0};
        if (strcmp(p->acao, "foto") == 0)
            return p->arg;
        if (strcmp(p->acao, "sair") == 0) {
            e.type = SDL_QUIT;
        } else if (strcmp(p->acao, "tecla") == 0) {
            e.type = SDL_KEYDOWN;
            e.key.keysym.sym = SDL_GetKeyFromName(p->arg);
        } else {
            double x = 0, y = 0;
            int w, h;
            sscanf(p->arg, "%lf %lf", &x, &y);
            SDL_GetWindowSize(janela, &w, &h);
            e.type = SDL_MOUSEBUTTONDOWN;
            e.button.button = SDL_BUTTON_LEFT;
            e.button.x = (int)(x * w);
            e.button.y = (int)(y * h);
        }
        SDL_PushEvent(&e);
    }
    return NULL;
}
