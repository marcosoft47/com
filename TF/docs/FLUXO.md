# Fluxo de trabalho do compilador (Flex + Bison + semântica + JVM)

Este documento explica como o analisador léxico (`gramatica.l`, Flex), o
analisador sintático (`gramatica.y`, Bison), o analisador semântico
(`semantico.c` + `tabela.c`) e o gerador de código (`codigo.c`) funcionam
juntos para compilar programas escritos na linguagem definida em
`gramatica-base`, que lembra Python e usa indentação para delimitar blocos.
O resultado é um arquivo em assembly **Jasmin** (`.j`), que o montador Jasmin
transforma em bytecode (`.class`) para ser executado pela **JVM**.

---

## 1. Visão geral

```
                 ┌──────────────────────┐
  gramatica.y ──►│        bison -d      │──► gramatica.tab.c  (parser: yyparse)
                 │                      │──► gramatica.tab.h  (códigos dos tokens)
                 └──────────────────────┘
                                │ #include
                                ▼
                 ┌──────────────────────┐
  gramatica.l ──►│        flex          │──► lex.yy.c         (scanner: yylex)
                 └──────────────────────┘
                                │
                                ▼
           gcc gramatica.tab.c lex.yy.c tabela.c semantico.c codigo.c -o analisador
                                              ▲          ▲           ▲
                       tabela de símbolos ────┘          │           └── gerador Jasmin
                                                 regras semânticas
```

Depois, para executar um programa (o script `executa.sh` faz os três passos):

```
./analisador prog ──► prog.j ──► java -jar lib/jasmin.jar prog.j ──► prog.class ──► java prog
                     (assembly)        (montador)                     (bytecode)      (JVM)
```

As fontes ficam em `src/`, os arquivos gerados em `build/` e os programas de
teste em `testes/`. O script `compila.sh` executa os comandos, cuja ordem
importa (caminhos omitidos por simplicidade):

```sh
bison -d gramatica.y && flex gramatica.l && gcc gramatica.tab.c lex.yy.c tabela.c semantico.c codigo.c -o analisador -lm
```

1. **`bison -d gramatica.y`** gera o parser (`gramatica.tab.c`) e, por causa do
   `-d`, o cabeçalho `gramatica.tab.h`, que define os códigos numéricos de
   cada token (`IF`, `NOME`, `INIDEBL`...), o tipo `YYSTYPE` (o `%union` dos
   valores semânticos) e as variáveis `yylval`/`yylloc`.
2. **`flex gramatica.l`** gera `lex.yy.c`. Ele faz `#include "gramatica.tab.h"`,
   por isso o Bison tem de rodar antes: o scanner precisa saber quais números
   retornar para cada token.
3. **`gcc ...`** compila e liga os cinco arquivos C num executável só:
   o parser, o scanner, a tabela de símbolos (`tabela.c`), as regras
   semânticas (`semantico.c`) e o gerador de código (`codigo.c`). O `main`
   fica em `gramatica.y`.

Dependências entre os arquivos:

```
tabela.h ◄── semantico.c ──► semantico.h ◄──┐
   ▲  ▲                                      ├── gramatica.y (%code requires)
   │  └───── codigo.c ──────► codigo.h ◄────┘          │
   │            │                                       ▼ bison -d
   └ tabela.c   └──────────────────────────────► gramatica.tab.h ◄── gramatica.l
```

(`codigo.c` inclui `gramatica.tab.h` para conhecer os códigos dos operadores
relacionais, como `MENOR` e `IGUAL`.)

### Execução

```
./analisador [-t] arquivo          # análise + geração de <classe>.j
./executa.sh arquivo               # análise + Jasmin + execução na JVM
```

```
 main() ──► yyparse() ──(pede um token)──► yylex() ──(lê caracteres)──► yyin (arquivo)
              ▲   │                           │
              │   │◄──(token + yylval + yylloc)┘
              │   │
              │   └──(a cada redução, executa a ação da regra)──┬─► semantico.c ──► tabela.c
              │                                                  │                     ▲
              │                                                  └─► codigo.c ─────────┘
              │                                                        │ (emite instruções em buffers)
              └──────────────(InfoExpr / rótulo / nada)────────────────┘
```

- O `main` trata a opção `-t`, abre o arquivo e o atribui a `yyin` (sem
  argumento, lê de `stdin`). Antes de chamar o parser, abre o escopo global
  (`sem_inicia()`) e o método `main` da classe (`cod_inicia(classe)`).
- `yyparse()` controla tudo. Toda vez que precisa de um token, chama `yylex()`.
- `yylex()` lê caracteres de `yyin` até reconhecer um token e devolve o código
  dele. Para `NOME` e `NUMERO`, também preenche `yylval` com o lexema/valor; e,
  para todo token, grava a linha em `yylloc`. Espaços e linhas em branco são
  descartados sem gerar token.
- Sempre que o parser **reduz** uma regra que tem ação, a ação chama uma função
  de `semantico.c`, que consulta/atualiza a tabela de símbolos e reporta erros
  semânticos, e uma função de `codigo.c`, que emite as instruções Jasmin
  correspondentes. Ou seja, análise semântica e geração de código acontecem
  **durante** a sintática, numa passada só (tradução dirigida pela sintaxe),
  sem montar árvore.
- Quando a entrada chega ao fim, `yylex()` retorna `0`, o parser reduz
  `programa` (o que fecha o `main` e o escopo global) e o `main` decide o
  resultado. Só se não houver nenhum erro o arquivo `.j` é escrito.

Resultados possíveis:

| Situação | Quem detecta | Saída | Código de saída |
|---|---|---|---|
| Programa válido | `yyparse` retorna 0 e nenhum erro semântico | `Programa correto (léxica, sintática e semanticamente).` e `Código Jasmin gerado em X.j (classe X).` | 0 |
| Erro sintático | Bison chama `yyerror` | `Erro sintático na linha N: ...` | 1 |
| Caractere inválido | regra `.` do Flex | `Erro léxico na linha N: caractere não reconhecido 'c'` | 1 |
| Indentação inconsistente | `trata_indentacao` | `Erro sintático na linha N: indentação inconsistente` | 1 |
| Erro(s) semântico(s) | funções de `semantico.c` | `Erro semântico na linha N: ...` (um por erro) e, no fim, `K erro(s) semântico(s) encontrado(s).` | 1 |
| Aviso semântico | funções de `semantico.c` | `Aviso na linha N: ...` (não muda o resultado) | — |

Erros léxicos e sintáticos param a análise no primeiro. Erros semânticos
**não** param: todos são listados e o programa é rejeitado no fim.

Exemplo com `teste-erro`, em que falta o `:` depois do `if x > 0`:

```
Erro sintático na linha 7: syntax error, unexpected INIDEBL, expecting ':'
```

Exemplo com `teste-semantico` (trecho):

