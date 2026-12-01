#ifndef CODIGO_H
#define CODIGO_H

/*
    Gerador de código: assembly Jasmin para a JVM

    Assim como o analisador semântico, é chamado pelas ações de gramatica.y,
    na mesma passada. Como o parser é ascendente, as ações das expressões
    rodam em pós-ordem (operandos antes do operador), que é exatamente a
    ordem de uma máquina de pilha como a JVM: cada ação emite uma instrução.

    Todos os valores são double. Mapeamento:
      programa            → classe pública com o nome do arquivo
      código global       → método main([Ljava/lang/String;)V
      variável global     → campo estático  ".field public static x D"
      def f(a, b)         → método estático "f(DD)D"
      parâmetro / local   → slot local da JVM (definido pela tabela de símbolos)
      expressão sozinha   → calcula e imprime o valor (método auxiliar imprime)

    O código de cada método vai para um buffer na memória, pois .limit stack,
    .limit locals e a lista de campos só são conhecidos no fim. O arquivo .j
    só é escrito no final, e só se não houver erros.
*/

/* Rótulos e temporários de um laço for, guardados entre a ação do meio e a
   ação do fim da regra */
typedef struct {
    int inicio;     /* rótulo do teste do laço */
    int fim;        /* rótulo de saída */
    int contador;   /* slot do contador oculto */
    int limite;     /* slot do limite (valor de expr, calculado uma vez) */
} InfoLaco;

void cod_inicia(const char *classe);
void cod_fim_main(void);
int  cod_escreve(const char *caminho);

void cod_inicia_metodo(void);
void cod_fim_metodo(void);

/* Expressões */
void cod_numero(double valor);
void cod_carrega(const char *nome);
void cod_binaria(char op);
void cod_chamada(const char *nome, int num_args);

/* Comandos */
void cod_atribuicao(const char *nome);
void cod_imprime(void);
void cod_return(int tem_valor);

/* Controle de fluxo */
int  cod_novo_rotulo(void);
void cod_rotulo(int rotulo);
void cod_goto(int rotulo);
int  cod_condicao(int op_relacional);
InfoLaco cod_inicio_for(const char *nome);
void cod_fim_for(InfoLaco laco);

#endif
