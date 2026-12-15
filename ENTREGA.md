# Descrição da aplicação

A aplicação recupera um vídeo 4K sem compressão guardado em uma árvore B+ e o
reproduz lendo os blocos diretamente da árvore, com SDL2. Como a busca original
relê quatro nós de 104 KB para cada bloco de 1 KB, ela exibe só cerca de 5
quadros por segundo. Para chegar aos 30, implementamos uma cache de nós com
tabela de dispersão (encadeamento e descarte LRU) e um índice das folhas, usado
por várias threads que leem os próximos quadros com antecedência. O player
permite alternar entre os três modos e comparar o desempenho ao vivo, além de
pausar, saltar, mudar a velocidade, reproduzir ao contrário e aplicar filtros
(cinza, negativo, bordas e movimento).

O diferencial é usar a árvore como um banco de dados do vídeo. A fita do tempo
busca a mesma linha de pixels em todos os quadros, lendo apenas 0,06% das
chaves, e revela em uma única imagem todos os veículos que passaram por ali.
Sobre ela, o programa estima quantos veículos cruzaram a linha em cada sentido,
agrupando as regiões com união-busca. Um painel de raio-X mostra o caminho da
raiz até a folha para qualquer pixel apontado com o mouse.