```
Aviso na linha 2: módulo 'math' já foi importado na linha 1
Erro semântico na linha 4: parâmetro 'a' repetido na função 'soma'
Erro semântico na linha 6: 'd' não foi declarado
Erro semântico na linha 8: redeclaração de 'soma' como função (já declarado como função na linha 4)
Erro semântico na linha 17: divisão por zero
Erro semântico na linha 18: 'soma' é função (declarado na linha 4) e não pode ser usado como valor numérico
Erro semântico na linha 19: 'math' é módulo (declarado na linha 1) e não pode receber atribuição
Erro semântico na linha 21: 'return' fora de uma função
Erro semântico na linha 28: 'p' é local da função 'externa'; usar variáveis da função externa (closure) não é suportado
Aviso na linha 24: variável 'v' recebe valor mas nunca é usada
8 erro(s) semântico(s) encontrado(s).
```

---

## 2. Estrutura geral de um arquivo Flex/Bison

Os arquivos `.l` e `.y` têm o mesmo formato, com três seções separadas por `%%`:

```
%{
   código C copiado literalmente para o início do arquivo gerado
%}
   definições / declarações (opções, tokens, macros)
%%
   regras (padrões do Flex ou produções do Bison)
%%
   código C do usuário (copiado no final do arquivo gerado)
```

---

## 3. O analisador léxico — `gramatica.l`

O scanner transforma o texto do programa numa sequência de **tokens**.
A parte mais difícil é a indentação: a linguagem não tem `{ }`, então o scanner
precisa **gerar** os tokens `INIDEBL` (início de bloco) e `FIMDEBL` (fim de
bloco) olhando quantos espaços aparecem no começo de cada linha.

### 3.1 Seção de código C (`%{ ... %}`, linhas 1–64)

Este trecho é copiado no topo do `lex.yy.c`.

**Includes e declarações**

- `stdio.h` / `stdlib.h` / `string.h`: `fprintf`, `exit`, `atof`, `strdup`.
- `gramatica.tab.h`: códigos dos tokens gerados pelo Bison, e também `yylval`
  (valor do token) e `yylloc` (posição do token).
- `#define YY_USER_ACTION yylloc.first_line = yylloc.last_line = yylineno;`:
  o Flex executa essa macro **antes da ação de toda regra**. Assim, todo token
  sai do scanner com a sua linha em `yylloc`, e o Bison a disponibiliza nas
  ações como `@n.first_line`. É isso que permite ao analisador semântico
  apontar a linha exata de cada erro, mesmo que o parser já tenha lido o
  token seguinte (que pode estar em outra linha).
- `void yyerror(const char *msg);`: protótipo da função de erro, que fica
  em `gramatica.y`. O scanner a usa para reportar erros de indentação.

**Estado do controle de indentação**

| Item | Função |
|---|---|
| `MAX_NIVEIS 100` | Profundidade máxima de blocos aninhados. |
| `TAM_TAB 4` | Quantos espaços um TAB vale. |
| `pilha_indent[]` | Pilha com as larguras de indentação dos blocos abertos. A base (`pilha_indent[0] = 0`) é o nível do programa principal. |
| `topo` | Índice do bloco mais interno aberto. |
| `fimdebl_pendentes` | Quantos `FIMDEBL` ainda faltam entregar ao parser (explicado abaixo). |

**`largura_indent(s, n)`**

Calcula a largura visual dos `n` primeiros caracteres de `s`. Um espaço conta 1;
um TAB avança até a próxima coluna múltipla de `TAM_TAB` (como faz um editor
de texto). Assim, `"\t"` e `"    "` têm a mesma largura (4).

**`trata_indentacao(largura)`**

Compara a indentação da linha nova com o topo da pilha:

```
largura > topo da pilha   → empilha largura, retorna INIDEBL     (abriu um bloco)
largura == topo da pilha  → retorna 0                            (mesmo bloco, nenhum token)
largura < topo da pilha   → desempilha até achar a largura,
                            conta um FIMDEBL por nível removido,
                            retorna o primeiro FIMDEBL           (fechou 1 ou mais blocos)
largura não está na pilha → erro "indentação inconsistente"
```

O caso que exige mais cuidado é o recuo de **vários níveis de uma vez**:

```python
if a > 0:
    if b > 0:
        x = 1
y = 2          # fecha os dois blocos
```

Na linha `y = 2` é preciso emitir **dois** `FIMDEBL`, mas `yylex()` só pode
retornar um token por chamada. Por isso a função conta todos em
`fimdebl_pendentes`, retorna um e deixa o resto guardado. Os outros são
entregues nas próximas chamadas de `yylex()` (veja 3.3).

### 3.2 Seção de definições (linhas 65–78)

**Opções**

| Opção | Efeito |
|---|---|
| `%option noyywrap` | Ao chegar ao fim do arquivo, não chama `yywrap()` (há só um arquivo de entrada). Dispensa ligar com `-lfl`. |
| `%option yylineno` | O Flex mantém em `yylineno` o número da linha atual. Ele aparece nas mensagens de erro léxico e sintático. |
| `%option nounput noinput` | Não gera as funções `unput`/`input`, que não são usadas. Isso evita avisos de "função não usada" no `gcc`. |

**Estado exclusivo**

```
%x INDENT
```

Declara o *start condition* exclusivo `INDENT`. Enquanto o scanner está nele,
**só** as regras marcadas com `<INDENT>` valem. É o estado em que ele fica no
começo de cada linha para medir a indentação. O estado normal (todos os outros
tokens) é o `INITIAL`, que vem pré-definido.

**Macros (definições nomeadas)**

```
NOME    [a-zA-Z_][a-zA-Z0-9_]*   → letra ou _, seguida de letras, dígitos ou _
NUMERO  [0-9]                    → um dígito (a regra usa {NUMERO}+)
```

### 3.3 Seção de regras (linhas 79–154)

Cada regra é `padrão  { ação }`. Quando mais de um padrão casa com a entrada, o
Flex escolhe **o casamento mais longo**; em caso de empate, vale **a regra que
aparece primeiro**.

#### a) Código no início do `yylex` (linhas 81–92)

Código **indentado** logo após o `%%`, antes da primeira regra, é copiado para
dentro de `yylex()` e **executado toda vez que a função é chamada**, antes de
qualquer caractere ser lido.

- `primeira_chamada`: na primeira chamada coloca o scanner no estado `INDENT`,
  para que a indentação da primeira linha do arquivo também seja verificada.
- `fimdebl_pendentes > 0`: se ficaram `FIMDEBL` guardados de um recuo de vários
  níveis, entrega um agora sem ler nada da entrada. É assim que vários
  `FIMDEBL` são emitidos em chamadas seguidas.

#### b) Indentação, estado `<INDENT>` (linhas 94–104)

| Regra | Função |
|---|---|
| `<INDENT>[ \t\r]*\n` | Linha vazia ou só com espaços: é ignorada e **não** altera os blocos. O scanner continua em `INDENT` para a próxima linha. |
| `<INDENT>[ \t]*[^ \t\r\n]` | Espaços iniciais seguidos do **primeiro caractere visível** da linha. |

A segunda regra funciona assim:

1. `yyless(yyleng - 1)` devolve o último caractere casado (o primeiro caractere
   real da linha, por exemplo o `x` de `x = 1`) para a entrada, para ser
   lido de novo como parte de um token normal. Depois disso, `yytext`/`yyleng`
   contêm **só os espaços iniciais**.
