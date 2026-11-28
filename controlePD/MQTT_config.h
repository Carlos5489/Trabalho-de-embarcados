#ifndef MQTT_CONFIG_H
#define MQTT_CONFIG_H

#include <Arduino.h>

// Limite da referência de velocidade aceita via MQTT (rad/s)
#define VELOCIDADE_REF_MAX 50.0f

// Limite superior aceito para Kp e Kd via MQTT
#define GANHO_MAX 1000.0f

// Dados enviados pelo controlador PD
struct DadosMotor
{
    float rpm;
    float velocidade_ang;
    float velocidade_ref;
    float erro;
    int pwm;
    bool executar;
    float kp;
    float kd;
};

// Comandos recebidos pelo dashboard web
struct ComandoMotor
{
    float velocidade_ref;
    bool executar;
    float kp;
    float kd;
    bool nova_referencia;
    bool novo_estado;
    bool novo_kp;
    bool novo_kd;
};

// Funcoes de comunicacao
void iniciarComunicacao();

// Retorna 'true' se WiFi e MQTT estao conectados (estado atualizado pela task de comunicacao)
bool comunicacaoConectada();

// Copia os dados mais recentes para publicacao (nao bloqueante).
void publicarDados(const DadosMotor &dados);

// Retorna true se ha comando novo. Os comandos recebidos entre duas leituras
bool receberComando(ComandoMotor &comando);


#endif