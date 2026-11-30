// ===============================================================
// Código teste do trabalho de sistemas embarcados (Controle PD)
// ===============================================================

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// Saturação do sinal de controle
#define MIN_PWM 0
#define MAX_PWM 255

// Variáveis do Encoder
double RPM = 0;
volatile unsigned long ultimo_pulso = 0;
volatile unsigned long periodo_pulso = 0;
double frequencia_pulsos = 0;
const int PPR = 10; // Pulsos Por Revolução (Quantidade de furos/dentes do disco)

// Variáveis do controle PD 
float KP = 0.2;
float KD = 0.005;
const float Ts = 0.001;
double velocidade_ang = 0;
double velocidade_ref = 10.0;
double erro = 0;
double erro_antes = 0;
uint32_t sinal_saida = 0;
uint32_t ultima_amostragem = 0;

// Controle da execução do sistema
bool executar = false;

// Pinos
const int PINO_ENA = 27;
const int PINO_IN1 = 26;
const int PINO_ENCODER = 19;

// Configurações de rede e MQTT (ajuste antes de gravar no ESP32).
const char *WIFI_SSID = "SEU_WIFI";
const char *WIFI_PASSWORD = "SUA_SENHA_WIFI";

const char *MQTT_BROKER = "test.mosquitto.org";
const uint16_t MQTT_PORT = 1883;
const char *MQTT_TOPIC_STATUS = "trabalho-embarcados/pd/status";
const char *MQTT_TOPIC_CONFIG = "trabalho-embarcados/pd/cmd/config";
const char *MQTT_TOPIC_CONTROL = "trabalho-embarcados/pd/cmd/control";

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);
char mqttClientId[32];
unsigned long ultimo_status_mqtt = 0;
unsigned long ultimo_reconnect_mqtt = 0;
const unsigned long INTERVALO_STATUS_MQTT_MS = 200;
const unsigned long INTERVALO_RECONNECT_MQTT_MS = 2000;
portMUX_TYPE estadoMux = portMUX_INITIALIZER_UNLOCKED;

// ==================================================================================================
// Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
// ==================================================================================================
const unsigned long INTERVALO_PRINT_MS = 20;   // imprime a cada 20 ms
unsigned long ultimo_print = 0;
// ==================================================================================================
// Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
// ==================================================================================================

String statusJson() {
  char resposta[256];
  bool emExecucao;
  float kpAtual;
  float kdAtual;
  double referenciaAtual;
  double velocidadeAtual;
  double rpmAtual;
  double erroAtual;
  uint32_t pwmAtual;

  portENTER_CRITICAL(&estadoMux);
  emExecucao = executar;
  kpAtual = KP;
  kdAtual = KD;
  referenciaAtual = velocidade_ref;
  velocidadeAtual = velocidade_ang;
  rpmAtual = RPM;
  erroAtual = erro;
  pwmAtual = sinal_saida;
  portEXIT_CRITICAL(&estadoMux);

  snprintf(
      resposta,
      sizeof(resposta),
      "{\"running\":%s,\"kp\":%.6f,\"kd\":%.6f,\"setpoint\":%.3f,"
      "\"omega\":%.3f,\"rpm\":%.2f,\"error\":%.3f,\"pwm\":%lu,"
      "\"samplePeriodMs\":1}",
      emExecucao ? "true" : "false",
      kpAtual,
      kdAtual,
      referenciaAtual,
      velocidadeAtual,
      rpmAtual,
      erroAtual,
      (unsigned long)pwmAtual);
  return String(resposta);
}

bool numeroValido(const JsonVariantConst &valor) {
  if (!valor.is<float>() && !valor.is<double>() && !valor.is<int>() && !valor.is<long>()) {
    return false;
  }
  double numero = valor.as<double>();
  return isfinite(numero) && numero >= 0.0 && numero <= 1000.0;
}

void publicarStatusMQTT() {
  if (!mqttClient.connected()) return;

  String payload = statusJson();
  mqttClient.publish(MQTT_TOPIC_STATUS, payload.c_str(), true);
}

