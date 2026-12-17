/* Player do video guardado na arvore B+: cada quadro e montado pela arvore. */
#define _POSIX_C_SOURCE 200809L

#include "fita.h"
#include "filtros.h"
#include "fonte.h"
#include "formas.h"
#include "raiox.h"
#include "roteiro.h"
#include "texto.h"

#include <SDL2/SDL.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#define FPS_VIDEO 30
#define VAGAS 20   /* quadros em memoria: cerca de 250 MB */
#define THREADS 3
#define BARRA_A 66 /* altura da barra inferior */
#define FITA_A 250
#define FITA_TITULO 32
#define MARGEM 10
#define RAIO 8     /* dos cantos arredondados */
#define LINHA_INICIAL 1640 /* boa para a contagem: pouca sobreposicao */
#define RAIOX_L 430
#define PAGINAS_RAIOX 64

static const SDL_Color FUNDO = {11, 13, 18, 255};
static const SDL_Color PAINEL = {20, 23, 31, 255};
static const SDL_Color BOTAO_COR = {34, 39, 51, 255};
static const SDL_Color BOTAO_SOBRE = {54, 61, 78, 255};
static const SDL_Color CONTORNO = {47, 53, 68, 255};
static const SDL_Color BRANCO = {233, 236, 242, 255};
static const SDL_Color FRACO = {146, 154, 170, 255};
static const SDL_Color DESTAQUE = {255, 184, 77, 255};
static const SDL_Color DESTAQUE_CLARO = {255, 206, 130, 255};
static const SDL_Color COR_SENTIDO[2] = {{90, 230, 160, 255},
                                         {120, 190, 255, 255}};
static const SDL_Color ERRO = {255, 110, 100, 255};

static const double VELOCIDADES[] = {0.1, 0.25, 0.5, 1, 2, 4};
#define TOTAL_VELOCIDADES ((int)(sizeof VELOCIDADES / sizeof *VELOCIDADES))
#define VELOCIDADE_NORMAL 3 /* posicao de 1x */
static const char *NOMES_LEITURA[LEITURAS] = {
    "1 busca original", "2 tabela de dispersão", "3 folhas + threads"
};

/* Botoes da barra inferior, da esquerda para a direita. */
typedef enum {
    BOTAO_PAUSA, BOTAO_SENTIDO, BOTAO_MENOS, BOTAO_VELOCIDADE, BOTAO_MAIS,
    BOTAO_LEITURA, BOTAO_FILTRO, BOTAO_FITA, BOTAO_RAIOX, BOTAO_AJUDA, BOTOES
} Botao;

typedef struct {
    SDL_Window *janela;
    SDL_Renderer *r;
    SDL_Texture *video;
    SDL_Texture *textura_fita;
    Leitor leitor;
    Fonte fonte;
    Fita fita;
    EstadoFita estado_fita; /* copia do ultimo estado desenhado */
    unsigned versao_fita;
    int linha;
    Contagem contagem;
    bool ver_fita;

    Filtro filtro;
    uint8_t *y_anterior;   /* luminancia do quadro exibido antes */
    uint8_t *filtrado;

    Cache cache_raiox;     /* separada da cache da fonte, de outra thread */
    bool ver_raiox;
    Roteiro roteiro;

    int alvo;              /* quadro que deve aparecer */
    int mostrado;          /* quadro na tela, ou -1 */
    const uint8_t *dados;  /* quadro na tela, ainda em uso */
    bool falhou;           /* o alvo nao pode ser lido */
    bool pausado, inverso, ajuda, sair;
    int velocidade;
    double proximo;        /* instante do proximo quadro */

    int exibidos;          /* para medir o fps */
    double inicio_medida;
    double fps;

    FILE *gravacao;        /* entrada do ffmpeg, ou NULL */
    uint8_t *tela;
    int grava_l, grava_a;
    long gravados;
    bool falha_gravacao;

    SDL_Rect area_video, area_fita, area_raiox, area_barra, area_progresso;
    SDL_Rect botoes[BOTOES];
    bool arrastando;       /* o botao do mouse desceu fora dos botoes */
} App;

static double agora(void)
{
    return (double)SDL_GetPerformanceCounter()
         / (double)SDL_GetPerformanceFrequency();
}

/* Acima de 2x, pula quadros em vez de exibir mais de 60 por segundo. */
static int passo(const App *a)
{
    double v = VELOCIDADES[a->velocidade];
    int p = v > 2 ? (int)(v / 2) : 1;
    return a->inverso ? -p : p;
}

static double intervalo(const App *a)
{
    return abs(passo(a)) / (FPS_VIDEO * VELOCIDADES[a->velocidade]);
}

/* O video termina no ultimo quadro ou, no sentido inverso, no primeiro. */
static int quadro_final(const App *a)
{
    return a->inverso ? 0 : a->fonte.total_quadros - 1;
}

static void ir_para(App *a, int quadro)
{
    a->alvo = SDL_clamp(quadro, 0, a->fonte.total_quadros - 1);
    a->falhou = false;
    fonte_posicionar(&a->fonte, a->alvo, passo(a));
}

static void zerar_fps(App *a)
{
    a->exibidos = 0;
    a->fps = 0;
    a->inicio_medida = a->proximo = agora();
}

