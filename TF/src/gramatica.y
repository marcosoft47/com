%{
    // bison -d gramatica.y && flex gramatica.l && gcc gramatica.tab.c lex.yy.c tabela.c semantico.c codigo.c -o analisador -lm

    #include <stdio.h>
    #include <stdlib.h>
    #include <string.h>

    extern int yylex(void);
    extern int yylineno;
    extern FILE *yyin;

    void yyerror(const char *msg);
%}

/* Copiado também para gramatica.tab.h, pois os tipos InfoExpr e InfoLaco
   aparecem no %union */
%code requires {
    #include "semantico.h"
    #include "codigo.h"
}

/* Valores semânticos (yylval / $n) */
%union {
    char *nome;      /* NOME, identificador */
    double num;      /* NUMERO */
    InfoExpr expr;   /* expressões */
    int inteiro;     /* operador relacional, rótulo, número de argumentos */
    InfoLaco laco;   /* rótulos e temporários de um for */
}

/* Rastreia a linha de cada símbolo (@n.first_line) para as mensagens */
%locations

/* Mensagens de erro mais detalhadas (tokens esperados) */
%define parse.error verbose

/*
    Conflitos esperados, todos causados pela falta de separador de comandos
    e todos resolvidos por shift:

    - 3 do return (um para cada token NOME, NUMERO e "("): após "return", se
      o próximo token puder iniciar uma expressão, o Bison não sabe se é
      "return <expressao>" ou "return" seguido de um novo comando. A
      expressão é associada ao return.
    - 2 da chamada de função (um no início de comando, onde o nome ainda pode
      ser o lado esquerdo de uma atribuição, e um dentro de expressões):
      depois de um nome, um "(" pode ser o início dos argumentos (f(x)) ou de
      um novo comando que começa com parênteses ("x" e depois "(1 + 2)").
      Fica valendo a chamada.
*/
%expect 5

/* ---------- Terminais ---------- */

%token <nome> NOME
%token <num>  NUMERO
%token IF ELSE WHILE FOR IN DEF RETURN IMPORT
%token IGUAL DIFERENTE MENOR_IGUAL MAIOR_IGUAL MENOR MAIOR
%token INIDEBL FIMDEBL

%type <nome> identificador
%type <expr> expressao termo fator numero
%type <inteiro> op_relacional condicao inicio_if argumentos lista_argumentos

/* Libera o nome se o parser descartar o símbolo ao abortar por erro */
%destructor { free($$); } <nome>

%start programa

%%

programa
    : lista_comandos                { cod_fim_main(); sem_finaliza(); }
    ;

lista_comandos
    : comando
    | comando lista_comandos
    ;

comando
    : atribuicao
    | expressao                     { cod_imprime(); /* como no REPL do Python */ }
    | if
    | while
    | for
    | funcao
    | return
    | import
    ;

atribuicao
    : identificador '=' expressao   { sem_atribuicao($1, @1.first_line);
                                      cod_atribuicao($1); free($1); }
    ;

expressao
    : termo
    | expressao '+' termo           { $$ = sem_binaria($1, '+', $3, @2.first_line); cod_binaria('+'); }
    | expressao '-' termo           { $$ = sem_binaria($1, '-', $3, @2.first_line); cod_binaria('-'); }
    ;

termo
    : fator
    | termo '*' fator               { $$ = sem_binaria($1, '*', $3, @2.first_line); cod_binaria('*'); }
    | termo '/' fator               { $$ = sem_binaria($1, '/', $3, @2.first_line); cod_binaria('/'); }
    ;

fator
    : numero
    | identificador                 { $$ = sem_uso_nome($1, @1.first_line);
                                      cod_carrega($1); free($1); }
    | identificador '(' argumentos ')'
                                    { sem_chamada($1, $3, @1.first_line);
                                      cod_chamada($1, $3); free($1);
                                      $$ = (InfoExpr){ 0, 0.0 }; }
    | '(' expressao ')'             { $$ = $2; }
    ;

/* Chamada de função (não existe na BNF original). O valor é o número de
   argumentos; o código de cada um já deixou um double na pilha. */
argumentos
    : %empty                        { $$ = 0; }
    | lista_argumentos
    ;

lista_argumentos
    : expressao                     { $$ = 1; }
    | expressao ',' lista_argumentos { $$ = 1 + $3; }
    ;

/*
    if c: A           →   <c> ; se falso vai a Lf     (ação de condicao)
    else: B               <A>
                          goto Lfim ; Lf:            (ação de inicio_if)
                          <B>
                          Lfim:                      (ação de if)

    Fatorar inicio_if dá um ponto comum às duas formas para emitir o
    "goto Lfim / Lf:". Sem else, o goto salta para a instrução seguinte:
    inofensivo, e evita uma ação no meio de regra que geraria conflito.
*/
if
    : inicio_if                     { cod_rotulo($1); }
    | inicio_if ELSE ':' bloco      { cod_rotulo($1); }
    ;

inicio_if
    : IF condicao ':' bloco         { $$ = cod_novo_rotulo(); cod_goto($$); cod_rotulo($2); }
    ;