void aplicarRunning(bool novoEstado) {
  portENTER_CRITICAL(&estadoMux);
  executar = novoEstado;
  if (!executar) {
    sinal_saida = 0;
  }
  erro_antes = velocidade_ref - velocidade_ang;
  portEXIT_CRITICAL(&estadoMux);
}

void processarMensagemMQTT(char *topic, byte *payload, unsigned int length) {
  StaticJsonDocument<256> documento;
  DeserializationError erroJson = deserializeJson(documento, payload, length);
  if (erroJson) {
    Serial.print("Payload MQTT inválido em ");
    Serial.println(topic);
    return;
  }

  if (strcmp(topic, MQTT_TOPIC_CONFIG) == 0) {
    JsonVariantConst kpJson = documento["kp"];
    JsonVariantConst kdJson = documento["kd"];
    JsonVariantConst refJson = documento["setpoint"];
    if (!numeroValido(kpJson) || !numeroValido(kdJson) || !numeroValido(refJson)) {
      Serial.println("Configuração MQTT inválida (kp/kd/setpoint).");
      return;
    }

    float kpRecebido = (float)kpJson.as<double>();
    float kdRecebido = (float)kdJson.as<double>();
    float referenciaRecebida = (float)refJson.as<double>();
    portENTER_CRITICAL(&estadoMux);
    KP = kpRecebido;
    KD = kdRecebido;
    velocidade_ref = referenciaRecebida;
    erro_antes = velocidade_ref - velocidade_ang;
    portEXIT_CRITICAL(&estadoMux);
    publicarStatusMQTT();
    return;
  }

  if (strcmp(topic, MQTT_TOPIC_CONTROL) == 0) {
    if (!documento.containsKey("running")) {
      Serial.println("Comando MQTT sem campo running.");
      return;
    }
    bool running = documento["running"].as<bool>();
    aplicarRunning(running);
    publicarStatusMQTT();
  }
}

void conectarWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Conectando ao Wi-Fi");

  uint8_t tentativas = 0;
  while (WiFi.status() != WL_CONNECTED && tentativas < 30) {
    delay(500);
    Serial.print(".");
    tentativas++;
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi conectado. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Falha ao conectar no Wi-Fi.");
  }
}

void conectarMQTT() {
  if (mqttClient.connected()) return;
  if (WiFi.status() != WL_CONNECTED) return;

  unsigned long agora = millis();
  if ((agora - ultimo_reconnect_mqtt) < INTERVALO_RECONNECT_MQTT_MS) return;
  ultimo_reconnect_mqtt = agora;

  Serial.print("Conectando ao broker MQTT ");
  Serial.print(MQTT_BROKER);
  Serial.print(":");
  Serial.println(MQTT_PORT);

  if (mqttClient.connect(mqttClientId)) {
    Serial.println("MQTT conectado.");
    mqttClient.subscribe(MQTT_TOPIC_CONFIG, 1);
    mqttClient.subscribe(MQTT_TOPIC_CONTROL, 1);
    publicarStatusMQTT();
  } else {
    Serial.print("Falha MQTT. rc=");
    Serial.println(mqttClient.state());
  }
}

// Contagem do intervalo entre pulsos
void IRAM_ATTR contador() {

    uint32_t agora = micros();

    if (ultimo_pulso != 0) {

        uint32_t intervalo = agora - ultimo_pulso;

        if (intervalo >= 1000) { // Elimina ruído de 1 ms
            periodo_pulso = intervalo;
            ultimo_pulso = agora;
        }

    } else {
        ultimo_pulso = agora;
    }
}

