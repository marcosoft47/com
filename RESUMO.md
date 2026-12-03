# Resumo do sistema

Este é um **compilador** para uma linguagem parecida com Python, definida em
`gramatica-base`, que gera código para a **JVM**. Ele lê um arquivo-fonte e
aponta os erros com o número da linha: o primeiro erro léxico, de indentação
ou sintático (que interrompe a análise), ou **todos** os erros semânticos
(nomes não declarados, redeclarações, `return` fora de função, número errado
de argumentos, divisão por zero...). Se o programa estiver correto, gera um
arquivo em assembly **Jasmin** (`.j`), que o montador Jasmin transforma em
bytecode (`.class`) e a JVM executa. Não há árvore sintática: análise
semântica e geração de código são feitas durante o próprio parsing.

Para os detalhes de cada seção dos arquivos, veja [`FLUXO.md`](FLUXO.md).

---

## 1. Funcionamento em uma frase por etapa

```
arquivo-fonte ──► [Flex: yylex]  ──tokens──► [Bison: yyparse] ──► erros, ou...
                  caracteres → tokens        tokens → estrutura   │
                                                                  │ ações das regras
                                              ┌───────────────────┴──────────────┐
                                              ▼                                  ▼
                                        [semantico.c] ◄──► [tabela.c] ◄──► [codigo.c]
                                        regras de sentido   tabela de        instruções
                                                            símbolos         Jasmin
                                                                                 │
     ... prog.j ──► [Jasmin] ──► prog.class ──► [JVM: java prog] ──► saída  ◄────┘
```

1. O **analisador léxico** (`gramatica.l`, gerado pelo Flex) lê caracteres e os
   agrupa em tokens: palavras reservadas, identificadores, números, operadores,
   e os tokens especiais `INIDEBL` e `FIMDEBL`, que ele cria a partir da indentação.
2. O **analisador sintático** (`gramatica.y`, gerado pelo Bison) pede os tokens
   um de cada vez e verifica se a sequência pode ser derivada a partir de
   `programa`.
3. O **analisador semântico** (`semantico.c`) é chamado pelas **ações** das
   regras do Bison, no momento em que cada regra é reduzida. Ele consulta e
   atualiza a **tabela de símbolos** (`tabela.c`) para verificar se o programa
   faz sentido: se cada nome usado foi declarado, se não há redeclarações, etc.
4. O **gerador de código** (`codigo.c`) também é chamado pelas ações: cada
   redução emite as instruções da JVM correspondentes, usando a tabela de
   símbolos para saber onde cada variável está guardada. No fim, se não houve
   erros, escreve o arquivo `.j`.
5. O **Jasmin** (`lib/jasmin.jar`) monta o `.j` em `.class`, e a **JVM** o
   executa. O script `executa.sh` faz as três etapas.
6. A compilação funciona em **pipeline sob demanda e numa passada só**: o
   parser chama `yylex()` sempre que precisa de mais um token, e verificações e
   código são produzidos conforme as regras são reconhecidas. A entrada não é
   tokenizada inteira antes, e não há uma segunda passada sobre uma árvore.

---

## 2. Destaque: a tabela de símbolos

A tabela de símbolos é a estrutura central do analisador semântico e do
gerador de código. Ela responde, a cada ponto do programa, a duas perguntas:
**"que nomes existem aqui, e o que eles são?"** (semântica) e **"onde o valor
de cada nome fica na JVM?"** (geração de código).

### 2.1 O que é guardado

Cada nome declarado vira um `Simbolo`:

| Campo | Conteúdo |
|---|---|
| `nome` | o identificador |
| `categoria` | `variável`, `parâmetro`, `função` ou `módulo` |
| `linha` | onde foi declarado (para as mensagens de erro) |
| `usos` | quantas vezes foi lido numa expressão (para avisar sobre não usados) |
| `num_params` | número de parâmetros (só funções); conferido em cada chamada |
| `nome_jvm` | nome do método na JVM (só funções; ex.: `externa$dobro`) |
| `slot` | slot local na JVM, ou −1 para variáveis globais (campos estáticos) |

Não há campo de tipo: a linguagem só tem números, então a "checagem de tipos"
se resume a impedir que uma função ou um módulo seja usado como número.