static bool enviar_quadro(App *a)
{
    const uint8_t *y = a->dados;
    if (a->filtro != FILTRO_NENHUM) {
        filtro_aplicar(a->filtro, a->dados, a->y_anterior, a->filtrado);
        y = a->filtrado;
    }
    const uint8_t *u = y + LARGURA * ALTURA;
    const uint8_t *v = u + LARGURA * ALTURA / 4;
    return SDL_UpdateYUVTexture(a->video, NULL, y, LARGURA, u, LARGURA / 2,
                                v, LARGURA / 2) == 0;
}

/* Numeros no formato brasileiro, sem depender do locale. */
static const char *decimal(double valor, int casas)
{
    static char textos[8][32];
    static int vez;
    char *t = textos[vez = (vez + 1) % 8];
    snprintf(t, sizeof textos[0], "%.*f", casas, valor);
    char *ponto = strchr(t, '.');
    if (ponto)
        *ponto = ',';
    return t;
}

/* Inteiro com ponto a cada tres casas. */
static const char *milhar(int valor)
{
    static char textos[8][16];
    static int vez;
    char *t = textos[vez = (vez + 1) % 8], cru[16];
    int n = snprintf(cru, sizeof cru, "%d", valor), k = 0;
    for (int i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0 && cru[i - 1] != '-')
            t[k++] = '.';
        t[k++] = cru[i];
    }
    t[k] = '\0';
    return t;
}

static void avancar_video(App *a)
{
    double t = agora();
    if (!a->pausado && t >= a->proximo
        && (a->mostrado == a->alvo || a->falhou)) {
        if (a->alvo == quadro_final(a))
            a->pausado = true;
        else
            ir_para(a, a->alvo + passo(a));
    }

    if (a->mostrado != a->alvo && !a->falhou) {
        const uint8_t *d = fonte_obter(&a->fonte, a->alvo, false, &a->falhou);
        if (d) {
            memcpy(a->y_anterior, a->dados ? a->dados : d, LARGURA * ALTURA);
            if (a->dados)
                fonte_soltar(&a->fonte, a->mostrado);
            a->dados = d;
            a->mostrado = a->alvo;
            a->exibidos++;
            if (!enviar_quadro(a))
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Textura: %s", SDL_GetError());
        }
        if (d || a->falhou) {
            /* Se atrasou, recomeca a contagem em vez de correr atras. */
            a->proximo += intervalo(a);
            if (a->proximo < t - intervalo(a))
                a->proximo = t;
        }
    }

    if (a->pausado) {
        zerar_fps(a);
    } else if (t - a->inicio_medida >= 1) {
        a->fps = a->exibidos / (t - a->inicio_medida);
        a->exibidos = 0;
        a->inicio_medida = t;
    }
}

static void organizar(App *a)
{
    int w, h;
    SDL_GetRendererOutputSize(a->r, &w, &h);
    a->area_barra = (SDL_Rect){0, h - BARRA_A, w, BARRA_A};
    a->area_progresso = (SDL_Rect){16, h - BARRA_A + 11, SDL_max(w - 32, 1), 6};

    /* Larguras fixas, para um botao nao fugir do mouse quando o texto muda. */
    static const int largura[BOTOES] = {46, 38, 34, 50, 34, 180, 100, 54, 70, 64};
    static const int espaco[BOTOES] = {6, 6, 0, 0, 6, 6, 6, 6, 6, 0};
    int direita = largura[BOTAO_FITA] + largura[BOTAO_RAIOX]
                + largura[BOTAO_AJUDA] + 12;
    for (int i = 0, x = 16; i < BOTOES; i++) {
        if (i == BOTAO_FITA) /* os tres ultimos ficam a direita */
            x = w - 16 - direita;
        a->botoes[i] = (SDL_Rect){x, h - 42, largura[i], 32};
        x += largura[i] + espaco[i];
    }

    int painel = a->ver_raiox ? RAIOX_L : 0;
    a->area_raiox = (SDL_Rect){w - painel, 0, painel, h - BARRA_A};
    SDL_Rect livre = {MARGEM, MARGEM,
        SDL_max(w - painel - (painel ? 1 : 2) * MARGEM, 1),
        SDL_max(h - BARRA_A - MARGEM - (a->ver_fita ? FITA_A : 0), 1)};
    int lw = livre.w, lh = lw * ALTURA / LARGURA;
    if (lh > livre.h) {
        lh = livre.h;
        lw = lh * LARGURA / ALTURA;
    }
    a->area_video = (SDL_Rect){livre.x + (livre.w - lw) / 2,
                               livre.y + (livre.h - lh) / 2, lw, lh};
    a->area_fita = a->ver_fita
        ? (SDL_Rect){a->area_video.x, livre.y + livre.h + FITA_TITULO, lw,
                     FITA_A - FITA_TITULO - MARGEM}
        : (SDL_Rect){0, 0, 0, 0};
}

