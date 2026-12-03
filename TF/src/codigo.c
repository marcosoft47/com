#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "codigo.h"
#include "tabela.h"
#include "gramatica.tab.h"   /* códigos dos operadores relacionais (IGUAL, MENOR...) */

/* ---------- Buffer de texto que cresce sob demanda ---------- */

typedef struct {
    char *texto;
    size_t tam, cap;
} Buffer;

static void buf_printf(Buffer *b, const char *fmt, ...) {
    va_list args;
    for (;;) {
        size_t livre = b->cap - b->tam;
        va_start(args, fmt);
        int n = vsnprintf(b->texto ? b->texto + b->tam : NULL, livre, fmt, args);
        va_end(args);
        if (n < 0)
            return;                         /* erro de formatação: ignora */
        if ((size_t)n < livre) {
            b->tam += n;
            return;
        }
        b->cap = b->cap * 2 + (size_t)n + 256;  /* espaço de sobra para o próximo */
        b->texto = realloc(b->texto, b->cap);
        if (!b->texto) {
            fprintf(stderr, "Erro: memória insuficiente\n");
            exit(1);
        }
    }
}

static void buf_libera(Buffer *b) {
    free(b->texto);
    b->texto = NULL;
    b->tam = b->cap = 0;
}

/* ---------- Estado do gerador ---------- */

/* Um método em construção. Funções aninhadas formam uma pilha, paralela à
   pilha de escopos da tabela de símbolos. */
typedef struct Metodo {
    Buffer corpo;
    int pilha;          /* altura atual da pilha de operandos (em slots) */
    int max_pilha;      /* maior altura atingida → .limit stack */
    struct Metodo *ant;
} Metodo;

static char *classe = NULL;
static Metodo *metodo = NULL;      /* método atual */
static Buffer campos;              /* .field das variáveis globais */
static Buffer metodos;             /* métodos já finalizados */
static int prox_rotulo = 0;

/* Emite uma instrução e atualiza a altura da pilha. "efeito" é quanto a
   instrução muda a pilha, em slots (um double ocupa 2). */