Um nome é **declarado** quando aparece em: atribuição (`x = ...`), variável de
`for`, `def` (a função e cada parâmetro) e `import`. É **usado** quando aparece
numa expressão, como valor (`x`) ou chamada (`f(x)`).

### 2.2 Como ela é organizada: pilha de escopos + hash

```
  atual ──► [ escopo "interna"  nível 2 | hash: q              ]
                          │ pai
            [ escopo "externa"  nível 1 | hash: p, interna     ]
                          │ pai
            [ escopo "global"   nível 0 | hash: math, x, y, ...]
                          │ pai
                         NULL
```

- **Um escopo por região de nomes.** Há o escopo global e um escopo para cada
  `def`. Blocos de `if`, `while` e `for` **não** criam escopo (como em
  Python): o que é criado dentro de um `if` continua visível depois dele.
- **Cada escopo é uma tabela hash** de 31 baldes (função djb2, colisões por
  encadeamento), com busca e inserção em O(1) em média. Cada escopo também
  mantém uma lista na **ordem de declaração**, usada para imprimir a tabela,
  procurar símbolos não usados e liberar a memória.
- **Os escopos formam uma pilha**, encadeada pelo ponteiro `pai`. O topo é o
  escopo em que o parser está no momento.

### 2.3 As duas buscas

A diferença entre declarar e usar um nome está em **onde** se procura:

| Busca | Onde procura | Usada em | Exemplo de erro que detecta |
|---|---|---|---|
| `ts_busca_local` | só no escopo atual | declarações | `def f(a, a)`, função redeclarada, atribuição a uma função |
| `ts_busca` | do escopo atual até o global, subindo por `pai` | usos em expressões e chamadas | `'x' não foi declarado`, número errado de argumentos |

`ts_busca` devolve a declaração **mais interna**, o que implementa o
*sombreamento* e a resolução de nomes de Python (local → funções externas →
global). Uma variante informa também **em qual escopo** o nome foi achado: se
for uma variável de uma função externa (nem do escopo atual, nem global), é
uma *closure*, que não é suportada na JVM (cada função é um método separado,
que não enxerga as locais de outro). Por exemplo, dentro de uma função, `soma = 1` cria uma variável local
`soma` mesmo que exista uma função global `soma`, e a partir daí `soma` se
refere à variável local.

### 2.4 Ciclo de vida durante a análise

Como o parser é ascendente, uma ação só roda quando a regra inteira foi lida.
Para que parâmetros e corpo de uma função caiam no escopo certo, o escopo é
aberto por uma **ação no meio da regra**, logo depois de `def nome`:

```
def media(a, b, c):        ← ação no meio: insere "media" no global; abre escopo "media"
    return (a + b + c) / 3 ← parâmetros inseridos ao reduzir cada "parametro"; usos buscados
                           ← fim da regra funcao: avisa não usados, imprime (-t), FECHA o escopo
```

| Momento | Operação |
|---|---|
| início (`main`) | abre o escopo `global` |
| `def f` | insere `f` no escopo atual (antes do corpo, permitindo recursão) e abre o escopo `f` |
| cada parâmetro | insere no escopo `f`, recebe o próximo slot e incrementa `num_params` de `f` |
| fim da função | o gerador lê o escopo para montar o método (`.limit locals`, prólogo); depois, verifica não usados e **destrói** o escopo `f` |
| fim do programa | o gerador lê as variáveis globais para declarar os campos; idem para o `global` |

Como cada escopo é destruído ao fechar, a tabela contém em cada momento
**exatamente os nomes visíveis naquele ponto do programa**: os nomes locais de
uma função somem quando ela termina, e outra função pode reutilizá-los.

Com `./analisador -t arquivo`, cada escopo é impresso no momento em que fecha:

```
=== Escopo 'fatorial' (nível 1) ===
  Nome           Categoria   Linha  Usos  JVM
  n              parâmetro   3      3     slot local 0
  resultado      variável    4      2     slot local 2
...
=== Escopo 'global' (nível 0) ===
  Nome           Categoria   Linha  Usos  JVM
  math           módulo      1      0
  fatorial       função      3      0     método fatorial, 1 parâmetro(s)
  x              variável    16     9     campo estático
  ...
```

