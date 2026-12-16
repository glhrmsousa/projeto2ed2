CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra
B ?= build
COMPILAR = $(CC) -std=c11 $(CFLAGS)
BMAIS = src/bmais/bmais.c src/bmais/pilha.c
BASE = src/leitor.c $(BMAIS)
CABECALHOS = $(wildcard src/*.h src/bmais/*.h)

PLAYER = $(addprefix src/,player.c fita.c contagem.c filtros.c raiox.c fonte.c cache.c texto.c formas.c roteiro.c)

all: $(B)/recuperar $(B)/player

$(B)/recuperar: src/recuperar.c $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -o $@ $(filter %.c,$^)

$(B)/player: $(PLAYER) $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -pthread $$(sdl2-config --cflags) -o $@ $(filter %.c,$^) \
		$$(sdl2-config --libs) -lm

$(B)/gerar_arvore: testes/gerar_arvore.c $(BMAIS) $(CABECALHOS) | $(B)
	$(COMPILAR) -o $@ $(filter %.c,$^)

$(B)/teste_leitor: testes/teste_leitor.c $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -o $@ $(filter %.c,$^)

$(B)/teste_fonte: testes/teste_fonte.c src/fonte.c src/cache.c $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -pthread -o $@ $(filter %.c,$^)

$(B)/teste_fita: testes/teste_fita.c src/fita.c src/contagem.c $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -pthread -o $@ $(filter %.c,$^)

$(B)/teste_contagem: testes/teste_contagem.c src/contagem.c $(CABECALHOS) | $(B)
	$(COMPILAR) -o $@ $(filter %.c,$^)

$(B)/contar: testes/contar.c src/fita.c src/contagem.c $(BASE) $(CABECALHOS) | $(B)
	$(COMPILAR) -pthread -o $@ $(filter %.c,$^)

$(B):
	mkdir -p $@

teste: $(B)/recuperar $(B)/gerar_arvore $(B)/teste_leitor $(B)/teste_fonte \
		$(B)/teste_fita $(B)/teste_contagem
	./testes/testar.sh $(B)

clean:
	rm -rf build build-*

.PHONY: all teste clean