static void emite(int efeito, const char *fmt, ...) {
    char instr[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(instr, sizeof instr, fmt, args);
    va_end(args);

    buf_printf(&metodo->corpo, "\t%s\n", instr);
    metodo->pilha += efeito;
    if (metodo->pilha > metodo->max_pilha)
        metodo->max_pilha = metodo->pilha;
}

/* Gera o descritor "(DD...D)D" de uma função com n parâmetros */
static void descritor(char *dst, int n) {
    char *p = dst;
    *p++ = '(';
    for (int i = 0; i < n && i < 250; i++)
        *p++ = 'D';
    strcpy(p, ")D");
}

/* ---------- Métodos ---------- */

void cod_inicia_metodo(void) {
    Metodo *m = calloc(1, sizeof(Metodo));
    if (!m) {
        fprintf(stderr, "Erro: memória insuficiente\n");
        exit(1);
    }
    m->ant = metodo;
    metodo = m;
}

/* Desempilha o método atual, devolvendo-o (o chamador libera) */
static Metodo *desempilha_metodo(void) {
    Metodo *m = metodo;
    metodo = m->ant;
    return m;
}

void cod_inicia(const char *nome_classe) {
    classe = ts_copia(nome_classe);
    cod_inicia_metodo();   /* main */
}

/*
    Fim de uma função. Deve ser chamada ANTES de o escopo dela ser fechado na
    tabela de símbolos, pois lê dela os parâmetros, as variáveis locais e o
    número de slots usados.
*/
void cod_fim_metodo(void) {
    Escopo *e = ts_escopo_atual();
    Metodo *m = desempilha_metodo();

    /* Garante o retorno no fim (função sem return, ou return dentro de if) */
    Metodo *salvo = metodo;
    metodo = m;
    emite(+2, "dconst_0");
    emite(-2, "dreturn");
    metodo = salvo;

    int num_params = 0;
    for (Simbolo *s = e->primeiro; s; s = s->prox_ordem)
        if (s->categoria == CAT_PARAMETRO)
            num_params++;

    char desc[256];
    descritor(desc, num_params);

    int max_pilha = m->max_pilha < 2 ? 2 : m->max_pilha;  /* prólogo usa 2 */
    buf_printf(&metodos, "\n.method public static %s%s\n", e->nome_jvm, desc);
    buf_printf(&metodos, "\t.limit stack %d\n", max_pilha);
    buf_printf(&metodos, "\t.limit locals %d\n", e->prox_slot);

    /* Prólogo: zera as variáveis locais. O verificador da JVM rejeita ler um
       slot que pode não ter sido escrito (ex.: variável criada só dentro de
       um if), mesmo que o analisador semântico aceite o programa. */
    for (Simbolo *s = e->primeiro; s; s = s->prox_ordem)
        if (s->categoria == CAT_VARIAVEL && s->slot >= 0)
            buf_printf(&metodos, "\tdconst_0\n\tdstore %d\n", s->slot);

    if (m->corpo.texto)
        buf_printf(&metodos, "%s", m->corpo.texto);
    buf_printf(&metodos, ".end method\n");

    buf_libera(&m->corpo);
    free(m);
}

/* Fim do programa: fecha o main e registra as variáveis globais como campos.
   Deve ser chamada antes de o escopo global ser fechado. */
void cod_fim_main(void) {
    Escopo *e = ts_escopo_atual();
    Metodo *m = desempilha_metodo();

    for (Simbolo *s = e->primeiro; s; s = s->prox_ordem)
        if (s->categoria == CAT_VARIAVEL)
            buf_printf(&campos, ".field public static %s D\n", s->nome);

    buf_printf(&metodos, "\n.method public static main([Ljava/lang/String;)V\n");
    buf_printf(&metodos, "\t.limit stack %d\n", m->max_pilha < 1 ? 1 : m->max_pilha);
    buf_printf(&metodos, "\t.limit locals %d\n", e->prox_slot);
    if (m->corpo.texto)
        buf_printf(&metodos, "%s", m->corpo.texto);
    buf_printf(&metodos, "\treturn\n.end method\n");

    buf_libera(&m->corpo);
    free(m);
}

/* Método auxiliar imprime(D)V: mostra 11 em vez de 11.0 quando o valor é
   inteiro (e não muito grande), e o double normal nos outros casos */
static const char *METODO_IMPRIME =
    "\n.method public static imprime(D)V\n"
    "\t.limit stack 6\n"
    "\t.limit locals 2\n"
    "\tdload_0\n"
    "\tdload_0\n"
    "\td2l\n"
    "\tl2d\n"
    "\tdcmpl\n"
    "\tifne Fracionario\n"          /* d != (long) d → tem parte fracionária */
    "\tdload_0\n"
    "\tinvokestatic java/lang/Math/abs(D)D\n"
    "\tldc2_w 1000000000000000\n"     /* 10^15 como long (ver cod_numero) */
    "\tl2d\n"
    "\tdcmpg\n"
    "\tifge Fracionario\n"          /* muito grande: deixa o double mostrar */
    "\tgetstatic java/lang/System/out Ljava/io/PrintStream;\n"
    "\tdload_0\n"
    "\td2l\n"
    "\tinvokevirtual java/io/PrintStream/println(J)V\n"
    "\treturn\n"
    "Fracionario:\n"
    "\tgetstatic java/lang/System/out Ljava/io/PrintStream;\n"
    "\tdload_0\n"
    "\tinvokevirtual java/io/PrintStream/println(D)V\n"
    "\treturn\n"
    ".end method\n";

int cod_escreve(const char *caminho) {
    FILE *f = fopen(caminho, "w");
    if (!f) {
        perror(caminho);
        return 0;
    }
    fprintf(f, "; Gerado pelo analisador a partir do programa-fonte\n");
    fprintf(f, ".class public %s\n", classe);
    fprintf(f, ".super java/lang/Object\n\n");
    if (campos.texto)
        fputs(campos.texto, f);
    fputs(METODO_IMPRIME, f);
    if (metodos.texto)
        fputs(metodos.texto, f);
    fclose(f);
    return 1;
}

/* ---------- Expressões ---------- */

void cod_numero(double valor) {
    if (valor == 0.0)
        emite(+2, "dconst_0");
    else if (valor == 1.0)
        emite(+2, "dconst_1");
    else if (valor == (double)(long long)valor && fabs(valor) < 9.0e18) {
        /* O Jasmin 2.4 lê literais double de ldc2_w com precisão de float
           (1e20 vira 1.0000000200408773E20). Literais long são exatos, então
           inteiros são carregados como long e convertidos. */
        emite(+2, "ldc2_w %lld", (long long)valor);
        emite(0, "l2d");
    } else {
        /* Fora da faixa do long: converte a partir do texto, em execução */
        emite(+1, "ldc \"%.17g\"", valor);
        emite(+1, "invokestatic java/lang/Double/parseDouble(Ljava/lang/String;)D");
    }
}

void cod_carrega(const char *nome) {
    Simbolo *s = ts_busca(nome);
    if (!s || (s->categoria != CAT_VARIAVEL && s->categoria != CAT_PARAMETRO)) {
        emite(+2, "dconst_0");   /* erro semântico já reportado; mantém a pilha */
        return;
    }
    if (s->slot >= 0)
        emite(+2, "dload %d", s->slot);
    else
        emite(+2, "getstatic %s/%s D", classe, s->nome);
}

void cod_binaria(char op) {
    switch (op) {
        case '+': emite(-2, "dadd"); break;
        case '-': emite(-2, "dsub"); break;
        case '*': emite(-2, "dmul"); break;
        case '/': emite(-2, "ddiv"); break;
    }
}

void cod_chamada(const char *nome, int num_args) {
    Simbolo *s = ts_busca(nome);
    if (!s || s->categoria != CAT_FUNCAO || num_args != s->num_params) {
        /* erro semântico já reportado: descarta os argumentos e empilha 0 */
        for (int i = 0; i < num_args; i++)
            emite(-2, "pop2");
        emite(+2, "dconst_0");
        return;
    }
    char desc[256];
    descritor(desc, num_args);
    emite(-2 * num_args + 2, "invokestatic %s/%s%s", classe, s->nome_jvm, desc);
}

/* ---------- Comandos ---------- */

/* Armazena o topo da pilha na variável (sempre do escopo atual: em Python,
   atribuir cria/atualiza uma variável local) */
static void armazena(Simbolo *s) {
    if (!s || (s->categoria != CAT_VARIAVEL && s->categoria != CAT_PARAMETRO))
        emite(-2, "pop2");
    else if (s->slot >= 0)
        emite(-2, "dstore %d", s->slot);
    else
        emite(-2, "putstatic %s/%s D", classe, s->nome);
}

void cod_atribuicao(const char *nome) {
    armazena(ts_busca_local(nome));
}

void cod_imprime(void) {
    emite(-2, "invokestatic %s/imprime(D)V", classe);
}

void cod_return(int tem_valor) {
    if (!tem_valor)
        emite(+2, "dconst_0");
    emite(-2, "dreturn");
}

/* ---------- Controle de fluxo ---------- */

int cod_novo_rotulo(void) {
    return prox_rotulo++;
}

void cod_rotulo(int rotulo) {
    buf_printf(&metodo->corpo, "L%d:\n", rotulo);
}

void cod_goto(int rotulo) {
    emite(0, "goto L%d", rotulo);
}

/*
    a op b, com a e b já na pilha. Compara e salta para um rótulo novo quando
    a condição é FALSA; devolve esse rótulo. dcmpg/dcmpl deixam -1, 0 ou 1;
    a diferença entre eles é o resultado com NaN (1 ou -1), escolhido para
    que a comparação com NaN seja sempre falsa, como em Java e Python.
*/
int cod_condicao(int op) {
    int falso = cod_novo_rotulo();
    const char *cmp, *salto;
    switch (op) {
        case IGUAL:       cmp = "dcmpl"; salto = "ifne"; break;
        case DIFERENTE:   cmp = "dcmpl"; salto = "ifeq"; break;
        case MENOR:       cmp = "dcmpg"; salto = "ifge"; break;
        case MENOR_IGUAL: cmp = "dcmpg"; salto = "ifgt"; break;
        case MAIOR:       cmp = "dcmpl"; salto = "ifle"; break;
        case MAIOR_IGUAL: cmp = "dcmpl"; salto = "iflt"; break;
        default:          cmp = "dcmpl"; salto = "ifne"; break;
    }
    emite(-3, "%s", cmp);              /* 2 doubles → 1 int */
    emite(-1, "%s L%d", salto, falso);
    return falso;
}

/*
    for i in n:  ≡  for i in range(n)

        dstore limite            ; n já está na pilha
        dconst_0
        dstore contador
    Linicio:
        dload contador
        dload limite
        dcmpg
        ifge Lfim                ; contador >= limite → sai
        dload contador
        <armazena em i>
        ... corpo ...            ; (cod_fim_for)
        dload contador
        dconst_1
        dadd
        dstore contador
        goto Linicio
    Lfim:

    O contador é oculto, então alterar i dentro do corpo não muda a iteração.
*/
InfoLaco cod_inicio_for(const char *nome) {
    InfoLaco l;
    l.limite = ts_novo_temporario();
    l.contador = ts_novo_temporario();
    l.inicio = cod_novo_rotulo();
    l.fim = cod_novo_rotulo();

    emite(-2, "dstore %d", l.limite);
    emite(+2, "dconst_0");
    emite(-2, "dstore %d", l.contador);
    cod_rotulo(l.inicio);
    emite(+2, "dload %d", l.contador);
    emite(+2, "dload %d", l.limite);
    emite(-3, "dcmpg");
    emite(-1, "ifge L%d", l.fim);
    emite(+2, "dload %d", l.contador);
    armazena(ts_busca_local(nome));
    return l;
}

void cod_fim_for(InfoLaco l) {
    emite(+2, "dload %d", l.contador);
    emite(+2, "dconst_1");
    emite(-2, "dadd");
    emite(-2, "dstore %d", l.contador);
    cod_goto(l.inicio);
    cod_rotulo(l.fim);
}
