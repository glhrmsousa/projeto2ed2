# Vídeo 4K em árvore B+

Trabalho de Estrutura de Dados e Algoritmos II. O arquivo `arquivo.dat` guarda
um vídeo sem compressão (3840 x 2160, yuv420p, 30 fps, 300 quadros) dividido em
3.645.000 blocos de 1 KB numa árvore B+. Este projeto recupera o vídeo, o
reproduz lendo direto da árvore e usa a árvore como um banco de dados do vídeo.

## Compilar e executar

Testado no Linux (Ubuntu 24.04). Precisa de GCC e SDL2; o `ffmpeg` só é usado
pela opção `--gravar`. O código usa funções POSIX e não foi testado no Windows
nem no macOS.

```sh
sudo apt install build-essential libsdl2-dev
make

# recuperar o arquivo original (3,7 GB)
build/recuperar ../arquivo.dat ../raizABM.dat ../recuperado.yuv

# player
build/player ../arquivo.dat ../raizABM.dat

# demonstração automática, gravada em vídeo
build/player ../arquivo.dat ../raizABM.dat \
    --roteiro roteiros/demonstracao.txt --gravar ../demonstracao.mp4

# testes
make teste
```

Os arquivos da árvore são abertos somente para leitura.

## Teclas

| Tecla | Ação |
|---|---|
| Espaço | pausa e continua; no fim do vídeo, recomeça |
| ← → | volta ou avança 1 segundo |
| , . | quadro anterior ou seguinte |
| ↑ ↓ | velocidade, de 0,1x a 4x |
| R | inverte o sentido |
| 1 2 3 | modo de leitura: busca original, tabela de dispersão, folhas |
| F | filtro: cinza, negativo, bordas, movimento |
| T | fita do tempo e contagem de veículos |
| X | raio-X da árvore (siga com o mouse sobre o vídeo) |
| Clique | no vídeo, escolhe a linha da fita; na fita, vai para aquele instante |
| Home End | primeiro e último quadro |
| F11, H, Q | tela cheia, ajuda, sair |

Os botões da barra inferior fazem o mesmo com o mouse: pausa, sentido,
velocidade (o do meio volta a 1x), modo de leitura, filtro, fita, raio-X e
ajuda.

## Como funciona

**Chaves.** Um quadro ocupa exatamente 12.150 blocos, então
`chave = quadro * 12150 + deslocamento / 1024`.

**Três modos de leitura.** A busca original relê os 4 nós do caminho (104 KB
cada) para cada chave de 1 KB e não alcança 30 fps.

| Modo | Nós lidos por quadro | Ritmo com disco frio |
|---|---|---|
| 1. `bmais_buscar` para cada chave | 48.600 | 5,7 fps |
| 2. Mesma busca, nós numa cache com tabela de dispersão e LRU | 243 | 37,5 fps |
| 3. Índice de folhas e 3 threads lendo adiante | 239 | 45,9 fps |

Medido com `teste_fonte` em 150 quadros, num notebook com SSD NVMe. Os valores
variam com a máquina e com o que o sistema já tem em memória.

**Índice de folhas.** Montado na abertura a partir dos nós internos, lendo só
as chaves e os filhos. Permite salto direto e reprodução inversa, que o
encadeamento `proxima` não oferece por só apontar para a frente.

**Fita do tempo.** Empilha a mesma linha de pixels dos 300 quadros: o eixo
vertical vira tempo. São cerca de 2.100 chaves, ou 0,06% da árvore.

**Contagem de veículos.** Feita só com a fita. O programa compensa o movimento
da câmera, separa as faixas quase pretas (a sombra sob o para-choque), agrupa-as
em componentes conexos com união-busca e mantém as que têm largura de veículo e
asfalto liso ao lado.

É uma estimativa. Na conferência visual do sentido que se aproxima, em linhas
não usadas no ajuste:

| Linha | Programa | Contagem visual |
|---|---|---|
| 1400 | 8 | 10 |
| 1640 | 12 | 13 |
| 1900 | 15 | 16 |

Ela perde veículos escondidos atrás de outros, não conta motos e só conta quem
chega à linha durante o vídeo. Linhas vizinhas podem diferir em um veículo. As
bordas das pistas foram medidas neste vídeo, e o sentido que se afasta tem
poucos veículos para avaliar o acerto.

## Organização

| Arquivo | Conteúdo |
|---|---|
| `src/bmais/` | implementação fornecida pelo professor, sem alterações |
| `src/leitor.c` | leitura da árvore e índice de folhas |
| `src/recuperar.c` | programa de recuperação |
| `src/cache.c` | tabela de dispersão com encadeamento e LRU |
| `src/fonte.c` | montagem dos quadros e leitura antecipada |
| `src/fita.c`, `src/contagem.c` | fita do tempo e contagem de veículos |
| `src/raiox.c`, `src/filtros.c` | caminho na árvore e filtros de imagem |
| `src/player.c`, `src/texto.c`, `src/formas.c`, `src/roteiro.c` | interface e demonstração |
| `testes/` | testes automáticos |