/*
    Linicio:  <c> ; se falso vai a Lf
              <bloco>
              goto Linicio
    Lf:
    O rótulo de início precisa ser emitido ANTES do código da condição, por
    isso fica numa ação no meio da regra.
*/
while
    : WHILE                         { $<inteiro>$ = cod_novo_rotulo(); cod_rotulo($<inteiro>$); }
      condicao ':' bloco            { cod_goto($<inteiro>2); cod_rotulo($3); }
    ;

/* for i in n ≡ for i in range(n). A variável de controle é declarada
   depois da expressão (que não pode usá-la) e antes do bloco (que pode);
   na mesma ação é emitido o teste do laço (ver cod_inicio_for) */
for
    : FOR identificador IN expressao
                                    { sem_variavel_for($2, @2.first_line);
                                      $<laco>$ = cod_inicio_for($2); free($2); }
      ':' bloco                     { cod_fim_for($<laco>5); }
    ;

/* A função é declarada e o seu escopo é aberto antes dos parâmetros e do
   corpo; o escopo é fechado ao fim da regra */
funcao
    : DEF identificador             { sem_inicia_funcao($2, @2.first_line);
                                      cod_inicia_metodo(); free($2); }
      '(' parametros ')' ':' bloco  { cod_fim_metodo(); sem_fim_funcao(); }
    ;

parametros
    : %empty
    | parametro
    | parametro ',' parametros
    ;

/* Não-terminal auxiliar (não existe na BNF): permite declarar cada parâmetro
   ao ser reduzido, na ordem em que aparece */
parametro
    : identificador                 { sem_parametro($1, @1.first_line); free($1); }
    ;

return
    : RETURN                        { sem_return(@1.first_line); cod_return(0); }
    | RETURN expressao              { sem_return(@1.first_line); cod_return(1); }
    ;

/* <import> não é definido na gramática base; assume-se "import NOME" */
import
    : IMPORT identificador          { sem_import($2, @2.first_line); free($2); }
    ;

/* O valor é o rótulo para onde o código salta quando a condição é falsa */
condicao
    : expressao op_relacional expressao
                                    { $$ = cod_condicao($2); }
    ;

op_relacional
    : IGUAL                         { $$ = IGUAL; }
    | DIFERENTE                     { $$ = DIFERENTE; }
    | MENOR                         { $$ = MENOR; }
    | MAIOR                         { $$ = MAIOR; }
    | MENOR_IGUAL                   { $$ = MENOR_IGUAL; }
    | MAIOR_IGUAL                   { $$ = MAIOR_IGUAL; }
    ;

bloco
    : INIDEBL lista_comandos FIMDEBL
    ;

identificador
    : NOME
    ;

numero
    : NUMERO                        { $$ = sem_numero($1); cod_numero($1); }
    ;

%%

void yyerror(const char *msg) {
    fprintf(stderr, "Erro sintático na linha %d: %s\n", yylineno, msg);
}

/*
    Nome da classe JVM a partir do caminho do arquivo-fonte:
    "exemplos/teste-semantico.py" → "teste_semantico". Caracteres que não podem
    aparecer num identificador Java viram "_".
*/
static char *nome_classe(const char *caminho) {
    const char *base = strrchr(caminho, '/');
    base = base ? base + 1 : caminho;

    char *nome = malloc(strlen(base) + 2);
    char *p = nome;
    if (*base >= '0' && *base <= '9')
        *p++ = '_';
    for (const char *c = base; *c && *c != '.'; c++) {
        int valido = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                     (*c >= '0' && *c <= '9') || *c == '_';
        *p++ = valido ? *c : '_';
    }
    *p = '\0';
    if (p == nome)
        strcpy(nome, "Programa");
    return nome;
}

/* Caminho do .j: mesma pasta do fonte, com o nome da classe */
static char *caminho_saida(const char *fonte, const char *classe) {
    const char *barra = fonte ? strrchr(fonte, '/') : NULL;
    int tam_dir = barra ? (int)(barra - fonte + 1) : 0;
    char *caminho = malloc(tam_dir + strlen(classe) + 3);
    sprintf(caminho, "%.*s%s.j", tam_dir, fonte, classe);
    return caminho;
}

int main(int argc, char **argv) {
    ++argv, --argc;

    /* -t: imprime a tabela de símbolos de cada escopo ao fechá-lo */
    if (argc > 0 && strcmp(argv[0], "-t") == 0) {
        mostrar_tabela = 1;
        ++argv, --argc;
    }

    if (argc > 0) {
        yyin = fopen(argv[0], "r");
        if (!yyin) {
            perror(argv[0]);
            return 1;
        }
    } else {
        yyin = stdin;
    }

    const char *fonte = argc > 0 ? argv[0] : NULL;
    char *classe = nome_classe(fonte ? fonte : "Programa");

    sem_inicia();       /* abre o escopo global */
    cod_inicia(classe); /* começa o método main */

    if (yyparse() != 0)
        return 1;

    if (erros_semanticos > 0) {
        fprintf(stderr, "%d erro(s) semântico(s) encontrado(s).\n", erros_semanticos);
        return 1;
    }

    /* Só gera o .j para programas sem nenhum erro */
    char *saida = caminho_saida(fonte, classe);
    if (!cod_escreve(saida))
        return 1;
    printf("Programa correto (léxica, sintática e semanticamente).\n");
    printf("Código Jasmin gerado em %s (classe %s).\n", saida, classe);
    free(saida);
    free(classe);
    return 0;
}