### 2.5 Papel na geração de código: onde cada valor mora

No momento da inserção, a tabela decide o **armazenamento** de cada variável
na JVM, e o gerador só consulta essa decisão:

| Declarado em | Armazenamento | Instruções geradas |
|---|---|---|
| escopo global | campo estático da classe (`.field public static x D`) | `getstatic` / `putstatic` |
| função | slot local do método | `dload n` / `dstore n` |

- Cada escopo tem um contador `prox_slot`, e cada variável ou parâmetro
  consome **2 slots**, porque um `double` ocupa dois na JVM.
- Os parâmetros são inseridos primeiro e na ordem, então ficam nos slots 0, 2,
  4…, exatamente onde a JVM entrega os argumentos de um método estático.
- No escopo global (método `main`), o slot 0 é o `String[] args`, então o
  contador começa em 1. Ali só os temporários dos laços `for` usam slots.
- Ao fechar uma função, `prox_slot` é o `.limit locals` do método.

Sem a tabela, o gerador não saberia se `x` numa expressão é `getstatic` ou
`dload 4`. Como a busca percorre os escopos do mais interno para fora, uma
variável local que sombreia uma global gera `dload`, e a global continua
acessível por `getstatic` nas outras funções.

---

## 3. Decisões da linguagem para poder executar

A linguagem de `gramatica-base` só **descreve** programas: não tem como mostrar
um resultado e não tem como chamar uma função. Para que a execução na JVM
fosse útil, foram tomadas duas decisões.

### 3.1 Um comando formado só por uma expressão imprime o seu valor

A gramática já tinha `comando : expressao`, mas uma expressão solta não tinha
efeito nenhum. A regra adotada foi: **o valor é impresso**, como no REPL
(modo interativo) do Python, em que digitar `x + y` mostra o resultado.

Por que essa opção:

- **Não muda a gramática.** A regra já existia; só ganhou significado. Um
  comando `print(...)` exigiria strings ou chamadas a funções embutidas, que
  a linguagem não tem.
- **Dá um significado útil a uma construção que seria inútil.** Sem isso,
  `x + y` como comando seria código morto (a última linha do arquivo `teste`
  é exatamente isso).
- **É familiar** para quem conhece Python e permite imprimir valores em
  qualquer ponto do programa, inclusive dentro de laços e funções. A
  alternativa de imprimir todas as globais no fim só mostraria o estado final.

Na implementação, a ação de `comando : expressao` emite
`invokestatic <classe>/imprime(D)V`, um método auxiliar incluído em toda
classe gerada, que mostra `11` em vez de `11.0` quando o valor é inteiro.

### 3.2 Chamada de função adicionada à gramática

`gramatica-base` tem `def`, parâmetros e `return`, mas não tem chamada:
`f(x)` não era uma expressão válida. Sem ela, **nenhuma função jamais
executaria**: o compilador geraria os métodos, mas eles seriam código morto, e
`return` e parâmetros não teriam efeito observável. Foi acrescentada a regra:

```
fator            : identificador '(' argumentos ')'
argumentos       : ε | lista_argumentos
lista_argumentos : expressao | expressao ',' lista_argumentos
```

Por que essa forma:

- **É a sintaxe do Python** e entra em `fator`, então uma chamada pode
  aparecer em qualquer expressão (`n * fatorial(n - 1)`) e também sozinha
  como comando (o que imprime o resultado, por 3.1).
- **Fecha a parte semântica que faltava.** Com chamadas, a tabela de símbolos
  passa a conferir que o nome é uma função e que o número de argumentos é
  igual a `num_params`. A recursão funciona porque a função é inserida na
  tabela antes do seu corpo.
- **Mapeia direto para a JVM.** Cada função é um método estático
  `f(DD...D)D`, e a chamada é empilhar os argumentos e `invokestatic`.

