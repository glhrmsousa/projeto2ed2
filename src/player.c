/* Player do video guardado na arvore B+: cada quadro e montado pela arvore. */
#define _POSIX_C_SOURCE 200809L

#include "fita.h"
#include "filtros.h"
#include "fonte.h"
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
#define BARRA_A 58 /* altura da barra inferior */
#define FITA_A 240
#define LINHA_INICIAL 1640 /* boa para a contagem: pouca sobreposicao */
#define RAIOX_L 430
#define PAGINAS_RAIOX 64

static const SDL_Color BRANCO = {235, 238, 242, 255};
static const SDL_Color FRACO = {150, 158, 170, 255};
static const SDL_Color DESTAQUE = {255, 190, 60, 255};
static const SDL_Color COR_SENTIDO[2] = {{90, 230, 160, 255},
                                         {120, 190, 255, 255}};
static const SDL_Color ERRO = {255, 110, 100, 255};

static const double VELOCIDADES[] = {0.1, 0.25, 0.5, 1, 2, 4};
#define TOTAL_VELOCIDADES ((int)(sizeof VELOCIDADES / sizeof *VELOCIDADES))
static const char *NOMES_LEITURA[LEITURAS] = {
    "1 busca original", "2 tabela de dispersão", "3 folhas + threads"
};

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

static int circular(const App *a, int quadro)
{
    int t = a->fonte.total_quadros;
    return (quadro % t + t) % t;
}