2. `BEGIN(INITIAL)` volta ao estado normal.
3. `trata_indentacao(largura_indent(yytext, yyleng))` decide o que emitir.
   Se o resultado for `INIDEBL` ou `FIMDEBL`, ele é retornado; se for `0`
   (mesmo nível), a ação não retorna nada e o scanner continua lendo.

#### c) Fim de arquivo (linhas 106–113)

```
<INDENT,INITIAL><<EOF>>
```

Vale nos dois estados, porque o arquivo pode terminar com ou sem `\n` no final.
Se ainda há blocos abertos (`topo > 0`), retorna um `FIMDEBL` por chamada até
fechar todos. Depois, `yyterminate()` retorna 0, que é o fim de entrada para o Bison.

#### d) Palavras reservadas (linhas 115–124)

`if`, `else`, `while`, `for`, `in`, `def`, `return`, `import` → `IF`, `ELSE`, ...

Essas regras vêm **antes** de `{NOME}`. Com `if`, as duas regras casam
2 caracteres e o empate fica com a primeira, a palavra reservada. Com `ifx`,
`{NOME}` casa 3 caracteres, mais que `"if"`, e vira identificador.

#### e) Operadores relacionais (linhas 126–133)

`==`, `!=`, `<=`, `>=`, `<`, `>` → `IGUAL`, `DIFERENTE`, `MENOR_IGUAL`,
`MAIOR_IGUAL`, `MENOR`, `MAIOR`. Pela regra do casamento mais longo, `<=` vira
um token `MENOR_IGUAL` e não `<` seguido de `=`.

#### f) Tokens de um caractere (linha 137)

`= + - * / ( ) : ,` → `return yytext[0];`

O próprio código ASCII do caractere é usado como token. No Bison eles aparecem
como literais entre aspas simples (`'='`, `'+'`, `':'`...) e não precisam de
`%token`. Os códigos que o Bison gera para tokens nomeados começam em 258,
então não colidem com os caracteres ASCII.

#### g) Identificadores e números (linhas 139–143)

- `{NOME}` → `NOME`, com `yylval.nome = strdup(yytext)`. A cópia é necessária
  porque `yytext` é sobrescrito no próximo token; quem consome o nome no
  parser é responsável por liberá-lo (`free`).
- `{NUMERO}+` → `NUMERO`, com `yylval.num = atof(yytext)` (só inteiros na
  entrada; um `.` é erro léxico). O valor é guardado como `double` para o
  analisador semântico poder dobrar constantes (veja 5.5).

#### h) Quebra de linha, espaços e erro (linhas 145–152)

| Regra | Função |
|---|---|
| `\n` | Fim de uma linha com conteúdo: entra em `INDENT` para analisar a próxima. Não gera token, porque a gramática não tem separador de comandos. |
| `[ \t\r]+` | Espaços no meio da linha: ignorados. (`\r` aceita arquivos com quebra de linha do Windows.) |
| `.` | Qualquer outro caractere (`$`, `#`, `"`...): erro léxico, o programa termina. |

### 3.4 Seção de código do usuário (linhas 154–156)

Fica vazia, só com um comentário. O `main` está em `gramatica.y`.

---

## 4. O analisador sintático — `gramatica.y`

O Bison gera um parser **LALR(1)**: ele lê os tokens da esquerda para a direita,
olhando um token à frente (*lookahead*), e tenta reduzir a sequência até o
símbolo inicial `programa`.

### 4.1 Seção de código C (`%{ ... %}`, linhas 1–13)

Copiado no topo de `gramatica.tab.c`.

- `extern int yylex(void);`: o scanner é definido em `lex.yy.c`.
- `extern int yylineno;`: linha atual, mantida pelo Flex.
- `extern FILE *yyin;`: arquivo de entrada do Flex, configurado pelo `main`.
- `void yyerror(const char *msg);`: protótipo da função de erro, exigido pelo
  Bison.
- `string.h`: `strcmp` e afins, usados no `main` (opção `-t`, nome da classe).

### 4.2 Seção de declarações (linhas 15–68)

| Declaração | Função |
|---|---|
| `%code requires { #include "semantico.h" #include "codigo.h" }` | Código copiado **também para `gramatica.tab.h`**, antes da definição de `YYSTYPE`. Necessário porque o `%union` usa os tipos `InfoExpr` e `InfoLaco`, e o `lex.yy.c` (que inclui o `.tab.h`) precisa conhecê-los. |
| `%union { char *nome; double num; InfoExpr expr; int inteiro; InfoLaco laco; }` | Tipos possíveis do valor semântico de cada símbolo (`yylval` no scanner, `$$`/`$n` nas ações). `inteiro` guarda operadores relacionais, rótulos e número de argumentos; `laco`, os rótulos e temporários de um `for`. |
| `%locations` | Faz o Bison manter, para cada símbolo da pilha, a sua posição (`@n`). Os tokens recebem a linha de `yylloc`; um não-terminal herda a posição do seu primeiro símbolo. |
| `%define parse.error verbose` | Mensagens de erro dizem qual token foi encontrado e quais eram esperados (`unexpected INIDEBL, expecting ':'`), em vez de só `syntax error`. |
| `%expect 5` | Informa ao Bison que a gramática tem exatamente 5 conflitos *shift/reduce* conhecidos. Com isso ele não emite aviso; se o número mudar, ele avisa. Veja 4.5. |
| `%token <nome> NOME`, `%token <num> NUMERO` | Terminais com valor variável. O `<tipo>` diz qual campo do `%union` eles usam. |
| `%token IF ELSE ...` | Palavras reservadas. |
| `%token IGUAL ...` | Operadores relacionais. |
| `%token INIDEBL FIMDEBL` | Início e fim de bloco, gerados pela indentação. |
| `%type <nome> identificador` | O não-terminal `identificador` carrega o nome (string). |
| `%type <expr> expressao termo fator numero` | Expressões carregam um `InfoExpr` (se o valor é constante e qual é). |
| `%type <inteiro> op_relacional condicao inicio_if argumentos lista_argumentos` | Código do operador; rótulo de salto (`condicao`, `inicio_if`); número de argumentos. |
| `%destructor { free($$); } <nome>` | Se o parser abortar por erro sintático com nomes na pilha, libera as strings. |
| `%start programa` | Símbolo inicial da gramática. |

Cada `%token` vira um `#define`/`enum` em `gramatica.tab.h`, que é o que o Flex
inclui.

### 4.3 Seção de regras / gramática (linhas 70–232)

É a tradução de `gramatica-base` (BNF) para a sintaxe do Bison:

| BNF | Bison |
|---|---|
| `<x> ::= a \| b` | `x : a \| b ;` |
| `"if"` | `IF` (token nomeado) |
| `"="` | `'='` (literal de caractere) |
| `ε` | `%empty` |

Várias regras têm **ações** (`{ ... }`), que chamam o analisador semântico e
o gerador de código. Elas estão descritas nas seções 5 e 6; aqui o foco é a
estrutura sintática. O parser não monta árvore.

