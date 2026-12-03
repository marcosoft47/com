#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "semantico.h"
#include "tabela.h"

int erros_semanticos = 0;
int avisos_semanticos = 0;
int mostrar_tabela = 0;

/* ---------- Mensagens ---------- */

static void erro(int linha, const char *fmt, ...) {
    va_list args;
    fflush(stdout);  /* mantém a ordem em relação à tabela impressa com -t */
    va_start(args, fmt);
    fprintf(stderr, "Erro semântico na linha %d: ", linha);
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);
    erros_semanticos++;
}

static void aviso(int linha, const char *fmt, ...) {
    va_list args;
    fflush(stdout);  /* mantém a ordem em relação à tabela impressa com -t */
    va_start(args, fmt);
    fprintf(stderr, "Aviso na linha %d: ", linha);
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);
    avisos_semanticos++;
}

/* ---------- Escopos ---------- */

/* Avisa sobre variáveis e parâmetros que nunca foram lidos no escopo */
static void verifica_nao_usados(const Escopo *e) {
    for (const Simbolo *s = e->primeiro; s; s = s->prox_ordem) {
        if (s->usos > 0)
            continue;
        if (s->categoria == CAT_VARIAVEL)
            aviso(s->linha, "variável '%s' recebe valor mas nunca é usada", s->nome);
        else if (s->categoria == CAT_PARAMETRO)
            aviso(s->linha, "parâmetro '%s' da função '%s' nunca é usado", s->nome, e->nome);
    }
}

/* Verifica, imprime (se -t) e descarta o escopo atual */
static void fecha_escopo(void) {
    Escopo *e = ts_escopo_atual();
    if (mostrar_tabela)
        ts_imprime_escopo(e);
    verifica_nao_usados(e);
    ts_fecha_escopo();
}

void sem_inicia(void) {
    ts_abre_escopo("global", "main", NULL);
}

void sem_finaliza(void) {
    fecha_escopo();
}

/* ---------- Declarações ---------- */

/*
    x = expr
    Se x ainda não existe no escopo atual, é declarado nele (mesmo que exista
    um x global: dentro de uma função, a atribuição cria uma variável local,
    como em Python). Se já existe como variável ou parâmetro, é só uma
    reatribuição. Funções e módulos não podem receber valor.
*/
void sem_atribuicao(const char *nome, int linha) {
    Simbolo *s = ts_busca_local(nome);
    if (!s) {
        ts_insere(nome, CAT_VARIAVEL, linha);
        return;
    }
    if (s->categoria == CAT_FUNCAO || s->categoria == CAT_MODULO)
        erro(linha, "'%s' é %s (declarado na linha %d) e não pode receber atribuição",
             nome, ts_nome_categoria(s->categoria), s->linha);
}

/* for i in expr: — a variável de controle é tratada como uma atribuição */
void sem_variavel_for(const char *nome, int linha) {
    sem_atribuicao(nome, linha);
}

void sem_import(const char *nome, int linha) {
    Simbolo *s = ts_busca_local(nome);
    if (!s) {
        ts_insere(nome, CAT_MODULO, linha);
        return;
    }
    if (s->categoria == CAT_MODULO)
        aviso(linha, "módulo '%s' já foi importado na linha %d", nome, s->linha);
    else
        erro(linha, "import '%s' conflita com %s declarado na linha %d",
             nome, ts_nome_categoria(s->categoria), s->linha);
}

void sem_return(int linha) {
    /* Blocos não criam escopo, então só há escopo acima do global dentro de def */
    if (ts_escopo_atual()->nivel == 0)
        erro(linha, "'return' fora de uma função");
}

/* ---------- Funções ---------- */