O custo é **2 conflitos shift/reduce novos** (`%expect` passou de 3 para 5).
Como a gramática não tem separador de comandos, depois de um nome um `(` pode
ser o início dos argumentos ou de um novo comando entre parênteses. O Bison
faz shift (vale a chamada), que é o comportamento esperado em Python. O efeito
colateral é que um comando não pode começar com `(` logo depois de outro que
termina com um nome; isso está documentado como limitação.

---

## 4. Estratégias adotadas



### 4.1 Indentação transformada em tokens

A linguagem marca blocos com indentação, e uma gramática livre de contexto não
consegue "contar espaços". A solução, a mesma do tokenizador do Python, foi
tratar a indentação **inteiramente no léxico** e entregar ao parser tokens
explícitos de abertura e fechamento de bloco:

- Uma **pilha de larguras** (`pilha_indent`) guarda a indentação de cada bloco
  aberto, começando em 0.
- No início de cada linha não vazia, a largura é comparada com o topo da pilha:
  - maior → empilha e emite `INIDEBL`;
  - igual → não emite nada;
  - menor → desempilha até encontrar a largura e emite um `FIMDEBL` por nível
    removido; se a largura não estiver na pilha, é **indentação inconsistente**.
- Linhas em branco são ignoradas e não abrem nem fecham blocos.
- No fim do arquivo, todos os blocos ainda abertos são fechados.
- TAB vale até a próxima coluna múltipla de 4 (`TAM_TAB`).

Com isso, para o parser, `INIDEBL ... FIMDEBL` fazem o mesmo papel que `{ ... }`
em C, e a gramática continua livre de contexto.

### 4.2 Estado léxico exclusivo para o início de linha

O Flex usa um *start condition* exclusivo, `INDENT`, ativado depois de cada `\n`
e no início do arquivo. Nesse estado, só as regras de indentação valem, então
os espaços do começo da linha são medidos e não simplesmente descartados como
os espaços do meio da linha.

Para medir os espaços sem perder o primeiro caractere do comando, a regra casa
"espaços + 1 caractere visível" e usa `yyless` para **devolver esse caractere à
entrada**. É um lookahead de um caractere feito à mão.

### 4.3 Fila de `FIMDEBL` pendentes

Um único recuo pode fechar vários blocos, mas `yylex()` só retorna um token por
chamada. A estratégia foi contar os fechamentos em `fimdebl_pendentes`, retornar
um e, no **início de cada chamada seguinte** de `yylex()`, entregar os
restantes antes de ler qualquer caractere novo.

### 4.4 Precedência de operadores pela própria gramática

Em vez de `%left` e `%right`, a precedência e a associatividade vêm da
**estratificação** da gramática:

```
expressao → termo  (+ -)      menor precedência
termo     → fator  (* /)      maior precedência
fator     → número | nome | ( expressao )
```

A recursão à esquerda (`expressao '+' termo`) torna os operadores associativos
à esquerda. A gramática segue fiel à BNF original e não tem ambiguidade nas
expressões.

### 4.5 Tokens de um caractere pelo próprio código ASCII

Os tokens `= + - * / ( ) : ,` são retornados como `yytext[0]` e usados no Bison
como literais (`'+'`, `':'`...). Isso evita declarar um `%token` para cada um.
Não há colisão porque os tokens nomeados do Bison começam em 258.

### 4.6 Palavras reservadas por prioridade de regra

As palavras reservadas não ficam numa tabela consultada depois. Elas são
regras próprias, escritas **antes** da regra de `NOME`. O critério de desempate
do Flex (casamento mais longo e, em caso de empate, a primeira regra) faz `if`
ser palavra reservada e `ifx` ser identificador.

### 4.7 Ambiguidades tratadas explicitamente

Como não há separador de comandos, a gramática tem 5 conflitos shift/reduce
conhecidos, analisados e documentados com `%expect 5`, todos resolvidos por
**shift**:

- 3 do `return`: seguido de algo que inicia uma expressão (`NOME`, `NUMERO`
  ou `(`), a expressão pertence ao `return`;
- 2 da chamada de função: um nome seguido de `(` é uma chamada (veja 3.2).

### 4.8 Análise semântica dirigida pela sintaxe

Em vez de construir uma árvore sintática e percorrê-la depois, as verificações
semânticas ficam nas **ações das regras** do Bison e acontecem enquanto o
programa é reconhecido, numa passada só:

