#!/bin/sh
# Compila um programa-fonte para a JVM e o executa.
#
#   ./executa.sh arquivo        (ex.: ./executa.sh testes/teste-execucao)
#
# Etapas:
#   1. ./analisador arquivo      → análise léxica, sintática e semântica; gera <classe>.j
#   2. java -jar lib/jasmin.jar  → monta o assembly Jasmin em <classe>.class
#   3. java <classe>             → executa na JVM
#
# As mensagens do analisador e do Jasmin vão para stderr, então só a saída do
# programa vai para stdout (ex.: ./executa.sh testes/teste > saida.txt).

set -e

if [ $# -ne 1 ]; then
    echo "Uso: $0 arquivo" >&2
    exit 1
fi

RAIZ="$(cd "$(dirname "$0")" && pwd)"
FONTE="$1"
PASTA="$(dirname "$FONTE")"

# Mesmo nome de classe que o analisador usa (ver nome_classe em gramatica.y):
# nome do arquivo sem extensão, com caracteres inválidos trocados por "_"
CLASSE="$(basename "$FONTE" | sed -e 's/\..*//' -e 's/[^A-Za-z0-9_]/_/g' -e 's/^\([0-9]\)/_\1/')"
[ -n "$CLASSE" ] || CLASSE=Programa

"$RAIZ/analisador" "$FONTE" >&2
java -jar "$RAIZ/lib/jasmin.jar" -d "$PASTA" "$PASTA/$CLASSE.j" >&2
java -cp "$PASTA" "$CLASSE"
