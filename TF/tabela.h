#ifndef TABELA_H
#define TABELA_H

/*
    Tabela de símbolos

    Organizada como uma PILHA DE ESCOPOS. Cada escopo é uma tabela hash
    (com encadeamento) que guarda os símbolos declarados nele:

        escopo atual ──pai──► escopo da função externa ──pai──► global ──► NULL

    - O escopo global é aberto antes da análise e fechado no fim do programa.
    - Cada "def" abre um escopo novo (parâmetros + variáveis locais), que é
      fechado e descartado quando a função termina.
    - Blocos de if/while/for NÃO criam escopo, como em Python.

    A busca de um nome percorre a cadeia do escopo atual até o global
    (local → funções externas → global), devolvendo a declaração mais interna.
*/

#define TAM_HASH 31

typedef enum {
    CAT_VARIAVEL,
    CAT_PARAMETRO,
    CAT_FUNCAO,
    CAT_MODULO
} Categoria;

typedef struct Simbolo {
    char *nome;
    Categoria categoria;
    int linha;                  /* linha da declaração */
    int usos;                   /* quantas vezes o valor foi lido */
    int num_params;             /* só para funções */
    struct Simbolo *prox_hash;  /* próximo no mesmo balde da hash */
    struct Simbolo *prox_ordem; /* próximo na ordem de declaração */
} Simbolo;

typedef struct Escopo {
    char *nome;                 /* "global" ou nome da função */
    int nivel;                  /* 0 = global, 1 = função, 2 = função aninhada... */
    Simbolo *funcao;            /* símbolo da função dona do escopo (NULL no global) */
    Simbolo *baldes[TAM_HASH];
    Simbolo *primeiro, *ultimo; /* lista na ordem de declaração (para impressão) */
    struct Escopo *pai;         /* escopo que envolve este */
} Escopo;

void     ts_abre_escopo(const char *nome, Simbolo *funcao);
void     ts_fecha_escopo(void);
Escopo  *ts_escopo_atual(void);

Simbolo *ts_insere(const char *nome, Categoria categoria, int linha);
Simbolo *ts_busca_local(const char *nome);
Simbolo *ts_busca(const char *nome);

const char *ts_nome_categoria(Categoria categoria);
void     ts_imprime_escopo(const Escopo *escopo);

#endif