static void preencher(App *a, SDL_Rect area, SDL_Color c)
{
    SDL_SetRenderDrawColor(a->r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(a->r, &area);
}

static SDL_Color com_alfa(SDL_Color c, Uint8 alfa)
{
    c.a = alfa;
    return c;
}

/* Escreve na altura central da area, a partir de x. */
static void texto_meio(App *a, int x, SDL_Rect area, SDL_Color c, const char *s)
{
    texto(a->r, x, area.y + (area.h - texto_altura()) / 2, c, "%s", s);
}

static void texto_direita(App *a, int direita, int y, SDL_Color c, const char *s)
{
    texto(a->r, direita - texto_largura(s), y, c, "%s", s);
}

/* Botao da barra nessa posicao da janela, ou BOTOES se nao houver. */
static Botao botao_em(const App *a, int x, int y)
{
    int i = 0;
    while (i < BOTOES && !SDL_PointInRect(&(SDL_Point){x, y}, &a->botoes[i]))
        i++;
    return (Botao)i;
}

/* Mostra o que o clique faz: continuar (triangulo) ou pausar (duas barras). */
static void desenhar_icone_pausa(App *a, int x, int y)
{
    if (a->pausado) {
        forma_triangulo(a->r, x - 5, y, 7, FUNDO);
    } else {
        forma_caixa(a->r, (SDL_Rect){x - 6, y - 7, 4, 14}, 1, FUNDO);
        forma_caixa(a->r, (SDL_Rect){x + 2, y - 7, 4, 14}, 1, FUNDO);
    }
}

static void desenhar_botoes(App *a)
{
    double v = VELOCIDADES[a->velocidade];
    char velocidade[16];
    snprintf(velocidade, sizeof velocidade, "%sx",
             decimal(v, v >= 1 ? 0 : v == 0.25 ? 2 : 1));
    const char *rotulo[BOTOES] = {
        "", a->inverso ? "←" : "→", "−", velocidade, "+",
        NOMES_LEITURA[a->fonte.leitura], filtro_nome(a->filtro),
        "Fita", "Raio-X", "Ajuda"
    };
    const bool ligado[BOTOES] = {
        [BOTAO_SENTIDO] = a->inverso, [BOTAO_FILTRO] = a->filtro != FILTRO_NENHUM,
        [BOTAO_FITA] = a->ver_fita, [BOTAO_RAIOX] = a->ver_raiox,
        [BOTAO_AJUDA] = a->ajuda
    };

    int mx, my;
    SDL_GetMouseState(&mx, &my);
    Botao sobre = SDL_GetMouseFocus() == a->janela ? botao_em(a, mx, my)
                                                   : BOTOES;
    /* Os tres da velocidade dividem o mesmo fundo. */
    SDL_Rect grupo;
    SDL_UnionRect(&a->botoes[BOTAO_MENOS], &a->botoes[BOTAO_MAIS], &grupo);
    forma_caixa(a->r, grupo, RAIO, BOTAO_COR);

    for (int i = 0; i < BOTOES; i++) {
        SDL_Rect b = a->botoes[i];
        bool em_cima = i == (int)sobre;
        bool no_grupo = i >= BOTAO_MENOS && i <= BOTAO_MAIS;
        if (i == BOTAO_PAUSA)
            forma_caixa(a->r, b, RAIO, em_cima ? DESTAQUE_CLARO : DESTAQUE);
        else if (em_cima || !no_grupo)
            forma_caixa(a->r, b, RAIO, em_cima ? BOTAO_SOBRE : BOTAO_COR);
        if (ligado[i])
            forma_caixa(a->r, b, RAIO, com_alfa(DESTAQUE, 40));
        texto_meio(a, b.x + (b.w - texto_largura(rotulo[i])) / 2, b,
                   ligado[i] ? DESTAQUE : BRANCO, rotulo[i]);
    }
    SDL_Rect b = a->botoes[BOTAO_PAUSA];
    desenhar_icone_pausa(a, b.x + b.w / 2, b.y + b.h / 2);
}

static void desenhar_barra(App *a)
{
    preencher(a, a->area_barra, PAINEL);
    preencher(a, (SDL_Rect){0, a->area_barra.y, a->area_barra.w, 1}, CONTORNO);

    SDL_Rect p = a->area_progresso;
    forma_caixa(a->r, p, 3, CONTORNO);
    int feito = (int)((long)p.w * (a->alvo + 1) / a->fonte.total_quadros);
    forma_caixa(a->r, (SDL_Rect){p.x, p.y, SDL_max(feito, 6), p.h}, 3, DESTAQUE);
    forma_caixa(a->r, (SDL_Rect){p.x + feito - 7, p.y - 4, 14, 14}, 7, BRANCO);
    desenhar_botoes(a);

    /* Entre os botoes, so o que couber na janela. */
    SDL_Rect b = a->botoes[BOTAO_FILTRO];
    int x = b.x + b.w + 16, fim = a->botoes[BOTAO_FITA].x - 8;
    char info[100];
    snprintf(info, sizeof info, "quadro %d/%d   %s s", a->alvo + 1,
             a->fonte.total_quadros, decimal((double)a->alvo / FPS_VIDEO, 2));
    if (x + texto_largura(info) <= fim)
        texto_meio(a, x, b, BRANCO, info);
    x += 180; /* posicao fixa, para o texto nao tremer */
    if (a->pausado)
        snprintf(info, sizeof info, "pausado");
    else
        snprintf(info, sizeof info, "%.0f fps   %s ms por quadro", a->fps,
                 decimal(fonte_medidas(&a->fonte).ms_por_quadro, 1));
    if (x + texto_largura(info) <= fim)
        texto_meio(a, x, b, FRACO, info);
}

static void atualizar_fita(App *a)
{
    Fita *f = &a->fita;
    pthread_mutex_lock(&f->trava);
    if (f->versao != a->versao_fita) {
        SDL_UpdateYUVTexture(a->textura_fita, NULL, f->y, LARGURA,
                             f->u, LARGURA / 2, f->v, LARGURA / 2);
        a->versao_fita = f->versao;
        a->estado_fita = f->estado;
        a->contagem = f->contagem;
    }
    pthread_mutex_unlock(&f->trava);
}

/* Etiqueta que termina em x = direita. Devolve o x em que ela comeca. */
static int etiqueta(App *a, int direita, int y, SDL_Color c, const char *s)
{
    int l = texto_largura(s) + 20;
    SDL_Rect e = {direita - l, y, l, 24};
    forma_caixa(a->r, e, 12, com_alfa(c, 36));
    texto_meio(a, e.x + 10, e, c, s);
    return e.x;
}

/*
 * Marca os veiculos na fita e conta os que ja cruzaram a linha. Devolve o x
 * em que comecam as etiquetas, para o titulo nao passar por cima delas.
 */
static int desenhar_contagem(App *a)
{
    const Contagem *c = &a->contagem;
    SDL_Rect v = a->area_video, f = a->area_fita;
    int direita = f.x + f.w, topo = f.y - FITA_TITULO + 4;
    if (!a->estado_fita.completa)
        return direita;
    if (!c->valida)
        return etiqueta(a, direita, topo, FRACO,
                        "contagem só nas linhas 1250 a 2100");

    int ate_agora[2] = {0, 0}, y_linha = v.y + a->linha * v.h / ALTURA;
    for (int i = 0; i < c->total; i++) {
        Veiculo q = c->veiculos[i];
        SDL_Color k = COR_SENTIDO[q.sentido];
        ate_agora[q.sentido] += q.cruzamento <= a->alvo;
        int x = q.x0 * f.w / LARGURA, l = (q.x1 - q.x0) * f.w / LARGURA;
        int y = q.t0 * f.h / a->fita.quadros;
        int h = SDL_max((q.t1 - q.t0 + 1) * f.h / a->fita.quadros, 4);
        SDL_Rect marca = {f.x + x - 2, f.y + y - 2, l + 4, h + 4};
        preencher(a, marca, com_alfa(k, 50));
        SDL_SetRenderDrawColor(a->r, k.r, k.g, k.b, 255);
        SDL_RenderDrawRect(a->r, &marca);
        if (abs(a->alvo - q.cruzamento) <= 6) /* esta cruzando agora */
            forma_caixa(a->r, (SDL_Rect){v.x + x, y_linha - 4, l, 8}, 4, k);
    }
    char s[2][80];
    for (int i = 0; i < 2; i++)
        snprintf(s[i], sizeof s[i], "%s %d de %d",
                 i == APROXIMA ? "↓ aproximam" : "↑ afastam", ate_agora[i],
                 c->por_sentido[i]);
    int x = etiqueta(a, direita, topo, COR_SENTIDO[1], s[1]);
    return etiqueta(a, x - 8, topo, COR_SENTIDO[0], s[0]);
}

static void desenhar_fita(App *a)
{
    atualizar_fita(a);
    EstadoFita e = a->estado_fita;
    SDL_Rect v = a->area_video, f = a->area_fita;

    int y = v.y + a->linha * v.h / ALTURA;
    preencher(a, (SDL_Rect){v.x, y - 1, v.w, 2}, com_alfa(DESTAQUE, 230));

    SDL_Rect de = {0, 0, LARGURA, a->fita.quadros};
    SDL_RenderCopy(a->r, a->textura_fita, &de, &f);
    y = f.y + (2 * a->alvo + 1) * f.h / (2 * a->fita.quadros);
    preencher(a, (SDL_Rect){f.x, y - 1, f.w, 2}, com_alfa(DESTAQUE, 230));
    int limite = desenhar_contagem(a) - 12;

    char titulo[60], detalhe[100] = "";
    if (e.erro) {
        snprintf(titulo, sizeof titulo, "Linha %d ilegível na árvore", e.linha);
    } else {
        snprintf(titulo, sizeof titulo, "Linha %d no tempo", e.linha);
        snprintf(detalhe, sizeof detalhe, "%s chaves (%s%%), %.0f ms",
                 milhar(e.buscas),
                 decimal(100.0 * e.buscas / a->leitor.total_chaves, 2), e.ms);
    }
    SDL_Rect faixa = {f.x, f.y - FITA_TITULO + 4, f.w, 24};
    int x = f.x + texto_largura(titulo) + 14;
    if (x - 14 <= limite)
        texto_meio(a, f.x, faixa, e.erro ? ERRO : BRANCO, titulo);
    if (x + texto_largura(detalhe) <= limite)
        texto_meio(a, x, faixa, FRACO, detalhe);
}

/* Chave do bloco sob o mouse ou, fora do video, a primeira do quadro. */
static int chave_em_foco(const App *a, int *px, int *py)
{
    SDL_Point m;
    SDL_Rect v = a->area_video;
    SDL_GetMouseState(&m.x, &m.y);
    bool dentro = SDL_GetMouseFocus() == a->janela && SDL_PointInRect(&m, &v);
    *px = dentro ? (m.x - v.x) * LARGURA / v.w : 0;
    *py = dentro ? (m.y - v.y) * ALTURA / v.h : 0;
    return a->alvo * BLOCOS_POR_QUADRO + (*py * LARGURA + *px) / BLOCO_BYTES;
}

#define LINHA_A 22 /* altura de uma linha de texto nos cartoes */

/* Cartao com titulo. Devolve a area do conteudo. */
static SDL_Rect cartao(App *a, int y, int altura, const char *titulo)
{
    SDL_Rect p = a->area_raiox;
    SDL_Rect c = {p.x + MARGEM, y, p.w - 2 * MARGEM, altura + 46};
    forma_caixa(a->r, c, RAIO + 2, PAINEL);
    texto(a->r, c.x + 14, c.y + 10, DESTAQUE, "%s", titulo);
    return (SDL_Rect){c.x + 14, c.y + 36, c.w - 28, altura};
}

/* Nome a esquerda e valor a direita. Avanca y para a linha seguinte. */
static void campo(App *a, SDL_Rect area, int *y, const char *nome,
                  const char *valor)
{
    texto(a->r, area.x, *y, FRACO, "%s", nome);
    texto_direita(a, area.x + area.w, *y, BRANCO, valor);
    *y += LINHA_A;
}

/* Um nivel da arvore: todos os filhos (ou itens) e o escolhido. */
static int desenhar_nivel(App *a, SDL_Rect area, int y, const char *nome,
                          Nivel n, bool folha)
{
    char s[80];
    snprintf(s, sizeof s, "%s %d", nome, n.pagina);
    texto(a->r, area.x, y, FRACO, "%s", s);
    snprintf(s, sizeof s, "%s %d de %d", folha ? "item" : "filho",
             n.escolhida + 1, n.opcoes);
    texto_direita(a, area.x + area.w, y, BRANCO, s);

    int meio = area.x;
    for (int j = 0; j < n.opcoes; j++) {
        int x0 = area.x + j * area.w / n.opcoes;
        int x1 = area.x + (j + 1) * area.w / n.opcoes;
        bool escolhida = j == n.escolhida;
        SDL_Rect b = {x0, y + LINHA_A, SDL_max(x1 - x0 - 2, 1), 10};
        if (escolhida) {
            meio = (x0 + x1) / 2 - 1;
            b = (SDL_Rect){b.x - 1, b.y - 2, b.w + 2, b.h + 4};
        }
        forma_caixa(a->r, b, 2, escolhida ? DESTAQUE : CONTORNO);
    }
    return meio;
}

static void desenhar_raiox(App *a)
{
    int px, py;
    CaminhoChave c;
    char s[80];
    int chave = chave_em_foco(a, &px, &py);
    bool ok = raiox_caminho(&a->cache_raiox, chave, &c);

    int altura = LINHA_A + 6 + c.niveis * 44 + (ok ? -6 : LINHA_A);
    SDL_Rect area = cartao(a, MARGEM, altura, "Raio-X da árvore B+");
    int y = area.y;
    snprintf(s, sizeof s, "pixel (%d, %d) do quadro %d", px, py, a->alvo + 1);
    texto(a->r, area.x, y, BRANCO, "%s", s);
    snprintf(s, sizeof s, "chave %s", milhar(chave));
    texto_direita(a, area.x + area.w, y, DESTAQUE, s);
    y += LINHA_A + 6;
    for (int i = 0; i < c.niveis; i++, y += 44) {
        bool folha = i == c.niveis - 1 && ok;
        int meio = desenhar_nivel(a, area, y, i == 0 ? "raiz, página"
                                  : folha ? "folha, página" : "página",
                                  c.nivel[i], folha);
        if (i < c.niveis - 1) /* desce para o proximo nivel */
            preencher(a, (SDL_Rect){meio, y + LINHA_A + 12, 1, 10}, DESTAQUE);
    }
    if (!ok)
        texto(a->r, area.x, y, ERRO, "chave não encontrada");

    Medidas m = fonte_medidas(&a->fonte);
    bool dispersao = a->fonte.leitura == LEITURA_DISPERSAO;
    area = cartao(a, area.y + altura + 20, (dispersao ? 3 : 2) * LINHA_A,
                  NOMES_LEITURA[a->fonte.leitura]);
    y = area.y;
    campo(a, area, &y, "nós lidos por quadro", m.quadros > 0
          ? milhar((int)((double)m.nos_lidos / (double)m.quadros + 0.5)) : "-");
    snprintf(s, sizeof s, "%s ms", decimal(m.ms_por_quadro, 1));
    campo(a, area, &y, "tempo para montar um quadro", m.quadros > 0 ? s : "-");
    if (dispersao) {
        uint64_t total = m.acertos + m.faltas;
        snprintf(s, sizeof s, "%s%%",
                 decimal(total ? 100.0 * (double)m.acertos / (double)total : 0, 2));
        campo(a, area, &y, "acertos na tabela", total ? s : "-");
    }

    area = cartao(a, area.y + area.h + 20, 2 * LINHA_A, "Arquivo");
    y = area.y;
    snprintf(s, sizeof s, "%s em %d níveis", milhar(a->leitor.total_chaves),
             a->leitor.niveis);
    campo(a, area, &y, "chaves", s);
    snprintf(s, sizeof s, "%s, sendo %s folhas", milhar(a->leitor.total_paginas),
             milhar(a->leitor.total_folhas));
    campo(a, area, &y, "nós", s);
}

static void desenhar_ajuda(App *a)
{
    static const char *linhas[][2] = {
        {"Espaço", "pausa e continua"},
        {"← →", "volta ou avança 1 segundo"},
        {", .", "quadro anterior ou seguinte"},
        {"↑ ↓", "muda a velocidade"},
        {"R", "inverte o sentido"},
        {"1 2 3", "busca original, dispersão, folhas"},
        {"F", "troca o filtro de imagem"},
        {"T", "mostra a fita do tempo e a contagem"},
        {"X", "mostra o raio-X da árvore"},
        {"Clique", "no vídeo, escolhe a linha da fita"},
        {"", "na fita, vai para aquele instante"},
        {"Home End", "primeiro e último quadro"},
        {"F11", "tela cheia"},
        {"Q Esc", "sair"},
    };
    int n = (int)(sizeof linhas / sizeof *linhas), alt = texto_altura() + 7;
    SDL_Rect c = {a->area_video.x + 16, a->area_video.y + 16, 400, n * alt + 66};
    forma_caixa(a->r, c, RAIO + 4, com_alfa(FUNDO, 235));
    texto(a->r, c.x + 20, c.y + 16, DESTAQUE, "Teclas");
    for (int i = 0; i < n; i++) {
        int y = c.y + 48 + i * alt;
        texto(a->r, c.x + 20, y, BRANCO, "%s", linhas[i][0]);
        texto(a->r, c.x + 116, y, FRACO, "%s", linhas[i][1]);
    }
}

static void desenhar(App *a)
{
    organizar(a);
    SDL_SetRenderDrawColor(a->r, FUNDO.r, FUNDO.g, FUNDO.b, 255);
    SDL_RenderClear(a->r);
    if (a->dados)
        SDL_RenderCopy(a->r, a->video, NULL, &a->area_video);
    if (a->falhou) {
        char aviso[80];
        snprintf(aviso, sizeof aviso, "Quadro %d ilegível na árvore",
                 a->alvo + 1);
        SDL_Rect c = {a->area_video.x + 16, a->area_video.y + 16,
                      texto_largura(aviso) + 28, 36};
        forma_caixa(a->r, c, RAIO, com_alfa(FUNDO, 235));
        texto_meio(a, c.x + 14, c, ERRO, aviso);
    }
    if (a->ver_fita)
        desenhar_fita(a);
    if (a->ver_raiox)
        desenhar_raiox(a);
    desenhar_barra(a);
    if (a->ajuda)
        desenhar_ajuda(a);
}

static void mudar_ritmo(App *a, int velocidade, bool inverso)
{
    a->velocidade = SDL_clamp(velocidade, 0, TOTAL_VELOCIDADES - 1);
    a->inverso = inverso;
    fonte_posicionar(&a->fonte, a->alvo, passo(a));
    zerar_fps(a);
}

static void tecla(App *a, SDL_Keycode k)
{
    switch (k) {
    case SDLK_ESCAPE:
    case SDLK_q:
        a->sair = true;
        break;
    case SDLK_SPACE:
        a->pausado = !a->pausado;
        if (!a->pausado && a->alvo == quadro_final(a)) /* recomeca */
            ir_para(a, a->inverso ? a->fonte.total_quadros - 1 : 0);
        zerar_fps(a);
        break;
    case SDLK_LEFT:
        ir_para(a, a->alvo - FPS_VIDEO);
        break;
    case SDLK_RIGHT:
        ir_para(a, a->alvo + FPS_VIDEO);
        break;
    case SDLK_COMMA:
    case SDLK_PERIOD:
        a->pausado = true;
        ir_para(a, a->alvo + (k == SDLK_PERIOD ? 1 : -1));
        break;
    case SDLK_HOME:
        ir_para(a, 0);
        break;
    case SDLK_END:
        ir_para(a, a->fonte.total_quadros - 1);
        break;
    case SDLK_UP:
        mudar_ritmo(a, a->velocidade + 1, a->inverso);
        break;
    case SDLK_DOWN:
        mudar_ritmo(a, a->velocidade - 1, a->inverso);
        break;
    case SDLK_r:
        mudar_ritmo(a, a->velocidade, !a->inverso);
        break;
    case SDLK_1:
    case SDLK_2:
    case SDLK_3:
        fonte_leitura(&a->fonte, (Leitura)(k - SDLK_1));
        zerar_fps(a);
        break;
    case SDLK_t:
        a->ver_fita = !a->ver_fita;
        break;
    case SDLK_x:
        a->ver_raiox = !a->ver_raiox;
        break;
    case SDLK_f:
        a->filtro = (Filtro)((a->filtro + 1) % FILTROS);
        if (a->dados)
            enviar_quadro(a);
        break;
    case SDLK_h:
        a->ajuda = !a->ajuda;
        break;
    case SDLK_F11: {
        bool cheia = SDL_GetWindowFlags(a->janela)
                   & SDL_WINDOW_FULLSCREEN_DESKTOP;
        SDL_SetWindowFullscreen(a->janela,
                                cheia ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        break;
    }
    default:
        break;
    }
}

static void escolher_linha(App *a, int linha)
{
    linha = SDL_clamp(linha, 0, ALTURA - 2) / 2 * 2;
    if (linha == a->linha)
        return;
    a->linha = linha;
    fita_pedir(&a->fita, linha);
}

/* Cada botao faz o mesmo que uma tecla, menos o da velocidade (volta a 1x). */
static void apertar(App *a, Botao b)
{
    static const SDL_Keycode teclas[BOTOES] = {
        [BOTAO_PAUSA] = SDLK_SPACE, [BOTAO_SENTIDO] = SDLK_r,
        [BOTAO_MENOS] = SDLK_DOWN, [BOTAO_MAIS] = SDLK_UP,
        [BOTAO_FILTRO] = SDLK_f, [BOTAO_FITA] = SDLK_t,
        [BOTAO_RAIOX] = SDLK_x, [BOTAO_AJUDA] = SDLK_h
    };
    if (b == BOTAO_VELOCIDADE)
        mudar_ritmo(a, VELOCIDADE_NORMAL, a->inverso);
    else if (b == BOTAO_LEITURA)
        tecla(a, SDLK_1 + (a->fonte.leitura + 1) % LEITURAS);
    else
        tecla(a, teclas[b]);
}

static void clique(App *a, int x, int y)
{
    SDL_Rect p = a->area_progresso, v = a->area_video, f = a->area_fita;
    SDL_Point c = {x, y};
    if (a->ver_fita && SDL_PointInRect(&c, &v))
        escolher_linha(a, (y - v.y) * ALTURA / v.h);
    else if (a->ver_fita && SDL_PointInRect(&c, &f))
        ir_para(a, (y - f.y) * a->fita.quadros / f.h);
    else if (y >= a->area_barra.y && y < p.y + p.h + 8) {
        double fracao = (double)(x - p.x) / p.w;
        ir_para(a, (int)(SDL_clamp(fracao, 0.0, 0.9999) * a->fonte.total_quadros));
    }
}

static void tratar_eventos(App *a)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            a->sair = true;
        else if (e.type == SDL_KEYDOWN)
            tecla(a, e.key.keysym.sym);
        else if (e.type == SDL_MOUSEBUTTONDOWN
                 && e.button.button == SDL_BUTTON_LEFT) {
            Botao b = botao_em(a, e.button.x, e.button.y);
            a->arrastando = b == BOTOES;
            if (a->arrastando)
                clique(a, e.button.x, e.button.y);
            else
                apertar(a, b);
        } else if (e.type == SDL_MOUSEMOTION && a->arrastando
                   && (e.motion.state & SDL_BUTTON_LMASK))
            clique(a, e.motion.x, e.motion.y);
    }
}

