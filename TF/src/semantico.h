#ifndef SEMANTICO_H
#define SEMANTICO_H

/*
    Analisador semântico

    As funções abaixo são chamadas pelas ações semânticas de gramatica.y,
    durante a análise sintática (tradução dirigida pela sintaxe, em uma
    única passada). Elas consultam e atualizam a tabela de símbolos
    (tabela.h) e reportam erros e avisos semânticos.

    Erros semânticos NÃO interrompem a análise: todos são reportados e,
    no fim, o programa é rejeitado se houver pelo menos um.
*/

/* Atributo sintetizado das expressões (usado para dobrar constantes e
   detectar divisão por zero) */
typedef struct {
    int constante;  /* 1 se o valor é conhecido em tempo de compilação */
    double valor;   /* válido só se constante == 1 */
} InfoExpr;

extern int erros_semanticos;
extern int avisos_semanticos;
extern int mostrar_tabela;    /* opção -t: imprime cada escopo ao fechá-lo */

void sem_inicia(void);
void sem_finaliza(void);

void sem_atribuicao(const char *nome, int linha);
void sem_variavel_for(const char *nome, int linha);
void sem_import(const char *nome, int linha);
void sem_return(int linha);

void sem_inicia_funcao(const char *nome, int linha);
void sem_parametro(const char *nome, int linha);
void sem_fim_funcao(void);

InfoExpr sem_uso_nome(const char *nome, int linha);
void     sem_chamada(const char *nome, int num_args, int linha);
InfoExpr sem_numero(double valor);
InfoExpr sem_binaria(InfoExpr esq, char op, InfoExpr dir, int linha);

#endif
