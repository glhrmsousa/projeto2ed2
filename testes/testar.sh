#!/bin/sh
# Testes com arvores pequenas de conteudo conhecido. Uso: testar.sh [build]
set -eu
B=${1:-build}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhou() { echo "FALHOU: $1"; exit 1; }
gerar() { rm -f "$T"/*; "$B/gerar_arvore" "$T/a.dat" "$T/r.dat" "$T/orig" "$@"; }

# 1 chave; folha cheia; primeira divisao; 3 niveis com ultimo bloco curto
for bytes in 10 102400 103424 6000123; do
    gerar $bytes
    "$B/teste_leitor" "$T/a.dat" "$T/r.dat" > /dev/null || falhou "leitor, $bytes"
    for modo in folhas busca; do
        "$B/recuperar" --modo $modo "$T/a.dat" "$T/r.dat" "$T/$modo" 2>/dev/null ||
            falhou "recuperar $bytes bytes, modo $modo"
        cmp "$T/orig" "$T/$modo" || falhou "$bytes bytes, modo $modo"
        "$B/recuperar" --modo $modo "$T/a.dat" "$T/r.dat" - 2>/dev/null |
            cmp - "$T/orig" || falhou "$bytes bytes, saida padrao, modo $modo"
    done
done
echo "ok: conteudo identico ao original nos dois modos"

gerar 37324800 # 3 quadros 4K
"$B/teste_fonte" "$T/a.dat" "$T/r.dat" "$T/orig" 4 > "$T/log" ||
    { cat "$T/log"; falhou "quadros montados"; }
"$B/teste_fita" "$T/a.dat" "$T/r.dat" "$T/orig" > "$T/log" ||
    { cat "$T/log"; falhou "fita do tempo"; }
echo "ok: quadros e fita identicos nos tres modos de leitura"

if "$B/recuperar" "$T/a.dat" "$T/r.dat" "$T/orig" 2>/dev/null; then
    falhou "sobrescreveu arquivo existente"
fi
echo "ok: nao sobrescreve"

for chave in 0 500 999; do
    gerar 1024000 $chave
    "$B/teste_leitor" "$T/a.dat" "$T/r.dat" > /dev/null || falhou "leitor sem $chave"
    [ $chave = 999 ] && continue # sem a ultima, o arquivo so fica menor
    for modo in folhas busca; do
        if "$B/recuperar" --modo $modo "$T/a.dat" "$T/r.dat" "$T/s" 2>/dev/null; then
            falhou "nao percebeu a falta da chave $chave no modo $modo"
        fi
        [ ! -e "$T/s" ] && [ ! -e "$T/s.parcial" ] || falhou "deixou saida parcial"
    done
done
echo "ok: chave ausente detectada"

head -c 200000 "$T/a.dat" > "$T/cortado.dat"
for ruim in cortado.dat nada.dat orig; do
    if "$B/recuperar" --verificar "$T/$ruim" "$T/r.dat" 2>/dev/null; then
        falhou "aceitou $ruim"
    fi
done
[ ! -e "$T/nada.dat" ] || falhou "criou o arquivo de entrada"
echo "ok: entradas invalidas recusadas"
"$B/teste_contagem" || falhou "contagem"
echo "ok: contagem de veiculos em fita sintetica"
echo "Todos os testes passaram."