static void salvar_tela(App *a, const char *arquivo)
{
    int w, h;
    SDL_GetRendererOutputSize(a->r, &w, &h);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
                                                    SDL_PIXELFORMAT_ARGB8888);
    if (!s || SDL_RenderReadPixels(a->r, NULL, s->format->format, s->pixels,
                                   s->pitch) != 0
        || SDL_SaveBMP(s, arquivo) != 0)
        fprintf(stderr, "Falha ao salvar %s: %s\n", arquivo, SDL_GetError());
    SDL_FreeSurface(s);
}

/*
 * Grava o que o player desenha, enviando cada tela ao ffmpeg. Nao captura a
 * area de trabalho, entao nenhuma outra janela pode aparecer.
 */
static bool gravacao_abrir(App *a, const char *arquivo)
{
    char comando[1200];
    if (strchr(arquivo, '\'') || arquivo[0] == '-' || strlen(arquivo) > 900) {
        fprintf(stderr, "Nome de gravacao invalido: %s\n", arquivo);
        return false;
    }
    FILE *existe = fopen(arquivo, "rb");
    if (existe) {
        fclose(existe);
        fprintf(stderr, "%s ja existe; nao vou sobrescrever.\n", arquivo);
        return false;
    }
    SDL_GetRendererOutputSize(a->r, &a->grava_l, &a->grava_a);
    snprintf(comando, sizeof comando,
             "ffmpeg -v error -n -f rawvideo -pix_fmt bgra -s %dx%d -r %d -i - "
             "-vf 'crop=trunc(iw/2)*2:trunc(ih/2)*2' -c:v libx264 "
             "-preset veryfast -crf 20 -pix_fmt yuv420p '%s'",
             a->grava_l, a->grava_a, FPS_VIDEO, arquivo);
    signal(SIGPIPE, SIG_IGN); /* se o ffmpeg cair, fwrite devolve erro */
    a->tela = malloc((size_t)a->grava_l * (size_t)a->grava_a * 4);
    a->gravacao = a->tela ? popen(comando, "w") : NULL;
    return a->gravacao != NULL;
}