- Os **atributos** são todos **sintetizados** (sobem dos filhos para o pai), o
  que combina com o parser ascendente: `NOME` leva o lexema, `NUMERO` o valor,
  e as expressões levam um `InfoExpr` (se o valor é constante e qual é).
- O que seria um atributo herdado, o **escopo atual**, fica no topo da pilha da
  tabela de símbolos, uma variável global.
- Quando algo precisa acontecer **antes** do resto da regra (abrir o escopo de
  uma função, declarar a variável do `for` antes do corpo), usa-se uma **ação
  no meio da regra**.
- O não-terminal `identificador` só repassa o nome. Quem decide se é uma
  declaração ou um uso é a regra que o contém (`atribuicao`, `fator`,
  `parametro`...).
- Foi criado o não-terminal auxiliar `parametro : identificador`, para que cada
  parâmetro seja declarado ao ser reduzido. A linguagem aceita é a mesma.

Verificações feitas:

| Verificação | Tipo |
|---|---|
| nome usado sem ter sido declarado antes | erro |
| função ou módulo usado como valor numérico | erro |
| chamada de algo que não é função, ou de função não declarada | erro |
| chamada com número de argumentos diferente do de parâmetros | erro |
| uso de variável local da função externa (closure) | erro |
| atribuição a uma função ou a um módulo | erro |
| função redeclarada no mesmo escopo | erro |
| parâmetro repetido | erro |
| `return` fora de uma função | erro |
| `import` com nome já usado por variável/função | erro |
| divisão por constante zero (inclusive `x / (3 - 3)`) | erro |
| módulo importado duas vezes | aviso |
| variável ou parâmetro que nunca é lido | aviso |

### 4.9 Dobramento de constantes

O atributo `InfoExpr` permite calcular em tempo de compilação o valor de
subexpressões só com números. Isso é usado para detectar divisão por zero
mesmo quando o divisor é uma expressão (`x / (3 - 3)`). Os valores são
`double`, para que `x / (1 / 2)` não seja acusado por engano.

### 4.10 Linha exata de cada símbolo (`%locations`)

O parser costuma já ter lido o token seguinte, possivelmente de outra linha,
quando reduz uma regra. Por isso o `yylineno` não serve para os erros
semânticos. A macro `YY_USER_ACTION` do Flex grava a linha de cada token em
`yylloc`, e o Bison (com `%locations`) a propaga para os símbolos, disponível
nas ações como `@n.first_line`.

### 4.11 Tratamento de erros

- **Léxico:** a regra coringa `.` captura qualquer caractere fora da linguagem,
  informa a linha e encerra.
- **Indentação:** `trata_indentacao` detecta níveis inconsistentes ou
  aninhamento acima de 100 níveis.
- **Sintático:** `%define parse.error verbose` faz o Bison dizer qual token
  encontrou e quais esperava. Não há recuperação (token `error`), então a
  análise para no primeiro erro.
- **Semântico:** os erros **não** param a análise. Cada um é contado e
  impresso, e o programa é rejeitado no fim se houver algum. Um nome não
  declarado é inserido na tabela após o primeiro erro, para não gerar o mesmo
  erro a cada uso.
- O número da linha vem de `%option yylineno` (léxico/sintático) e de
  `yylloc`/`@n` (semântico).

---

## 5. Algoritmos

### 5.1 Analisador léxico: autômato finito determinístico (Flex)

O Flex transforma as expressões regulares das regras num **AFD (autômato finito
determinístico)** que roda em tempo linear sobre a entrada:

1. **Expressões regulares → AFN:** cada padrão (`"if"`, `[a-zA-Z_][a-zA-Z0-9_]*`,
   `[0-9]+`, ...) vira um autômato finito não determinístico com transições ε
   (construção de Thompson). Os AFNs de todas as regras são unidos por um
   estado inicial comum, e cada estado final lembra **qual regra** reconheceu.
2. **AFN → AFD:** a **construção de subconjuntos** (*subset construction*) gera um
   AFD equivalente. Quando um estado do AFD corresponde a estados finais de
   várias regras, fica valendo a regra escrita primeiro. Cada *start condition*
   (`INITIAL`, `INDENT`) tem o seu próprio estado inicial no AFD.