Mudanças em relação à BNF:

| Mudança | Muda a linguagem? | Motivo |
|---|---|---|
| `parametro : identificador`, usado em `parametros` | não | Um ponto em que cada parâmetro é reduzido individualmente e pode ser declarado (veja 5.4). |
| `inicio_if : IF condicao ':' bloco`, usado nas duas formas de `if` | não | Um ponto comum às duas formas para emitir o salto do fim do bloco "então" (veja 6.4). |
| `fator : identificador '(' argumentos ')'` | **sim** | **Chamada de função**, que não existia. Sem ela, nenhuma função poderia ser executada (justificativa em `RESUMO.md`, seção 3). Gera 2 conflitos novos (veja 4.5). |
| `argumentos : %empty \| lista_argumentos`, `lista_argumentos : expressao \| expressao ',' lista_argumentos` | — | Argumentos da chamada; o valor é a quantidade. |

**Estrutura do programa**

```
programa       : lista_comandos
lista_comandos : comando | comando lista_comandos
comando        : atribuicao | expressao | if | while | for | funcao | return | import
```

Um programa é uma sequência de um ou mais comandos. `lista_comandos` é
recursiva **à direita**. Um `comando` que é só uma `expressao` **imprime** o
valor dela (veja 6.3).

**Expressões aritméticas: precedência pela gramática**

```
expressao : termo   | expressao '+' termo | expressao '-' termo
termo     : fator   | termo '*' fator     | termo '/' fator
fator     : numero  | identificador       | identificador '(' argumentos ')' | '(' expressao ')'
```

A precedência e a associatividade vêm da **estrutura em camadas** da gramática,
não de `%left`/`%right`:

- `*` e `/` ficam num nível mais baixo (`termo`) e por isso são agrupados antes
  de `+` e `-`, ou seja, têm precedência maior.
- A recursão à **esquerda** (`expressao '+' termo`) torna os operadores
  associativos à esquerda: `a - b - c` = `(a - b) - c`.
- Parênteses voltam para `expressao` dentro de `fator`, permitindo qualquer
  aninhamento.

**Comandos compostos**

```
if        : inicio_if
          | inicio_if ELSE ':' bloco
inicio_if : IF condicao ':' bloco
while   : WHILE condicao ':' bloco
for     : FOR identificador IN expressao ':' bloco
funcao  : DEF identificador '(' parametros ')' ':' bloco
bloco   : INIDEBL lista_comandos FIMDEBL
```

Todo `bloco` é delimitado por `INIDEBL ... FIMDEBL`, que fazem o papel de
`{` e `}`. O parser não sabe nada sobre espaços: ele só vê os tokens que o
scanner gerou. Como o bloco só termina com `FIMDEBL`, o `else` de um `if`
aninhado sempre pertence ao `if` certo, e não existe o problema do
*dangling else*.

**Demais regras**

| Regra | Observação |
|---|---|
| `atribuicao : identificador '=' expressao` | `x = expr` |
| `parametros : %empty \| parametro \| parametro ',' parametros` | Lista de parâmetros, possivelmente vazia: `()`, `(a)`, `(a, b, c)`. |
| `return : RETURN \| RETURN expressao` | `return` com ou sem valor. |
| `import : IMPORT identificador` | Não aparece em `gramatica-base`; foi definida como `import NOME`. |
| `condicao : expressao op_relacional expressao` | Comparação simples, sem `and`/`or`. |
| `op_relacional : IGUAL \| DIFERENTE \| ...` | Os 6 operadores relacionais. O valor de cada alternativa é o código do token (`$$ = MENOR`), usado para escolher a instrução de comparação. |
| `identificador : NOME`, `numero : NUMERO` | Ligam os não-terminais da BNF aos tokens do scanner. |

> Os não-terminais `if`, `while`, `for` e `return` têm o nome de palavras
> reservadas do C. Isso não dá problema porque o Bison não gera identificadores
> C para não-terminais, e os tokens correspondentes estão em maiúsculas.

### 4.4 Seção de código do usuário (linhas 232–313)

**`yyerror(msg)`**: chamada pelo Bison quando encontra um token que não cabe
em nenhuma regra (e também por `trata_indentacao`). Imprime a mensagem com a
linha atual (`yylineno`). Depois disso `yyparse` retorna 1, porque não há
recuperação de erro (a gramática não usa o token `error`).

**`main(argc, argv)`**:

1. Se o primeiro argumento é `-t`, liga `mostrar_tabela` (imprime cada escopo
   da tabela de símbolos quando ele é fechado).
2. Se recebeu um arquivo, abre-o em `yyin`. Se não conseguir abrir,
   `perror` mostra o motivo e o programa sai com código 1.
3. Sem arquivo, lê de `stdin` (por exemplo, `./analisador < testes/teste`).
4. Calcula o nome da classe com `nome_classe`: o nome do arquivo sem pasta e
   sem extensão, com caracteres inválidos em Java trocados por `_`
   (`teste-execucao` → `teste_execucao`; sem arquivo, `Programa`).
5. Chama `sem_inicia()`, que abre o escopo global da tabela de símbolos, e
   `cod_inicia(classe)`, que começa o método `main`.
6. Chama `yyparse()`. Se retornar 1 (erro sintático), sai com 1.
7. Se `erros_semanticos > 0`, imprime o total e sai com 1.
8. Senão, escreve `<classe>.j` na pasta do arquivo-fonte (`cod_escreve`),
   imprime `Programa correto (...)` e o caminho do `.j`, e sai com 0.

### 4.5 Os 5 conflitos esperados (`%expect 5`)

A gramática não tem separador de comandos (nem `;` nem `NEWLINE`), então este
trecho é ambíguo:

```python
return
x = 1
```

Os tokens são `RETURN NOME '=' NUMERO`. Depois de `RETURN`, com `NOME` como
lookahead, o parser tem duas opções:

- **reduce**: fechar `return : RETURN` e tratar `x = 1` como outro comando;
- **shift**: começar `return : RETURN expressao` com `x` como expressão.

O mesmo acontece com os outros dois tokens que podem iniciar uma expressão:
`NUMERO` e `'('`. São 3 conflitos do `return`. O Bison resolve todos com **shift**,
ou seja, a expressão é associada ao `return`. Por isso um `return` sem valor
precisa ser o último comando do bloco (como em `def nada()` no arquivo
`teste`), e é exatamente aí que ele aparece na prática.

**Os 2 conflitos da chamada de função.** Pela mesma razão, este trecho é
ambíguo:

```python
y = x
(x + 1) * 2
```

Depois de `NOME`, com `'('` como lookahead, o parser pode reduzir `fator :
identificador` (e `(x + 1) * 2` é um novo comando) ou fazer shift do `'('`
(e é a chamada `x(x + 1)`). O conflito aparece em 2 estados: no início de um
comando (onde o nome ainda pode ser o lado esquerdo de uma atribuição) e
dentro de uma expressão. O Bison faz **shift**: vale a chamada, que é o que
`f(x)` significa em Python. A consequência é que um comando não pode começar
com `(` logo depois de um comando que termina com um nome.

