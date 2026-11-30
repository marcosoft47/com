%{
    // bison -d gramatica.y && flex gramatica.l && gcc gramatica.tab.c lex.yy.c tabela.c semantico.c -o analisador -lm

    #include <stdio.h>
    #include <stdlib.h>
    #include <string.h>

    extern int yylex(void);
    extern int yylineno;
    extern FILE *yyin;

    void yyerror(const char *msg);
%}

/* Copiado também para gramatica.tab.h, pois o tipo InfoExpr aparece no %union */
%code requires {
    #include "semantico.h"
}

/* Valores semânticos (yylval / $n) */
%union {
    char *nome;      /* NOME, identificador */
    double num;      /* NUMERO */
    InfoExpr expr;   /* expressões */
}

/* Rastreia a linha de cada símbolo (@n.first_line) para as mensagens */
%locations

/* Mensagens de erro mais detalhadas (tokens esperados) */
%define parse.error verbose

/*
    Conflitos esperados (um para cada token NOME, NUMERO e "("): após "return",
    se o próximo token puder iniciar uma expressão, o Bison não sabe se é
    "return <expressao>" ou "return" seguido de um novo comando. A gramática
    não tem separador de comandos, então isso é uma ambiguidade real. É
    resolvido por shift, ou seja, a expressão é associada ao return.
*/
%expect 3

/* ---------- Terminais ---------- */

%token <nome> NOME
%token <num>  NUMERO
%token IF ELSE WHILE FOR IN DEF RETURN IMPORT
%token IGUAL DIFERENTE MENOR_IGUAL MAIOR_IGUAL MENOR MAIOR
%token INIDEBL FIMDEBL

%type <nome> identificador
%type <expr> expressao termo fator numero

/* Libera o nome se o parser descartar o símbolo ao abortar por erro */
%destructor { free($$); } <nome>

%start programa

%%

programa
    : lista_comandos                { sem_finaliza(); }
    ;

lista_comandos
    : comando
    | comando lista_comandos
    ;

comando
    : atribuicao
    | expressao                     { /* valor descartado */ }
    | if
    | while
    | for
    | funcao
    | return
    | import
    ;

atribuicao
    : identificador '=' expressao   { sem_atribuicao($1, @1.first_line); free($1); }
    ;

expressao
    : termo
    | expressao '+' termo           { $$ = sem_binaria($1, '+', $3, @2.first_line); }
    | expressao '-' termo           { $$ = sem_binaria($1, '-', $3, @2.first_line); }
    ;

termo
    : fator
    | termo '*' fator               { $$ = sem_binaria($1, '*', $3, @2.first_line); }
    | termo '/' fator               { $$ = sem_binaria($1, '/', $3, @2.first_line); }
    ;

fator
    : numero
    | identificador                 { $$ = sem_uso_nome($1, @1.first_line); free($1); }
    | '(' expressao ')'             { $$ = $2; }
    ;

if
    : IF condicao ':' bloco
    | IF condicao ':' bloco ELSE ':' bloco
    ;

while
    : WHILE condicao ':' bloco
    ;

/* A variável de controle é declarada depois da expressão (que não pode
   usá-la) e antes do bloco (que pode) */
for
    : FOR identificador IN expressao
                                    { sem_variavel_for($2, @2.first_line); free($2); }
      ':' bloco
    ;

/* A função é declarada e o seu escopo é aberto antes dos parâmetros e do
   corpo; o escopo é fechado ao fim da regra */
funcao
    : DEF identificador             { sem_inicia_funcao($2, @2.first_line); free($2); }
      '(' parametros ')' ':' bloco  { sem_fim_funcao(); }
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
    : RETURN                        { sem_return(@1.first_line); }
    | RETURN expressao              { sem_return(@1.first_line); }
    ;

/* <import> não é definido na gramática base; assume-se "import NOME" */
import
    : IMPORT identificador          { sem_import($2, @2.first_line); free($2); }
    ;

condicao
    : expressao op_relacional expressao
    ;

op_relacional
    : IGUAL
    | DIFERENTE
    | MENOR
    | MAIOR
    | MENOR_IGUAL
    | MAIOR_IGUAL
    ;

bloco
    : INIDEBL lista_comandos FIMDEBL
    ;

identificador
    : NOME
    ;

numero
    : NUMERO                        { $$ = sem_numero($1); }
    ;

%%

void yyerror(const char *msg) {
    fprintf(stderr, "Erro sintático na linha %d: %s\n", yylineno, msg);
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

    sem_inicia();   /* abre o escopo global */

    if (yyparse() != 0)
        return 1;

    if (erros_semanticos > 0) {
        fprintf(stderr, "%d erro(s) semântico(s) encontrado(s).\n", erros_semanticos);
        return 1;
    }
    printf("Programa correto (léxica, sintática e semanticamente).\n");
    return 0;
}