/* Mantem 30 telas por segundo de relogio, repetindo se o player atrasar. */
static void gravar_tela(App *a, double t)
{
    if (!a->gravacao || a->falha_gravacao || t * FPS_VIDEO < (double)a->gravados)
        return;
    int w, h;
    size_t n = (size_t)a->grava_l * (size_t)a->grava_a * 4;
    SDL_GetRendererOutputSize(a->r, &w, &h);
    bool ok = w == a->grava_l && h == a->grava_a
        && SDL_RenderReadPixels(a->r, NULL, SDL_PIXELFORMAT_ARGB8888, a->tela,
                                w * 4) == 0;
    while (ok && (double)a->gravados <= t * FPS_VIDEO) {
        ok = fwrite(a->tela, 1, n, a->gravacao) == n;
        a->gravados++;
    }
    if (!ok) {
        fprintf(stderr, "Gravacao interrompida (nao mude o tamanho da "
                        "janela).\n");
        a->falha_gravacao = true;
    }
}

static bool iniciar_sdl(App *a)
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    a->janela = SDL_CreateWindow("Vídeo na árvore B+", SDL_WINDOWPOS_CENTERED,
                                 SDL_WINDOWPOS_CENTERED, 1600, 900,
                                 SDL_WINDOW_RESIZABLE);
    if (!a->janela)
        return false;
    a->r = SDL_CreateRenderer(a->janela, -1, SDL_RENDERER_ACCELERATED
                                             | SDL_RENDERER_PRESENTVSYNC);
    if (!a->r)
        a->r = SDL_CreateRenderer(a->janela, -1, SDL_RENDERER_SOFTWARE);
    if (!a->r)
        return false;
    SDL_SetWindowMinimumSize(a->janela, 960, 600);
    SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_BLEND);
    a->video = SDL_CreateTexture(a->r, SDL_PIXELFORMAT_IYUV,
                                 SDL_TEXTUREACCESS_STREAMING, LARGURA, ALTURA);
    a->textura_fita = SDL_CreateTexture(a->r, SDL_PIXELFORMAT_IYUV,
                                        SDL_TEXTUREACCESS_STREAMING, LARGURA,
                                        a->fita.altura);
    return a->video && a->textura_fita && texto_iniciar(a->r);
}