3. **Compressão de tabelas:** as transições viram tabelas compactadas, com
   classes de equivalência de caracteres, dentro do `lex.yy.c`.

Na execução, `yylex()` aplica o **casamento mais longo** (*maximal munch*):

- percorre o AFD caractere por caractere, guardando a **última posição em que
  esteve num estado de aceitação**;
- quando não há mais transição possível, volta a essa posição, executa a ação
  da regra correspondente e recomeça a partir dali.

Custo: **O(n)** no tamanho da entrada, em geral com pouco ou nenhum retrocesso.

### 5.2 Indentação: algoritmo de pilha

O controle de blocos é um algoritmo de pilha executado uma vez por linha:

```
para cada linha não vazia, com largura w:
    se w > topo:  empilha w;          emite INIDEBL
    senão:
        enquanto w < topo: desempilha; conta FIMDEBL
        se w ≠ topo: erro "indentação inconsistente"
no fim do arquivo: emite um FIMDEBL para cada nível ainda empilhado
```

Cada nível é empilhado e desempilhado uma única vez, então o custo total é
linear.

### 5.3 Analisador sintático: LALR(1) ascendente (Bison)

O Bison gera um parser **LR ascendente (bottom-up)** do tipo **LALR(1)**, que é o
padrão dele:

**Construção, em tempo de compilação:**

1. Calcula a coleção canônica de **itens LR(0)**, isto é, as produções com um
   marcador de posição (por exemplo `if → IF condicao • ':' bloco`), agrupados em
   estados.
2. Calcula os **conjuntos de lookahead** de cada item (LALR: estados LR(1) com o
   mesmo núcleo são fundidos, o que gera bem menos estados que o LR(1)
   canônico). O Bison usa o método de DeRemer–Pennello, baseado em relações
   entre transições, que é parente dos conjuntos FIRST/FOLLOW.
3. Monta as tabelas **ACTION** (estado × terminal → shift / reduce / accept /
   erro) e **GOTO** (estado × não-terminal → estado).
4. Resolve conflitos: um conflito shift/reduce é resolvido por **shift** (é o caso
   dos 5 conflitos previstos com `%expect 5`, veja 4.7).

**Execução (`yyparse`): autômato de pilha guiado pelas tabelas**

```
pilha ← [estado 0]
a ← yylex()
repita:
    s ← topo da pilha
    caso ACTION[s, a]:
        shift t:        empilha t; a ← yylex()
        reduce A → β:   executa a ação da regra: verificação semântica e
                        emissão de código (pode usar $1..$n, @1..@n);
                        desempilha |β| estados;
                        empilha GOTO[topo, A] com o valor $$
        accept:         retorna 0          → main verifica erros semânticos
        erro:           yyerror(...); retorna 1
```

- **Shift** consome um token. **Reduce** reconhece que o topo da pilha forma o
  lado direito de uma produção e o troca pelo não-terminal. Os reduces formam
  uma **derivação mais à direita ao contrário**.
- Cada decisão olha só o estado atual e **um token de lookahead**.
- Custo: **O(n)** no número de tokens.

O parser LR foi uma boa escolha aqui porque aceita a **recursão à esquerda** das
expressões (`expressao '+' termo`) sem nenhuma transformação. Um parser
descendente LL(1), do tipo calculado no `first follow/firstfollow.py`, exigiria
eliminar a recursão à esquerda e fatorar a gramática.

### 5.4 Análise semântica: tabela de símbolos com escopos

```
declaração de n (atribuição, for, def, parâmetro, import):
    s ← busca no escopo atual (hash)
    se s não existe: insere n no escopo atual
    senão: verifica conflito de categoria → erro/aviso

uso de n numa expressão:
    para e do escopo atual até o global:
        s ← busca n na hash de e
        se achou: s.usos++; verifica categoria; para
    se não achou: erro "não declarado"

def f:   insere f; empilha escopo f
fim f:   para cada símbolo de f com usos = 0: aviso; desempilha e libera
```