Para ver os estados e conflitos em detalhe: `bison -d -v -o build/gramatica.tab.c src/gramatica.y` gera
`build/gramatica.output`.

---

## 5. O analisador semântico — `semantico.c` e `tabela.c`

### 5.1 Onde ele entra: tradução dirigida pela sintaxe

Não existe uma fase separada que percorre uma árvore. As verificações são
feitas **nas ações das regras do Bison**, no momento em que cada regra é
reduzida. Como o parser é ascendente (bottom-up), uma ação só roda **depois**
que todos os símbolos do lado direito foram reconhecidos. Isso define a ordem
das verificações:

```
x = x + 1
    └─┬─┘  1º: reduz expressao → ação de fator usa x (busca na tabela)
└───┬───┘  2º: reduz atribuicao → ação declara/atualiza x
```

Por isso `x = x + 1` com `x` ainda não declarado é um erro: o uso (à direita)
é verificado antes da declaração (à esquerda).

Quando uma informação precisa estar na tabela **antes** de o restante da regra
ser analisado, usa-se uma **ação no meio da regra** (*mid-rule action*):

| Regra | Ação no meio | Por quê |
|---|---|---|
| `funcao : DEF identificador { ... } '(' parametros ')' ':' bloco { ... }` | declara a função e **abre o escopo** dela | Parâmetros e corpo precisam ser inseridos no escopo novo, e não no de fora. |
| `for : FOR identificador IN expressao { ... } ':' bloco` | declara a variável de controle | O corpo do laço já pode usá-la. Fica depois da `expressao`, então `for i in i:` dá erro. |

O Bison implementa uma ação no meio criando um não-terminal vazio (`$@1`,
`$@2`...) que é reduzido naquele ponto. Como cada uma dessas regras tem uma
única alternativa, isso não cria conflitos novos (os conflitos existentes
vêm do `return` e da chamada de função, veja 4.5). O mesmo vale para as ações
do gerador de código (seção 6).

### 5.2 Atributos (valores semânticos)

| Símbolo | Tipo | Conteúdo | Origem |
|---|---|---|---|
| `NOME` | `char *` | lexema (cópia com `strdup`) | scanner (`yylval.nome`) |
| `NUMERO` | `double` | valor numérico | scanner (`yylval.num`) |
| `identificador` | `char *` | o mesmo nome do `NOME` | ação padrão `$$ = $1` |
| `numero`, `fator`, `termo`, `expressao` | `InfoExpr` | `{ constante, valor }` | sintetizado pelas ações |
| todos | `YYLTYPE` (`@n`) | linha do símbolo | `yylloc` / `%locations` |

Todos os atributos são **sintetizados** (sobem dos filhos para o pai), o que
combina com o parser ascendente. O que seria um atributo herdado, o *escopo
atual*, fica numa variável global: o topo da pilha de escopos da tabela de
símbolos.

`identificador` não consulta a tabela, porque o mesmo não-terminal aparece em
contextos de **declaração** (lado esquerdo de `=`, `for`, `def`, parâmetro,
`import`) e de **uso** (`fator`). Ele só repassa o nome; quem decide o que
fazer é a regra que o contém. A string é liberada (`free`) por essa regra.

### 5.3 A tabela de símbolos — `tabela.h` / `tabela.c`

**Estruturas**

```c
typedef struct Simbolo {
    char *nome;
    Categoria categoria;          // CAT_VARIAVEL, CAT_PARAMETRO, CAT_FUNCAO, CAT_MODULO
    int linha;                    // linha da declaração
    int usos;                     // quantas vezes foi lido numa expressão
    int num_params;               // só para funções
    char *nome_jvm;               // só para funções: nome do método (ex.: externa$dobro)
    int slot;                     // slot local na JVM, ou -1 (campo estático)
    struct Simbolo *prox_hash;    // próximo no mesmo balde da hash
    struct Simbolo *prox_ordem;   // próximo na ordem de declaração
} Simbolo;

typedef struct Escopo {
    char *nome;                   // "global" ou nome da função
    char *nome_jvm;               // método JVM do escopo ("main" no global)
    int nivel;                    // 0 = global, 1 = função, 2 = função aninhada...
    int prox_slot;                // próximo slot local livre na JVM
    Simbolo *funcao;              // símbolo da função dona do escopo
    Simbolo *baldes[TAM_HASH];    // tabela hash (31 baldes, encadeamento)
    Simbolo *primeiro, *ultimo;   // lista na ordem de declaração
    struct Escopo *pai;           // escopo que envolve este
} Escopo;
```

**Organização: pilha de escopos, cada um com uma tabela hash**

```
                 ┌──────────── Escopo "interna" (nível 2) ─────┐
  atual ───────► │ baldes: [q]                                 │
                 └──────────────────────┬──────────────────────┘
                                        │ pai
                 ┌──────────── Escopo "externa" (nível 1) ─────┐
                 │ baldes: [p] [interna]                       │
                 └──────────────────────┬──────────────────────┘
                                        │ pai
                 ┌──────────── Escopo "global" (nível 0) ──────┐
                 │ baldes: [math] [externa] [x] [y] ...        │
                 └──────────────────────┬──────────────────────┘
                                        │ pai
                                       NULL
```

- **Hash por escopo.** A função hash é a djb2 (`h = h * 33 + c`) módulo 31. As
  colisões são resolvidas por encadeamento (`prox_hash`), inserindo no início
  do balde. Busca e inserção custam O(1) em média.
- **Lista de ordem de declaração** (`primeiro`/`ultimo`/`prox_ordem`): a hash
  não preserva ordem, então cada símbolo também entra no fim de uma lista. Ela
  é usada para imprimir a tabela (`-t`), verificar símbolos não usados e
  liberar a memória.
- **Pilha de escopos** pelo ponteiro `pai`. A variável `atual` (estática em
  `tabela.c`) é o topo.

**Operações**

| Função | O que faz |
|---|---|
| `ts_abre_escopo(nome, nome_jvm, funcao)` | Empilha um escopo novo com `nivel = pai + 1` e `prox_slot` = 0 (função) ou 1 (global, pois o slot 0 do `main` é o `String[] args`). |
| `ts_fecha_escopo()` | Desempilha o escopo atual e libera todos os seus símbolos. |
| `ts_insere(nome, cat, linha)` | Insere no escopo **atual** (na hash e na lista) e decide o armazenamento na JVM (veja abaixo). |
| `ts_busca_local(nome)` | Procura **só** no escopo atual. Usada em **declarações** (redeclaração, parâmetro repetido, atribuição que cria local). |
| `ts_busca(nome)` | Procura do escopo atual até o global, subindo por `pai`; devolve a declaração mais interna. Usada nos **usos** de nomes. |
| `ts_busca_escopo(nome, &onde)` | Igual, mas informa também **em qual escopo** achou (usada para detectar closures). |
| `ts_novo_temporario()` | Reserva 2 slots locais no escopo atual (para os temporários do `for`). |
| `ts_imprime_escopo(e)` | Imprime os símbolos na ordem de declaração. |

**Ciclo de vida dos escopos**