int main(int argc, char **argv)
{
    static App a;
    const char *roteiro = NULL, *video = NULL;
    bool uso = argc < 3;
    for (int i = 3; i < argc && !uso; i += 2) {
        if (i + 1 < argc && strcmp(argv[i], "--roteiro") == 0)
            roteiro = argv[i + 1];
        else if (i + 1 < argc && strcmp(argv[i], "--gravar") == 0)
            video = argv[i + 1];
        else
            uso = true;
    }
    if (uso) {
        fprintf(stderr, "Uso: %s <arquivo.dat> <raiz.dat> [--roteiro arquivo] "
                        "[--gravar video.mp4]\n", argv[0]);
        return 2;
    }

    a.velocidade = VELOCIDADE_NORMAL;
    a.mostrado = -1;
    if (!leitor_abrir(&a.leitor, argv[1], argv[2]))
        return 1;
    int codigo = 1;
    bool fonte_ok = false;
    if (roteiro && !roteiro_ler(&a.roteiro, roteiro))
        goto fim;
    if (!(fonte_ok = fonte_criar(&a.fonte, &a.leitor, VAGAS, THREADS)))
        goto fim;
    a.y_anterior = malloc(LARGURA * ALTURA);
    a.filtrado = malloc(QUADRO_BYTES);
    if (!a.y_anterior || !a.filtrado || !fita_criar(&a.fita, &a.leitor)
        || !cache_criar(&a.cache_raiox, &a.leitor, PAGINAS_RAIOX)) {
        fprintf(stderr, "Memoria insuficiente.\n");
        goto fim;
    }
    if (!iniciar_sdl(&a)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        goto fim;
    }

    if (video && !gravacao_abrir(&a, video))
        goto fim;

    double inicio = agora();
    zerar_fps(&a);
    ir_para(&a, 0);
    a.ver_fita = a.ver_raiox = true;
    escolher_linha(&a, LINHA_INICIAL);
    while (!a.sair) {
        const char *foto = roteiro_avancar(&a.roteiro, agora() - inicio,
                                           a.janela);
        tratar_eventos(&a);
        avancar_video(&a);
        desenhar(&a);
        if (foto)
            salvar_tela(&a, foto);
        gravar_tela(&a, agora() - inicio);
        double antes = agora();
        SDL_RenderPresent(a.r);
        if (agora() - antes < 0.001) /* sem vsync, nao ocupa a CPU toda */
            SDL_Delay(2);
    }
    codigo = 0;

fim:
    if (a.gravacao && (pclose(a.gravacao) != 0 || a.falha_gravacao)) {
        fprintf(stderr, "O video gravado pode estar incompleto.\n");
        codigo = 1;
    }
    free(a.tela);
    fita_destruir(&a.fita);
    cache_destruir(&a.cache_raiox);
    free(a.y_anterior);
    free(a.filtrado);
    if (fonte_ok)
        fonte_destruir(&a.fonte);
    leitor_fechar(&a.leitor);
    roteiro_liberar(&a.roteiro);
    texto_encerrar();
    if (a.video)
        SDL_DestroyTexture(a.video);
    if (a.textura_fita)
        SDL_DestroyTexture(a.textura_fita);
    if (a.r)
        SDL_DestroyRenderer(a.r);
    if (a.janela)
        SDL_DestroyWindow(a.janela);
    SDL_Quit();
    return codigo;
}
