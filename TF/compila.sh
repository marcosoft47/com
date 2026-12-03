#!/bin/sh
# Recria o analisador a partir das fontes em src/.
# Os arquivos gerados pelo Bison e pelo Flex ficam em build/.
#
#   ./compila.sh
#
# A ordem importa: lex.yy.c inclui gramatica.tab.h, gerado pelo Bison.

set -e

cd "$(dirname "$0")"
mkdir -p build

echo "[1/3] bison"
bison -d -o build/gramatica.tab.c src/gramatica.y

echo "[2/3] flex"
flex -o build/lex.yy.c src/gramatica.l

echo "[3/3] gcc"
gcc -Isrc -Ibuild build/gramatica.tab.c build/lex.yy.c \
    src/tabela.c src/semantico.c src/codigo.c -o analisador -lm

echo "Analisador gerado em $(pwd)/analisador"