| Momento | Ação |
|---|---|
| `main`, antes do `yyparse` | `sem_inicia()` → abre `global` (nível 0) |
| `def f` (ação no meio de `funcao`) | insere `f` no escopo atual e abre o escopo `f` |
| fim da regra `funcao` | `sem_fim_funcao()` → verifica não usados, imprime (`-t`) e fecha |
| redução de `programa` | `sem_finaliza()` → idem para o global |

`if`, `while` e `for` **não** abrem escopo, como em Python: uma variável
criada dentro de um `if` continua visível depois dele.

**Armazenamento na JVM.** Ao inserir uma variável ou um parâmetro,
`ts_insere` decide onde o valor vai morar quando o programa executar:

| Onde foi declarado | Armazenamento | Instruções |
|---|---|---|
| escopo global (nível 0) | campo estático da classe (`slot = -1`) | `getstatic` / `putstatic` |
| função (nível ≥ 1) | slot local do método: `slot = prox_slot`, `prox_slot += 2` | `dload n` / `dstore n` |

Cada `double` ocupa **2 slots** na JVM. Os parâmetros são inseridos primeiro e
na ordem, então ocupam os slots 0, 2, 4…, que é exatamente onde a JVM coloca
os argumentos de um método estático. Ao fim da função, `prox_slot` é o valor
de `.limit locals`. Funções recebem `nome_jvm`: funções aninhadas viram
métodos com o prefixo da função externa (`externa$dobro`).

Como um escopo é **destruído** ao fechar, a tabela mostra a qualquer momento
exatamente os nomes visíveis naquele ponto do programa. Por isso a opção `-t`
imprime cada escopo no momento em que ele fecha, com os contadores de uso já
completos:

```
$ ./analisador -t testes/teste
=== Escopo 'fatorial' (nível 1) ===
  Nome           Categoria   Linha  Usos  JVM
  n              parâmetro   3      3     slot local 0
  resultado      variável    4      2     slot local 2
...
=== Escopo 'global' (nível 0) ===
  Nome           Categoria   Linha  Usos  JVM
  math           módulo      1      0
  fatorial       função      3      0     método fatorial, 1 parâmetro(s)
  media          função      10     0     método media, 3 parâmetro(s)
  nada           função      13     0     método nada, 0 parâmetro(s)
  x              variável    16     9     campo estático
  ...
```

### 5.4 Regras semânticas verificadas

| Regra (gramática) | Função | Verificação | Resultado |
|---|---|---|---|
| `fator : identificador` | `sem_uso_nome` | o nome existe em algum escopo visível (`ts_busca`)? | **erro** `'x' não foi declarado` |
| | | é uma função ou um módulo? (a linguagem só tem valores numéricos) | **erro** `... não pode ser usado como valor numérico` |
| | | é variável/parâmetro de uma função **externa** (achado num escopo que não é o atual nem o global)? | **erro** `... (closure) não é suportado` |
| | | incrementa `usos` | — |
| `fator : identificador '(' argumentos ')'` | `sem_chamada` | o nome existe? | **erro** `função 'g' não foi declarada` |
| | | é uma função? | **erro** `'x' é variável ... e não pode ser chamado` |
| | | nº de argumentos = `num_params`? | **erro** `função 'f' espera 2 argumento(s), mas recebeu 1` |
| `atribuicao` | `sem_atribuicao` | não existe no escopo atual → declara variável local (mesmo que exista uma global com o mesmo nome) | — |
| | | existe como variável/parâmetro → reatribuição | — |
| | | existe como função/módulo | **erro** `... não pode receber atribuição` |
| `for` (no meio) | `sem_variavel_for` | igual à atribuição | — |
| `funcao` (no meio) | `sem_inicia_funcao` | o nome já existe no escopo atual? | **erro** `redeclaração de 'f' ...` |
| `parametro` | `sem_parametro` | parâmetro repetido na mesma função? | **erro** `parâmetro 'a' repetido ...` |
| | | incrementa `num_params` da função | — |
| `return` | `sem_return` | o escopo atual é o global (nível 0)? | **erro** `'return' fora de uma função` |
| `import` | `sem_import` | módulo já importado | **aviso** |
| | | nome já usado por variável/função | **erro** `import 'm' conflita com ...` |
| `termo '/' fator` | `sem_binaria` | divisor é uma constante igual a 0? | **erro** `divisão por zero` |
| fim de escopo | `verifica_nao_usados` | variável ou parâmetro com `usos == 0` | **aviso** |

Detalhes:

- **Erros não interrompem.** Cada erro incrementa `erros_semanticos` e a análise
  continua. Para não repetir o mesmo erro a cada uso, um nome não declarado é
  inserido na tabela (com `usos = 1`) depois do primeiro erro.
- Uma função com nome repetido ainda tem o seu escopo aberto (com
  `funcao = NULL`), para que o corpo seja analisado normalmente. Por isso
  `sem_return` olha o `nivel` do escopo, e não o ponteiro `funcao`.
- A busca do escopo atual até o global implementa a resolução de nomes de
  Python (local → funções externas → global). Uma função aninhada **chama**
  funções da externa e usa globais normalmente, mas não pode ler variáveis
  locais da função externa: na JVM cada função é um método estático separado,
  e um método não enxerga os slots locais de outro (implementar closures
  exigiria passar essas variáveis como parâmetros ou objetos extras).
- A função é inserida **antes** de abrir o seu escopo, então o próprio nome
  já é visível no corpo (necessário para recursão).
- `fflush(stdout)` antes de cada mensagem mantém erros (`stderr`) e tabela
  (`stdout`) na ordem certa no terminal.

### 5.5 Dobramento de constantes e divisão por zero

O atributo `InfoExpr` de cada expressão diz se o valor dela é conhecido em
tempo de compilação:

```
numero : NUMERO          → { constante = 1, valor = NUMERO }
fator  : identificador   → { constante = 0 }
fator  : '(' expressao ')' → $2
a op b                   → constante se a e b forem; valor = a op b
```

Com isso, `x / 0` e também `x / (3 - 3)` são detectados. O valor é `double`
para que `x / (1 / 2)` **não** seja acusado (com divisão inteira, `1 / 2`
daria 0).

---

## 6. O gerador de código — `codigo.c` (Jasmin → JVM)

### 6.1 Por que Jasmin

A JVM executa arquivos `.class`, que são binários. Gerar o binário direto
exigiria montar a *constant pool*, calcular deslocamentos dos saltos, etc.
O **Jasmin** é um montador: lê um texto com uma instrução da JVM por linha,
com rótulos simbólicos (`L3:`, `goto L3`), e gera o `.class`. O compilador só
precisa escrever texto. O Jasmin 2.4 (`lib/jasmin.jar`) gera arquivos da
versão 45.3, que a JVM atual ainda aceita e que dispensam as tabelas
`StackMapTable` exigidas nas versões novas.

### 6.2 Estratégia: emissão durante o parsing

A JVM é uma **máquina de pilha**: `a + b` vira "empilha a, empilha b, soma".
Num parser ascendente, as reduções acontecem em **pós-ordem** (primeiro os
operandos, depois o operador), então basta cada ação emitir a sua instrução:

