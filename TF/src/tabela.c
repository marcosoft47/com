#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tabela.h"

/* Topo da pilha de escopos */
static Escopo *atual = NULL;

static void *aloca(size_t tamanho) {
    void *p = calloc(1, tamanho);
    if (!p) {
        fprintf(stderr, "Erro: memória insuficiente\n");
        exit(1);
    }
    return p;
}

char *ts_copia(const char *s) {
    char *c = aloca(strlen(s) + 1);
    strcpy(c, s);
    return c;
}

/* Função hash djb2 */
static unsigned hash(const char *s) {
    unsigned h = 5381;
    while (*s)
        h = h * 33 + (unsigned char)*s++;
    return h % TAM_HASH;
}

void ts_abre_escopo(const char *nome, const char *nome_jvm, Simbolo *funcao) {
    Escopo *e = aloca(sizeof(Escopo));
    e->nome = ts_copia(nome);
    e->nome_jvm = ts_copia(nome_jvm);
    e->nivel = atual ? atual->nivel + 1 : 0;
    e->prox_slot = e->nivel == 0 ? 1 : 0;   /* no main, o slot 0 é o args */
    e->funcao = funcao;
    e->pai = atual;
    atual = e;
}

/* Desempilha o escopo atual e libera todos os seus símbolos */
void ts_fecha_escopo(void) {
    Escopo *e = atual;
    if (!e)
        return;
    atual = e->pai;

    Simbolo *s = e->primeiro;
    while (s) {
        Simbolo *prox = s->prox_ordem;
        free(s->nome);
        free(s->nome_jvm);
        free(s);
        s = prox;
    }
    free(e->nome);
    free(e->nome_jvm);
    free(e);
}

Escopo *ts_escopo_atual(void) {
    return atual;
}

/* Insere no escopo atual. Quem chama já verificou que o nome não existe nele. */
Simbolo *ts_insere(const char *nome, Categoria categoria, int linha) {
    Simbolo *s = aloca(sizeof(Simbolo));
    s->nome = ts_copia(nome);
    s->categoria = categoria;
    s->linha = linha;

    /* Armazenamento na JVM: locais de função ganham um slot (double = 2);
       variáveis globais viram campos estáticos (slot -1) */
    s->slot = -1;
    if (atual->nivel > 0 && (categoria == CAT_VARIAVEL || categoria == CAT_PARAMETRO))
        s->slot = ts_novo_temporario();

    /* Insere no início do balde */
    unsigned h = hash(nome);
    s->prox_hash = atual->baldes[h];
    atual->baldes[h] = s;

    /* Insere no fim da lista de ordem de declaração */
    if (atual->ultimo)
        atual->ultimo->prox_ordem = s;
    else
        atual->primeiro = s;
    atual->ultimo = s;

    return s;
}

static Simbolo *busca_em(const Escopo *e, const char *nome) {
    for (Simbolo *s = e->baldes[hash(nome)]; s; s = s->prox_hash)
        if (strcmp(s->nome, nome) == 0)
            return s;
    return NULL;
}

/* Busca apenas no escopo atual (usada em declarações) */
Simbolo *ts_busca_local(const char *nome) {
    return busca_em(atual, nome);
}

/* Busca do escopo atual até o global (usada no uso de nomes). Se "onde"
   não for NULL, recebe o escopo em que o nome foi encontrado. */
Simbolo *ts_busca_escopo(const char *nome, Escopo **onde) {
    for (Escopo *e = atual; e; e = e->pai) {
        Simbolo *s = busca_em(e, nome);
        if (s) {
            if (onde)
                *onde = e;
            return s;
        }
    }
    return NULL;
}

Simbolo *ts_busca(const char *nome) {
    return ts_busca_escopo(nome, NULL);
}

/* Reserva 2 slots locais (um double) no escopo atual. Usado pelas variáveis
   locais e pelos temporários ocultos do for (contador e limite). */
int ts_novo_temporario(void) {
    int slot = atual->prox_slot;
    atual->prox_slot += 2;
    return slot;
}

const char *ts_nome_categoria(Categoria categoria) {
    switch (categoria) {
        case CAT_VARIAVEL:  return "variável";
        case CAT_PARAMETRO: return "parâmetro";
        case CAT_FUNCAO:    return "função";
        case CAT_MODULO:    return "módulo";
    }
    return "?";
}

/* Imprime s ocupando "largura" colunas (conta caracteres UTF-8, não bytes) */
static void coluna(const char *s, int largura) {
    int n = 0;
    for (const char *c = s; *c; c++)
        if ((*c & 0xC0) != 0x80)
            n++;
    printf("%s%*s", s, largura > n ? largura - n : 0, "");
}

void ts_imprime_escopo(const Escopo *e) {
    printf("\n=== Escopo '%s' (nível %d) ===\n", e->nome, e->nivel);
    if (!e->primeiro) {
        printf("  (vazio)\n");
        return;
    }
    printf("  Nome           Categoria   Linha  Usos  JVM\n");
    for (const Simbolo *s = e->primeiro; s; s = s->prox_ordem) {
        printf("  ");
        coluna(s->nome, 15);
        coluna(ts_nome_categoria(s->categoria), 12);
        printf("%-7d%-5d", s->linha, s->usos);
        if (s->categoria == CAT_FUNCAO)
            printf(" método %s, %d parâmetro(s)", s->nome_jvm, s->num_params);
        else if (s->slot >= 0)
            printf(" slot local %d", s->slot);
        else if (s->categoria == CAT_VARIAVEL)
            printf(" campo estático");
        printf("\n");
    }
}
