# Compilador para a JVM: Flex, Bison, análise semântica e Jasmin
	Alunos:
	- Guilherme Gamaliel Lima;
	- Marco Antonio Reche Rigon 

Compile com `bison -d gramatica.y && flex gramatica.l && gcc gramatica.tab.c lex.yy.c tabela.c semantico.c codigo.c -o analisador -lm`.

Para compilar **e executar** um programa (requer `java`; o Jasmin está em `lib/jasmin.jar`):

```sh
./executa.sh teste-execucao                                  # compila, monta e executa
./executa.sh teste-execucao 2>/dev/null | diff - teste-execucao.esperado   # confere a saída
```

Só o analisador:

- `./analisador teste`: programa válido; gera `teste.j` (assembly Jasmin).
- `./analisador teste-erro`: erro sintático.
- `./analisador teste-semantico`: erros semânticos.
- `./analisador -t arquivo`: imprime a tabela de símbolos de cada escopo quando ele é fechado.

Na linguagem, um comando formado só por uma expressão imprime o valor dela, e `for i in n` percorre `0, 1, ..., n-1`. Veja `RESUMO.md` e `FLUXO.md`.