```
y = (x + 2) * 3        redução                     instrução emitida
                       fator : identificador (x)   getstatic exemplo/x D
                       numero : NUMERO (2)         ldc2_w 2 / l2d
                       expressao '+' termo         dadd
                       numero : NUMERO (3)         ldc2_w 3 / l2d
                       termo '*' fator             dmul
                       atribuicao                  putstatic exemplo/y D
```

Mesmo assim, o código não pode ir direto para o arquivo: o cabeçalho de cada
método (`.limit stack`, `.limit locals`) e a lista de campos globais só são
conhecidos no fim. Por isso:

- cada método em construção tem um **buffer** em memória (`Metodo.corpo`);
- os métodos formam uma **pilha**, paralela à pilha de escopos: um `def`
  dentro de outro empilha um método novo, e ao fim ele é desempilhado e o
  seu texto completo vai para o buffer `metodos`;
- `cod_escreve` só monta o arquivo `.j` no fim, e o `main` só o chama se não
  houver erros.

### 6.3 Tradução de cada construção

Todos os valores são `double` (descritor `D`).

| Construção | Código Jasmin |
|---|---|
| programa `teste` | `.class public teste` / `.super java/lang/Object` |
| código global | método `main([Ljava/lang/String;)V`, terminado com `return` |
| variável global `x` | `.field public static x D`; `getstatic teste/x D` / `putstatic teste/x D` |
| parâmetro ou local | `dload n` / `dstore n` (slot vindo da tabela de símbolos, 5.3) |
| `def f(a, b)` | `.method public static f(DD)D` |
| `f(e1, e2)` | código de `e1`, código de `e2`, `invokestatic teste/f(DD)D` |
| número inteiro | `dconst_0` / `dconst_1`, ou `ldc2_w N` (long) + `l2d` |
| `+ - * /` | `dadd`, `dsub`, `dmul`, `ddiv` |
| `x = e` | código de `e`, `dstore`/`putstatic` |
| `return e` / `return` | código de `e` ou `dconst_0`, depois `dreturn` |
| comando `e` (só uma expressão) | código de `e`, `invokestatic teste/imprime(D)V` |
| `import m` | nada |

Detalhes:

- **Literais.** O Jasmin 2.4 lê o literal double de `ldc2_w` com precisão
  de `float` (`ldc2_w 1e20` vira 1.0000000200408773E20). Como os números da
  linguagem são inteiros, eles são carregados como **long** (exato) e
  convertidos com `l2d`. Valores fora da faixa do long usam
  `ldc "1e+20"` + `Double.parseDouble`.
- **Impressão.** `imprime(D)V` é um método auxiliar escrito em Jasmin e
  incluído em toda classe gerada. Se o valor for inteiro (e menor que 10^15),
  imprime como `long` (`195`); senão, como `double` (`3.5`, `1.0E20`).
- **Fim de função.** Todo método termina com `dconst_0` / `dreturn`, então uma
  função sem `return` (ou com `return` só dentro de um `if`) devolve 0. Se o
  corpo já terminou com `return`, essas duas instruções ficam inalcançáveis,
  o que a JVM aceita.
- **Prólogo das locais.** O verificador de bytecode da JVM rejeita um método
  que **pode** ler um slot antes de escrevê-lo, como em:

  ```python
  def g(a):
      if a > 0:
          r = a * 10
      return r        # r só recebe valor se a > 0
  ```

  O semântico aceita isso (não faz análise de fluxo, veja 8), então cada
  método começa zerando as suas variáveis locais (`dconst_0` / `dstore n`).
  Em Python, `g(-5)` daria `UnboundLocalError`; aqui devolve 0.
- **`.limit stack`.** `emite(efeito, ...)` recebe o efeito de cada instrução
  na pilha (`dadd`: −2, `dload`: +2...) e guarda a altura máxima. Como todo
  comando deixa a pilha vazia, a contagem em linha reta dá o valor exato.

### 6.4 Controle de fluxo: rótulos e ações no meio da regra

Os saltos usam rótulos `L0`, `L1`... (contador global). O ponto delicado é
emitir cada rótulo **na posição certa** do código, ou seja, numa redução que
aconteça naquele momento do parsing.

**Condição.** `condicao` emite a comparação e um salto para um rótulo novo,
tomado quando a condição é **falsa**, e devolve esse rótulo como valor:

| Operador | Instruções | Salta (falso) se |
|---|---|---|
| `==` | `dcmpl`, `ifne` | diferente |
| `!=` | `dcmpl`, `ifeq` | igual |
| `<` | `dcmpg`, `ifge` | ≥ |
| `<=` | `dcmpg`, `ifgt` | > |
| `>` | `dcmpl`, `ifle` | ≤ |
| `>=` | `dcmpl`, `iflt` | < |

`dcmpl`/`dcmpg` deixam −1, 0 ou 1 na pilha e só diferem quando um lado é NaN
(−1 ou 1). A escolha acima faz toda comparação com NaN ser falsa, como em
Java e Python.

**if / else.**

```
if c:                <c>, ifXX Lf          ← ação de condicao
    A                <A>
                     goto Lfim, Lf:        ← ação de inicio_if
else:
    B                <B>
                     Lfim:                 ← ação de if
```

O `goto Lfim` / `Lf:` tem de ficar **entre** os dois blocos. Uma ação no
meio de `IF condicao ':' bloco • ELSE ':' bloco` geraria conflito com a forma
sem `else`, então as duas formas foram fatoradas em `inicio_if`, cuja ação
roda exatamente nesse ponto. Sem `else`, o `goto Lfim` salta para a instrução
seguinte, o que é inofensivo.

**while.** O rótulo de início precisa vir **antes** do código da condição.
Como a condição é reduzida antes de qualquer outra ação da regra, o rótulo é
emitido numa ação no meio, logo depois de `WHILE`:

```
while c:      Linicio:              ← ação no meio (depois de WHILE)
    A         <c>, ifXX Lf          ← ação de condicao
              <A>
              goto Linicio, Lf:     ← ação do fim da regra
```

**for.** `for i in n` significa `for i in range(n)` (todos os valores são
números). O limite é calculado uma vez e o laço usa um **contador oculto**,
então alterar `i` dentro do corpo não muda a iteração, como em Python:

```
for i in n:       <n>, dstore lim, dconst_0, dstore cont   ← ação no meio
    A             Linicio: dload cont, dload lim, dcmpg, ifge Lfim
                  dload cont, <armazena em i>
                  <A>
                  cont = cont + 1, goto Linicio, Lfim:     ← ação do fim
```

Os slots `lim` e `cont` vêm de `ts_novo_temporario()`. Os rótulos e slots são
passados da ação do meio para a do fim pelo valor `$<laco>5` (tipo
`InfoLaco`).

### 6.5 Exemplo

```python
def media(a, b):
    m = (a + b) / 2
    return m

x = 5
if x > 0:
    x = media(x, 10)
else:
    x = 0
x
```