- Busca e inserção num escopo: **O(1)** em média (hash).
- Uso de um nome: **O(p)**, sendo p a profundidade de funções aninhadas
  (na prática, 1 a 3 escopos).
- Cada símbolo é inserido, verificado e liberado uma única vez, então o custo
  total é **linear** no tamanho do programa.

### 5.5 Geração de código: tradução dirigida pela sintaxe para máquina de pilha

A JVM é uma máquina de pilha, e o parser ascendente reduz em **pós-ordem**
(operandos antes do operador). Por isso basta cada ação emitir a sua
instrução:

```
numero              → empilha a constante (ldc2_w N; l2d)
fator: nome         → empilha a variável  (getstatic / dload, conforme a tabela)
e1 op e2            → dadd / dsub / dmul / ddiv   (e1 e e2 já estão na pilha)
nome = e            → putstatic / dstore
f(e1, ..., en)      → invokestatic classe/f(D...D)D
comando: e          → invokestatic classe/imprime(D)V
condicao: e1 op e2  → dcmpl/dcmpg; if<oposto> Lfalso   (devolve Lfalso)
```

- **Rótulos** vêm de um contador. O rótulo do fim do `if` e o de início do
  `while` são emitidos em **ações no meio da regra** (ou na regra auxiliar
  `inicio_if`), para cair na posição certa do código.
- **`for i in n`** vira `range(n)`, com limite e contador em slots
  temporários ocultos (alterar `i` no corpo não muda a iteração).
- **Buffers.** Cada método é montado num buffer, numa pilha paralela à de
  escopos. `.limit stack` é a altura máxima da pilha, somando o efeito de cada
  instrução emitida. `.limit locals` vem da tabela de símbolos. O arquivo `.j`
  só é escrito no fim, se não houver erros.
- **Robustez na JVM.** Cada método começa zerando as suas locais, porque o
  verificador de bytecode rejeita ler um slot que pode não ter sido escrito.
  Todo método termina com um `return 0` implícito. Inteiros são carregados
  como `long` + `l2d`, porque o Jasmin 2.4 lê literais `double` com precisão
  de `float`.
- Custo: **O(1)** por redução, ou seja, **O(n)** no total.

---

## 6. Quadro-resumo

| Componente | Ferramenta | Algoritmo / técnica | Complexidade |
|---|---|---|---|
| Reconhecimento de tokens | Flex | Regex → AFN (Thompson) → AFD (subconjuntos), casamento mais longo, prioridade por ordem das regras | O(n) caracteres |
| Medição de indentação | Flex (*start condition* `INDENT`) | Estado exclusivo + `yyless` (lookahead de 1 caractere) | O(1) por linha |
| Blocos | C no Flex | Pilha de larguras + contador de `FIMDEBL` pendentes | O(n) total |
| Análise sintática | Bison | LALR(1), shift-reduce com tabelas ACTION/GOTO | O(n) tokens |
| Precedência | Gramática | Estratificação `expressao`/`termo`/`fator` + recursão à esquerda | — |
| Ambiguidades (`return`, chamada) | Bison | 5 conflitos shift/reduce resolvidos por shift (`%expect 5`) | — |
| Análise semântica | Ações do Bison + `semantico.c` | Tradução dirigida pela sintaxe numa passada, atributos sintetizados, ações no meio da regra | O(n) |
| Tabela de símbolos | `tabela.c` | Pilha de escopos (encadeada por `pai`), cada um com hash djb2 + encadeamento | O(1) médio por operação |
| Divisão por zero | `semantico.c` | Dobramento de constantes no atributo `InfoExpr` | O(1) por operação |
| Geração de código | Ações do Bison + `codigo.c` | Emissão em pós-ordem para máquina de pilha, rótulos por ações no meio da regra, buffers por método | O(n) |
| Armazenamento | `tabela.c` | Globais → campos estáticos; locais/parâmetros → slots (2 por `double`) | O(1) por símbolo |
| Montagem e execução | Jasmin + JVM | `.j` → `.class` (versão 45.3) → `java` | — |
| Erros | Flex + Bison + semântico | Regra coringa `.`, `parse.error verbose`, `yylineno`/`yylloc`; léxico/sintático param no 1º erro, semânticos são todos listados | — |
