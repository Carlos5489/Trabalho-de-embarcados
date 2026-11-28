#include "MQTT_config.h"

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

#include "secrets.h"

// topicos
const char* MQTT_TOPIC_CMD    = "uema/esp32/empratica20262/comandos";
const char* MQTT_TOPIC_STATUS = "uema/esp32/empratica20262/status";
const char* MQTT_TOPIC_DADOS  = "uema/esp32/empratica20262/dados";

static WiFiClient espClient;
static PubSubClient client(espClient);
static char clientId[48];

// Intervalos de Reconexao
static const unsigned long INTERVALO_WIFI_MS = 10000;  // nova tentativa de WiFi
static const unsigned long INTERVALO_RECONEXAO_MS = 5000;   // nova tentativa de MQTT
static const unsigned long INTERVALO_PUBLICACAO_MS = 100;   // publicacao dos dados

// Estado da conexao, escrito apenas pela task de comunicacao
static volatile bool mqttConectado = false;

// Protege os dados compartilhados entre o loop (core 1) e a task (core 0)
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

// Armazena os Dados do motor
static DadosMotor dadosTx = {};
static bool dadosPublicaveis = false;

// Armazena os comandos recebidos
static ComandoMotor comandoPendente = {};
static bool comandoDisponivel = false;


// Recebimento de comandos MQTT
static void callback(char* topic, byte* payload, unsigned int length) {
    JsonDocument doc;

    DeserializationError erro = deserializeJson(doc, payload, length);
    if (erro) { return; }

    ComandoMotor novo = {};
    
    JsonVariant v = doc["velocidade_ref"];
    if (v.is<float>()) {                    // rejeita string, null etc.
        float ref = v.as<float>();

        if (ref >= 0.0f && ref <= VELOCIDADE_REF_MAX) { 
            novo.velocidade_ref = ref; 
            novo.nova_referencia = true;
        }
    }
    
    JsonVariant e = doc["executar"];
    if (e.is<bool>()) { 
        novo.executar = e.as<bool>(); 
        novo.novo_estado = true; 
    }

    JsonVariant jkp = doc["kp"];
    if (jkp.is<float>()) {
        float kp = jkp.as<float>();

        if (kp >= 0.0f && kp <= GANHO_MAX) {
            novo.kp = kp;
            novo.novo_kp = true;
        }
    }

    JsonVariant jkd = doc["kd"];
    if (jkd.is<float>()) {
        float kd = jkd.as<float>();

        if (kd >= 0.0f && kd <= GANHO_MAX) {
            novo.kd = kd;
            novo.novo_kd = true;
        }
    }

    if (!novo.nova_referencia && !novo.novo_estado && !novo.novo_kp && !novo.novo_kd) 
        return;

    portENTER_CRITICAL(&mux);
    if (novo.nova_referencia) { 
        comandoPendente.velocidade_ref = novo.velocidade_ref; 
        comandoPendente.nova_referencia = true;
    }

    if (novo.novo_estado) {
        comandoPendente.executar = novo.executar;
        comandoPendente.novo_estado = true;
    }

    if (novo.novo_kp) {
        comandoPendente.kp = novo.kp;
        comandoPendente.novo_kp = true;
    }

    if (novo.novo_kd) {
        comandoPendente.kd = novo.kd;
        comandoPendente.novo_kd = true;
    }

    comandoDisponivel = true;
    portEXIT_CRITICAL(&mux);
}

