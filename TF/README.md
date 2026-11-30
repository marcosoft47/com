# Analisador Léxico (Flex), Sintático (Bison) e Semântico
	Alunos:
	- Guilherme Gamaliel Lima;
	- Marco Antonio Reche Rigon 

Compile com `bison -d gramatica.y && flex gramatica.l && gcc gramatica.tab.c lex.yy.c tabela.c semantico.c -o analisador -lm` e teste com `./analisador teste` (programa válido), `./analisador teste-erro` (programa com erro sintático) ou `./analisador teste-semantico` (programa com erros semânticos).

Use `./analisador -t arquivo` para imprimir a tabela de símbolos de cada escopo quando ele é fechado.