/*
    Chamada (por ação no meio da regra) logo após "def nome": declara a função
    no escopo atual e abre o escopo dela, onde ficarão parâmetros e locais.
    A função é declarada antes do corpo, então o nome já é visível dentro dele.
*/
void sem_inicia_funcao(const char *nome, int linha) {
    Simbolo *f = NULL;
    Escopo *e = ts_escopo_atual();

    /* Nome do método na JVM: funções aninhadas viram métodos estáticos comuns,
       com o nome da função externa como prefixo (externa$interna) */
    char *nome_jvm;
    if (e->nivel == 0) {
        nome_jvm = ts_copia(nome);
    } else {
        nome_jvm = malloc(strlen(e->nome_jvm) + strlen(nome) + 2);
        sprintf(nome_jvm, "%s$%s", e->nome_jvm, nome);
    }

    Simbolo *s = ts_busca_local(nome);
    if (s) {
        erro(linha, "redeclaração de '%s' como função (já declarado como %s na linha %d)",
             nome, ts_nome_categoria(s->categoria), s->linha);
    } else {
        f = ts_insere(nome, CAT_FUNCAO, linha);
        f->nome_jvm = ts_copia(nome_jvm);
    }

    /* Abre o escopo mesmo com erro, para continuar analisando o corpo */
    ts_abre_escopo(nome, nome_jvm, f);
    free(nome_jvm);
}

void sem_parametro(const char *nome, int linha) {
    Escopo *e = ts_escopo_atual();
    Simbolo *s = ts_busca_local(nome);
    if (s) {
        erro(linha, "parâmetro '%s' repetido na função '%s'", nome, e->nome);
        return;
    }
    ts_insere(nome, CAT_PARAMETRO, linha);
    if (e->funcao)
        e->funcao->num_params++;
}

void sem_fim_funcao(void) {
    fecha_escopo();
}

/* ---------- Expressões ---------- */

/* Uso de um nome como valor numa expressão */
InfoExpr sem_uso_nome(const char *nome, int linha) {
    InfoExpr r = { 0, 0.0 };
    Escopo *onde;
    Simbolo *s = ts_busca_escopo(nome, &onde);

    if (!s) {
        erro(linha, "'%s' não foi declarado", nome);
        /* Declara para não repetir o mesmo erro a cada uso */
        s = ts_insere(nome, CAT_VARIAVEL, linha);
        s->usos++;
        return r;
    }

    s->usos++;
    if (s->categoria == CAT_FUNCAO || s->categoria == CAT_MODULO)
        erro(linha, "'%s' é %s (declarado na linha %d) e não pode ser usado como valor numérico",
             nome, ts_nome_categoria(s->categoria), s->linha);
    else if (onde != ts_escopo_atual() && onde->nivel > 0)
        /* Closure: na JVM cada função é um método estático separado, que não
           enxerga as variáveis locais de outro método */
        erro(linha, "'%s' é local da função '%s'; usar variáveis da função externa "
             "(closure) não é suportado", nome, onde->nome);
    return r;
}

/* Chamada f(a1, ..., an) */
void sem_chamada(const char *nome, int num_args, int linha) {
    Simbolo *s = ts_busca(nome);
    if (!s) {
        erro(linha, "função '%s' não foi declarada", nome);
        return;
    }
    s->usos++;
    if (s->categoria != CAT_FUNCAO) {
        erro(linha, "'%s' é %s (declarado na linha %d) e não pode ser chamado",
             nome, ts_nome_categoria(s->categoria), s->linha);
        return;
    }
    if (num_args != s->num_params)
        erro(linha, "função '%s' espera %d argumento(s), mas recebeu %d",
             nome, s->num_params, num_args);
}

InfoExpr sem_numero(double valor) {
    InfoExpr r = { 1, valor };
    return r;
}

/* Operação aritmética: dobra constantes e detecta divisão por zero */
InfoExpr sem_binaria(InfoExpr esq, char op, InfoExpr dir, int linha) {
    InfoExpr r = { 0, 0.0 };

    if (op == '/' && dir.constante && dir.valor == 0.0) {
        erro(linha, "divisão por zero");
        return r;
    }
    if (esq.constante && dir.constante) {
        r.constante = 1;
        switch (op) {
            case '+': r.valor = esq.valor + dir.valor; break;
            case '-': r.valor = esq.valor - dir.valor; break;
            case '*': r.valor = esq.valor * dir.valor; break;
            case '/': r.valor = esq.valor / dir.valor; break;
        }
    }
    return r;
}