// WiFi: nao bloqueante, com nova tentativa periodica
static void reconectarWiFi() {
    static unsigned long ultimaTentativa = 0;

    if (WiFi.status() == WL_CONNECTED) { return; }

    unsigned long agora = millis();
    if (ultimaTentativa != 0 && ((agora - ultimaTentativa) < INTERVALO_WIFI_MS))
        return;

    ultimaTentativa = agora;

    Serial.println("Conectando ao WiFi...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// Reconecta MQTT a cada INTERVALO_RECONEXAO_MS
void reconectarMQTT() {

    // Se já estiver conectado, não faz nada
    if (client.connected()) { return; }

    // Aguarda o intervalo entre tentativas
    static unsigned long ultimaTentativa = 0;
    unsigned long agora = millis();

    if (ultimaTentativa != 0 && ((agora - ultimaTentativa) < INTERVALO_RECONEXAO_MS))
        return;
    ultimaTentativa = agora;

    Serial.print("Tentando conexão MQTT... ");  

    // Tenta conectar apenas uma vez
    if (client.connect(clientId, nullptr, nullptr, MQTT_TOPIC_STATUS, 1, true, "offline")) {
        Serial.println("Conectado!");
        client.publish(MQTT_TOPIC_STATUS, "online", true);
        client.subscribe(MQTT_TOPIC_CMD); // assina o topico
    } else {
        Serial.printf("Falha na conexão MQTT, rc=%d.\n", client.state());
    }
}


// ------------------------------------------------------------
// Publicacao (chamada somente pela task de comunicacao)
// ------------------------------------------------------------
static void publicarAgora() {
    DadosMotor d;
    bool valido;

    portENTER_CRITICAL(&mux);
    d = dadosTx;
    valido = dadosPublicaveis;
    portEXIT_CRITICAL(&mux);

    if (!valido) return;

    JsonDocument doc;

    doc["rpm"] = d.rpm;
    doc["velocidade_ang"] = d.velocidade_ang;
    doc["velocidade_ref"] = d.velocidade_ref;
    doc["erro"] = d.erro;
    doc["pwm"] = d.pwm;
    doc["executar"] = d.executar;
    doc["kp"] = d.kp;
    doc["kd"] = d.kd;

    char mensagem[320];
    size_t tamanho = serializeJson(doc, mensagem, sizeof(mensagem));

    if (tamanho > 0) {
        client.publish(MQTT_TOPIC_DADOS, mensagem);
    }
}

// ------------------------------------------------------------
// Task de comunicacao (core 0)
// ------------------------------------------------------------
static void tarefaComunicacao(void* param) {
    unsigned long ultimaPublicacao = 0;

    for (;;) {
        reconectarWiFi();

        if (WiFi.status() == WL_CONNECTED) {
            reconectarMQTT();

            if (client.connected()) {
                client.loop();

                if (millis() - ultimaPublicacao >= INTERVALO_PUBLICACAO_MS) {
                    ultimaPublicacao = millis();
                    publicarAgora();
                }
            }
        }

        mqttConectado = (WiFi.status() == WL_CONNECTED) && client.connected();

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

// ------------------------------------------------------------
// API publica
// ------------------------------------------------------------
void iniciarComunicacao() {
    // ID unico (evita colisao no broker publico)
    snprintf(clientId, sizeof(clientId), "%s_%08X",
             MQTT_CLIENT_ID, (unsigned int)ESP.getEfuseMac());

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);              // menor latencia nos comandos

    client.setServer(MQTT_SERVER, MQTT_PORT);
    client.setCallback(callback);
    client.setBufferSize(512);
    client.setKeepAlive(15);
    client.setSocketTimeout(5);        // pode bloquear a task, nao o controle

    xTaskCreatePinnedToCore(tarefaComunicacao, "comunicacao", 8192, nullptr, 1, nullptr, 0);
}


// ------------------------------------
// Verificação de conexão
// ------------------------------------

bool comunicacaoConectada() {
    return mqttConectado;
}


// Publicação dos dados
void publicarDados(const DadosMotor &dados) {
    portENTER_CRITICAL(&mux);
    dadosTx = dados;
    dadosPublicaveis = true;
    portEXIT_CRITICAL(&mux);
}


// Leitura dos comandos recebidos
bool receberComando(ComandoMotor &comando) {
    bool disponivel = false;

    portENTER_CRITICAL(&mux);
    if (comandoDisponivel) {
        comando = comandoPendente;
        comandoPendente = {};
        comandoDisponivel = false;
        disponivel = true;
    }
    portENTER_CRITICAL(&mux);

    return disponivel;
}