```
.method public static media(DD)D       .method public static main([Ljava/lang/String;)V
    .limit stack 4                         .limit stack 4
    .limit locals 6                        .limit locals 1
    dconst_0          ; prólogo: m = 0     ldc2_w 5
    dstore 4                               l2d
    dload 0           ; a                  putstatic exemplo/x D
    dload 2           ; b                  getstatic exemplo/x D
    dadd                                   dconst_0
    ldc2_w 2                               dcmpl
    l2d                                    ifle L0              ; x > 0 falso
    ddiv                                   getstatic exemplo/x D
    dstore 4          ; m                  ldc2_w 10
    dload 4                                l2d
    dreturn                                invokestatic exemplo/media(DD)D
    dconst_0          ; retorno padrão     putstatic exemplo/x D
    dreturn                                goto L1
.end method                            L0:
                                           dconst_0
                                           putstatic exemplo/x D
                                       L1:
                                           getstatic exemplo/x D
                                           invokestatic exemplo/imprime(D)V
                                           return
                                       .end method
```

Saída de `./executa.sh exemplo`: `7.5`.

### 6.6 Testes

| Arquivo | O que exercita |
|---|---|
| `teste` | programa original; imprime `195` (mesmo valor que o Python calcula) |
| `teste-execucao` + `teste-execucao.esperado` | recursão (`fatorial`), `for` com contador oculto, `if`/`else` com variável criada nos dois ramos, função aninhada, função sem `return`, divisão fracionária, número grande, `while` |
| `teste-semantico` | erros semânticos, incluindo closure |

```sh
./executa.sh testes/teste-execucao 2>/dev/null | diff - testes/teste-execucao.esperado
```

---

## 7. Exemplo completo de execução

Entrada:

```python
if x > 0:
    x = x + 1
y = 2
```

| Passo | Estado do Flex | Entrada lida | Ação | Token entregue ao Bison |
|---|---|---|---|---|
| 1 | — | — | 1ª chamada: `BEGIN(INDENT)` | — |
| 2 | INDENT | `i` (0 espaços) | `yyless`, largura 0 = topo (0) → nada | — |
| 3 | INITIAL | `if` | palavra reservada | `IF` |
| 4 | INITIAL | `x` | `{NOME}` | `NOME` |
| 5 | INITIAL | `>` | operador | `MAIOR` |
| 6 | INITIAL | `0` | `{NUMERO}+` | `NUMERO` |
| 7 | INITIAL | `:` | caractere | `':'` |
| 8 | INITIAL | `\n` | `BEGIN(INDENT)` | — |
| 9 | INDENT | `    x` | largura 4 > 0 → empilha 4 | `INIDEBL` |
| 10 | INITIAL | `x = x + 1` | ... | `NOME '=' NOME '+' NUMERO` |
| 11 | INITIAL | `\n` | `BEGIN(INDENT)` | — |
| 12 | INDENT | `y` | largura 0 < 4 → desempilha | `FIMDEBL` |
| 13 | INITIAL | `y = 2` | ... | `NOME '=' NUMERO` |
| 14 | INITIAL | `\n` | `BEGIN(INDENT)` | — |
| 15 | INDENT | EOF | `topo == 0` → `yyterminate()` | fim (0) |

A coluna "Token" mostra só o código; junto com ele vão `yylval` (`"x"`, `0`,
`"y"`...) e `yylloc` (linha 1, 2 ou 3).

Sequência que o Bison recebe:

```
IF NOME MAIOR NUMERO ':' INIDEBL NOME '=' NOME '+' NUMERO FIMDEBL NOME '=' NUMERO <fim>
```

E a derivação que ele reconhece:

```
programa
└── lista_comandos
    ├── comando → if
    │   ├── IF
    │   ├── condicao: expressao(x)  op_relacional(>)  expressao(0)
    │   ├── ':'
    │   └── bloco
    │       ├── INIDEBL
    │       ├── lista_comandos → comando → atribuicao: x = x + 1
    │       └── FIMDEBL
    └── lista_comandos
        └── comando → atribuicao: y = 2
```

Ações semânticas, na ordem em que as reduções acontecem:

| Redução | Ação | Efeito na tabela |
|---|---|---|
| `fator : identificador` (`x` da condição) | `sem_uso_nome("x", 1)` | `x` não existe → **erro**: `'x' não foi declarado`; `x` é inserido no global |
| `numero : NUMERO` (`0`) | `sem_numero(0)` | — (`InfoExpr` constante 0) |
| `fator : identificador` (`x` de `x + 1`) | `sem_uso_nome("x", 2)` | encontrado, `usos++` |
| `expressao : expressao '+' termo` | `sem_binaria(...)` | — (não constante) |
| `atribuicao` (`x = ...`) | `sem_atribuicao("x", 2)` | já existe no global → reatribuição |
| `atribuicao` (`y = 2`) | `sem_atribuicao("y", 3)` | `y` inserido no global |
| `programa` | `sem_finaliza()` | aviso: `y` nunca usada; fecha o global |

Saída:

```
Erro semântico na linha 1: 'x' não foi declarado
Aviso na linha 3: variável 'y' recebe valor mas nunca é usada
1 erro(s) semântico(s) encontrado(s).
```

O programa é sintaticamente correto, mas é rejeitado pela análise semântica
porque usa `x` antes de atribuir um valor a ele, e nenhum `.j` é gerado. Com
uma linha `x = 5` no início, a saída seria só o aviso sobre `y`,
`Programa correto (léxica, sintática e semanticamente).` e o `.j` gerado.

---

## 8. Limitações conhecidas

- Não há comentários: `#` gera erro léxico.
- Números são só inteiros.
- Condições aceitam uma única comparação (sem `and`, `or`, `not`).
- Não há strings nem listas; o único tipo é número (`double` na JVM).
- `return` sem valor deve ser o último comando do bloco (veja 4.5).
- A análise léxica/sintática para no primeiro erro, sem recuperação (a
  semântica continua e lista todos).
- Um comando não pode começar com `(` logo depois de um comando que termina
  com um nome: `y = x` seguido de `(x + 1)` é lido como a chamada `x(x + 1)`
  (veja 4.5).
- Não há closures: uma função aninhada não pode usar variáveis locais da
  função externa (veja 5.4).
- Toda função devolve um número: `return` sem valor e o fim da função
  devolvem 0 (em Python seria `None`).
- Divisão por zero calculada em tempo de execução não gera erro: o resultado
  é `Infinity` ou `NaN`, como em `double` de Java (em Python seria
  `ZeroDivisionError`).
- Nomes precisam ser declarados **antes** do uso, na ordem do texto. Em Python,
  uma função pode usar uma global definida depois dela (o nome só é resolvido
  quando a função é chamada); aqui isso é erro.
- Dentro de uma função, `x = x + 1` com `x` global lê o `x` global e cria um
  `x` local. Em Python isso seria `UnboundLocalError`.
- Não há análise de fluxo: uma variável atribuída só dentro de um `if` é
  considerada declarada depois dele, mesmo que o `if` não execute. Na
  execução ela vale 0 (variáveis locais são zeradas no início da função, e
  campos estáticos começam em 0).
- `for i in n` só existe na forma `range(n)`; não há como iterar sobre
  outra coisa.