static void ir_para(App *a, int quadro)
{
    a->alvo = circular(a, quadro);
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

static void avancar_video(App *a)
{
    double t = agora();
    if (!a->pausado && t >= a->proximo
        && (a->mostrado == a->alvo || a->falhou))
        ir_para(a, a->alvo + passo(a));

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
    a->area_progresso = (SDL_Rect){12, h - BARRA_A + 8, SDL_max(w - 24, 1), 8};

    int painel = a->ver_raiox ? RAIOX_L : 0;
    a->area_raiox = (SDL_Rect){w - painel, 0, painel, h - BARRA_A};
    SDL_Rect livre = {0, 0, SDL_max(w - painel, 1), SDL_max(h - BARRA_A
                                         - (a->ver_fita ? FITA_A : 0), 1)};
    int lw = livre.w, lh = lw * ALTURA / LARGURA;
    if (lh > livre.h) {
        lh = livre.h;
        lw = lh * LARGURA / ALTURA;
    }
    a->area_video = (SDL_Rect){livre.x + (livre.w - lw) / 2,
                               livre.y + (livre.h - lh) / 2, lw, lh};
    a->area_fita = a->ver_fita
        ? (SDL_Rect){a->area_video.x, livre.h + 22, lw, FITA_A - 28}
        : (SDL_Rect){0, 0, 0, 0};
}

static void cor(App *a, Uint8 r, Uint8 g, Uint8 b, Uint8 alfa)
{
    SDL_SetRenderDrawColor(a->r, r, g, b, alfa);
}

static void desenhar_barra(App *a)
{
    cor(a, 20, 23, 28, 255);
    SDL_RenderFillRect(a->r, &a->area_barra);
    SDL_Rect p = a->area_progresso;
    cor(a, 58, 64, 74, 255);
    SDL_RenderFillRect(a->r, &p);
    p.w = (int)((long)p.w * (a->alvo + 1) / a->fonte.total_quadros);
    cor(a, DESTAQUE.r, DESTAQUE.g, DESTAQUE.b, 255);
    SDL_RenderFillRect(a->r, &p);

    int y = a->area_progresso.y + 18;
    char esquerda[200];
    Medidas m = fonte_medidas(&a->fonte);
    double v = VELOCIDADES[a->velocidade];
    snprintf(esquerda, sizeof esquerda, "%s %sx  quadro %d/%d  %s s",
             a->pausado ? "pausado" : a->inverso ? "◀" : "▶",
             decimal(v, v >= 1 ? 0 : v == 0.25 ? 2 : 1),
             a->alvo + 1, a->fonte.total_quadros,
             decimal((double)a->alvo / FPS_VIDEO, 2));
    texto(a->r, 12, y, BRANCO, "%s", esquerda);

    int x = 12 + texto_largura(esquerda) + 24;
    texto(a->r, x, y, DESTAQUE, "%s", NOMES_LEITURA[a->fonte.leitura]);
    x += texto_largura(NOMES_LEITURA[a->fonte.leitura]) + 24;
    if (a->filtro != FILTRO_NENHUM) {
        texto(a->r, x, y, BRANCO, "%s", filtro_nome(a->filtro));
        x += texto_largura(filtro_nome(a->filtro)) + 24;
    }
    texto(a->r, x, y, FRACO, "%.0f fps  %s ms por quadro", a->fps,
          decimal(m.ms_por_quadro, 1));

    const char *dica = "H ajuda";
    texto(a->r, a->area_barra.w - 12 - texto_largura(dica), y, FRACO, "%s",
          dica);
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

/* Marca os veiculos na fita e conta os que ja cruzaram a linha. */
static void desenhar_contagem(App *a)
{
    const Contagem *c = &a->contagem;
    SDL_Rect v = a->area_video, f = a->area_fita;
    if (!a->estado_fita.completa)
        return;
    if (!c->valida) {
        const char *aviso = "contagem indisponível (use as linhas 1250 a 2100)";
        texto(a->r, f.x + f.w - texto_largura(aviso), f.y - 20, FRACO, "%s",
              aviso);
        return;
    }

    int ate_agora[2] = {0, 0}, y_linha = v.y + a->linha * v.h / ALTURA;
    for (int i = 0; i < c->total; i++) {
        Veiculo q = c->veiculos[i];
        SDL_Color k = COR_SENTIDO[q.sentido];
        ate_agora[q.sentido] += q.cruzamento <= a->alvo;
        int x = q.x0 * f.w / LARGURA, l = (q.x1 - q.x0) * f.w / LARGURA;
        int y = q.t0 * f.h / a->fita.quadros;
        int h = SDL_max((q.t1 - q.t0 + 1) * f.h / a->fita.quadros, 4);
        cor(a, k.r, k.g, k.b, 255);
        SDL_RenderDrawRect(a->r, &(SDL_Rect){f.x + x - 2, f.y + y - 2,
                                             l + 4, h + 4});
        if (abs(a->alvo - q.cruzamento) <= 6) /* esta cruzando agora */
            SDL_RenderFillRect(a->r, &(SDL_Rect){v.x + x, y_linha - 4, l, 8});
    }
    char s[2][80];
    for (int i = 0; i < 2; i++)
        snprintf(s[i], sizeof s[i], "%s %d de %d",
                 i == APROXIMA ? "↓ aproximam" : "↑ afastam", ate_agora[i],
                 c->por_sentido[i]);
    int x = f.x + f.w - texto_largura(s[1]);
    texto(a->r, x, f.y - 20, COR_SENTIDO[1], "%s", s[1]);
    texto(a->r, x - 18 - texto_largura(s[0]), f.y - 20, COR_SENTIDO[0], "%s",
          s[0]);
}

static void desenhar_fita(App *a)
{
    atualizar_fita(a);
    EstadoFita e = a->estado_fita;
    SDL_Rect v = a->area_video, f = a->area_fita;

    int y = v.y + a->linha * v.h / ALTURA;
    cor(a, DESTAQUE.r, DESTAQUE.g, DESTAQUE.b, 230);
    SDL_RenderFillRect(a->r, &(SDL_Rect){v.x, y - 1, v.w, 2});

    texto(a->r, f.x, f.y - 20, e.erro ? ERRO : FRACO,
          e.erro ? "Linha %d ilegível na árvore"
                 : "Linha %d no tempo: %d chaves (%s%%), %.0f ms",
          e.linha, e.buscas,
          decimal(100.0 * e.buscas / a->leitor.total_chaves, 2), e.ms);

    SDL_Rect de = {0, 0, LARGURA, a->fita.quadros};
    SDL_RenderCopy(a->r, a->textura_fita, &de, &f);
    y = f.y + (2 * a->alvo + 1) * f.h / (2 * a->fita.quadros);
    cor(a, DESTAQUE.r, DESTAQUE.g, DESTAQUE.b, 230);
    SDL_RenderFillRect(a->r, &(SDL_Rect){f.x, y - 1, f.w, 2});
    desenhar_contagem(a);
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

static void desenhar_raiox(App *a)
{
    SDL_Rect p = a->area_raiox;
    cor(a, 16, 19, 24, 255);
    SDL_RenderFillRect(a->r, &p);
    int x = p.x + 16, y = 14, largura = p.w - 32, lh = texto_altura() + 4;
    int px, py;
    CaminhoChave c;
    int chave = chave_em_foco(a, &px, &py);
    bool ok = raiox_caminho(&a->cache_raiox, chave, &c);

    texto(a->r, x, y, DESTAQUE, "Raio-X da árvore B+");
    texto(a->r, x, y += lh, BRANCO, "pixel (%d, %d) do quadro %d", px, py,
          a->alvo + 1);
    texto(a->r, x, y += lh, BRANCO, "está na chave %d", chave);
    y += lh + 10;

    int ligacao = -1; /* x de onde desce a linha para o proximo nivel */
    for (int i = 0; i < c.niveis; i++) {
        Nivel n = c.nivel[i];
        bool folha = i == c.niveis - 1 && ok;
        int alto = y + lh + 2;
        texto(a->r, x, y, FRACO, "%s %d: %s %d de %d",
              i == 0 ? "raiz, página" : folha ? "folha, página" : "página",
              n.pagina, folha ? "item" : "filho", n.escolhida + 1, n.opcoes);
        for (int j = 0; j < n.opcoes; j++) {
            int x0 = x + j * largura / n.opcoes;
            int x1 = x + (j + 1) * largura / n.opcoes;
            if (j == n.escolhida)
                cor(a, DESTAQUE.r, DESTAQUE.g, DESTAQUE.b, 255);
            else
                cor(a, 62, 70, 84, 255);
            SDL_RenderFillRect(a->r, &(SDL_Rect){x0, alto,
                                                 SDL_max(x1 - x0 - 1, 1), 14});
            if (j == n.escolhida)
                ligacao = (x0 + x1) / 2;
        }
        if (i < c.niveis - 1) {
            cor(a, DESTAQUE.r, DESTAQUE.g, DESTAQUE.b, 255);
            SDL_RenderFillRect(a->r, &(SDL_Rect){ligacao, alto + 14, 1, 14});
        }
        y = alto + 32;
    }
    if (!ok)
        texto(a->r, x, y, ERRO, "chave não encontrada");

    Medidas m = fonte_medidas(&a->fonte);
    y += 12;
    texto(a->r, x, y, DESTAQUE, "Leitura: %s", NOMES_LEITURA[a->fonte.leitura]);
    if (m.quadros > 0) {
        texto(a->r, x, y += lh, BRANCO, "%.0f nós lidos por quadro",
              (double)m.nos_lidos / (double)m.quadros);
        texto(a->r, x, y += lh, BRANCO, "%s ms para montar um quadro",
              decimal(m.ms_por_quadro, 1));
    }
    if (a->fonte.leitura == LEITURA_DISPERSAO && m.acertos + m.faltas > 0)
        texto(a->r, x, y += lh, BRANCO, "%s%% de acertos na tabela",
              decimal(100.0 * (double)m.acertos
                          / (double)(m.acertos + m.faltas), 2));

    y += lh + 12;
    texto(a->r, x, y, DESTAQUE, "Arquivo");
    texto(a->r, x, y += lh, FRACO, "%d chaves em %d níveis",
          a->leitor.total_chaves, a->leitor.niveis);
    texto(a->r, x, y += lh, FRACO, "%d folhas, %d nós no total",
          a->leitor.total_folhas, a->leitor.total_paginas);
}

static void desenhar_ajuda(App *a)
{
    static const char *linhas[] = {
        "Espaço        pausa e continua",
        "← →           volta ou avança 1 segundo",
        ", .           quadro anterior ou seguinte",
        "↑ ↓           muda a velocidade",
        "R             inverte o sentido",
        "1 2 3         busca original, dispersão, folhas",
        "F             troca o filtro de imagem",
        "T             mostra a fita do tempo e a contagem",
        "X             mostra o raio-X da árvore",
        "Clique        no vídeo, escolhe a linha da fita",
        "              na fita, vai para aquele instante",
        "Home End      primeiro e último quadro",
        "F11           tela cheia",
        "Q Esc         sair",
    };
    int n = (int)(sizeof linhas / sizeof *linhas), alt = texto_altura() + 6;
    SDL_Rect c = {24, 24, 500, n * alt + 24};
    cor(a, 12, 14, 18, 225);
    SDL_RenderFillRect(a->r, &c);
    for (int i = 0; i < n; i++)
        texto(a->r, c.x + 14, c.y + 12 + i * alt, BRANCO, "%s", linhas[i]);
}

static void desenhar(App *a)
{
    organizar(a);
    cor(a, 8, 9, 11, 255);
    SDL_RenderClear(a->r);
    if (a->dados)
        SDL_RenderCopy(a->r, a->video, NULL, &a->area_video);
    if (a->falhou) {
        char aviso[80];
        snprintf(aviso, sizeof aviso, "Quadro %d ilegível na árvore",
                 a->alvo + 1);
        SDL_Rect c = {a->area_video.x + 16, a->area_video.y + 16,
                      texto_largura(aviso) + 24, texto_altura() + 16};
        cor(a, 12, 14, 18, 230);
        SDL_RenderFillRect(a->r, &c);
        texto(a->r, c.x + 12, c.y + 8, ERRO, "%s", aviso);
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
                 && e.button.button == SDL_BUTTON_LEFT)
            clique(a, e.button.x, e.button.y);
        else if (e.type == SDL_MOUSEMOTION && (e.motion.state & SDL_BUTTON_LMASK))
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

    a.velocidade = 3;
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
