# Compilador para a JVM: Flex, Bison, análise semântica e Jasmin
	Alunos:
	- Guilherme Gamaliel Lima;
	- Marco Antonio Reche Rigon 

Compile com `./compila.sh` (requer `bison`, `flex` e `gcc`).

Para compilar **e executar** um programa (requer `java`; o Jasmin está em `lib/jasmin.jar`):

```sh
./executa.sh testes/teste-execucao                                  # compila, monta e executa
./executa.sh testes/teste-execucao 2>/dev/null | diff - testes/teste-execucao.esperado   # confere a saída
```

Só o analisador:

- `./analisador testes/teste`: programa válido; gera `testes/teste.j` (assembly Jasmin).
- `./analisador testes/teste-erro`: erro sintático.
- `./analisador testes/teste-semantico`: erros semânticos.
- `./analisador -t arquivo`: imprime a tabela de símbolos de cada escopo quando ele é fechado.

Na linguagem, um comando formado só por uma expressão imprime o valor dela, e `for i in n` percorre `0, 1, ..., n-1`. Veja `docs/RESUMO.md` e `docs/FLUXO.md`.

## Organização

| Pasta / arquivo | Conteúdo |
|---|---|
| `src/` | fontes do compilador (Flex, Bison e C) |
| `testes/` | programas de teste e saída esperada |
| `docs/` | gramática base, `FLUXO.md`, `RESUMO.md` e o exemplo de relatório |
| `relatorio/` | relatório em LaTeX, PDF e exemplos |
| `lib/` | Jasmin |
| `build/` | arquivos gerados pelo Bison e pelo Flex (criada por `compila.sh`, fora do git) |
| `analisador` | executável do compilador |