void setup() {
  
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
  //Inicializacao do monitor serial
  Serial.begin(115200);
  Serial.println("Monitoramento do RPM e velocidade angular");
  conectarWiFi();
  snprintf(mqttClientId, sizeof(mqttClientId), "esp32-pd-%08lx", (unsigned long)ESP.getEfuseMac());
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setBufferSize(512);
  mqttClient.setCallback(processarMensagemMQTT);
  conectarMQTT();
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================

  // Configuração dos pinos   
  pinMode(PINO_IN1, OUTPUT);
  pinMode(PINO_ENCODER, INPUT_PULLUP);
  ledcAttach(PINO_ENA, 1000, 8);
  ledcWrite(PINO_ENA, 0);

  // Ativação do pino IN1 da ponte H
  digitalWrite(PINO_IN1, HIGH);

  // Inicializa a interrupção com o pino do encoder para contar o pulso a cada borda de subida
  attachInterrupt(digitalPinToInterrupt(PINO_ENCODER), contador, RISING);

  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
  Serial.println("ref_rad_s,w_rad_s,rpm,freq_hz,erro,u");
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================

}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    conectarWiFi();
  }
  conectarMQTT();
  mqttClient.loop();

  uint32_t agora = micros();

  if ((uint32_t)(agora - ultima_amostragem) >= 1000) { // Executa o controle a cada 1 ms

    ultima_amostragem = agora;

    // Leitura segura das informações do encoder
    uint32_t periodo_lido;
    uint32_t ultimo_pulso_lido;

    noInterrupts();

    periodo_lido = periodo_pulso;
    ultimo_pulso_lido = ultimo_pulso;

    interrupts();

    // Cálculo da velocidade e RPM
    uint32_t agora = micros();

    double rpm_calculado = 0;
    double frequencia_calculada = 0;
    double velocidade_calculada = 0;
    if (periodo_lido > 0 && (uint32_t)(agora - ultimo_pulso_lido) < 200000) { // Timeout de 200 ms
      rpm_calculado = 60000000.0 / (PPR * periodo_lido);
      frequencia_calculada = (PPR * rpm_calculado) / 60.0;
      velocidade_calculada = rpm_calculado * 2.0 * PI / 60.0;
    }

    portENTER_CRITICAL(&estadoMux);
    uint32_t pwm_calculado;
    RPM = rpm_calculado;
    frequencia_pulsos = frequencia_calculada;
    velocidade_ang = velocidade_calculada;

    if (executar) {
      erro = velocidade_ref - velocidade_ang;

      // Controlador PD em posição absoluta.
      sinal_saida = (uint32_t)constrain(KP * erro + KD * (erro - erro_antes) / Ts, MIN_PWM, MAX_PWM);
      erro_antes = erro;
    } else {
      sinal_saida = 0;
      erro_antes = velocidade_ref - velocidade_ang;
    }
    pwm_calculado = sinal_saida;
    portEXIT_CRITICAL(&estadoMux);
    ledcWrite(PINO_ENA, pwm_calculado);

  }

  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
  // Saída serial (CSV) a cada 20 ms
  unsigned long agora_ms = millis();
  if (agora_ms - ultimo_print >= INTERVALO_PRINT_MS) {
    ultimo_print = agora_ms;
    double referencia_atual;
    double velocidade_atual;
    double rpm_atual;
    double frequencia_atual;
    double erro_atual;
    uint32_t pwm_atual;
    portENTER_CRITICAL(&estadoMux);
    referencia_atual = velocidade_ref;
    velocidade_atual = velocidade_ang;
    rpm_atual = RPM;
    frequencia_atual = frequencia_pulsos;
    erro_atual = erro;
    pwm_atual = sinal_saida;
    portEXIT_CRITICAL(&estadoMux);
    Serial.printf("%.2f,%.3f,%.1f,%.2f,%.3f,%lu\n",
                  referencia_atual,
                  velocidade_atual,
                  rpm_atual,
                  frequencia_atual,
                  erro_atual,
                  (unsigned long)pwm_atual);
  }

  if (mqttClient.connected() && (agora_ms - ultimo_status_mqtt >= INTERVALO_STATUS_MQTT_MS)) {
    ultimo_status_mqtt = agora_ms;
    publicarStatusMQTT();
  }
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
}
