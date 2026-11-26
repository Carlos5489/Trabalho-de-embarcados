// ===============================================================
// Código teste do trabalho de sistemas embarcados (Controle PD)
// ===============================================================

#include <WiFi.h>
#include <WebServer.h>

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

// A interface web acessa esta API ao conectar-se ao ponto de acesso do ESP32.
const char *WIFI_SSID = "Controle-PD-ESP32";
const char *WIFI_PASSWORD = "pdcontrole";
WebServer server(80);
portMUX_TYPE estadoMux = portMUX_INITIALIZER_UNLOCKED;

// ==================================================================================================
// Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
// ==================================================================================================
const unsigned long INTERVALO_PRINT_MS = 20;   // imprime a cada 20 ms
unsigned long ultimo_print = 0;
// ==================================================================================================
// Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
// ==================================================================================================

void adicionarCabecalhosCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.sendHeader("Cache-Control", "no-store");
}

void responderJson(int codigo, const String &conteudo) {
  adicionarCabecalhosCors();
  server.send(codigo, "application/json", conteudo);
}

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

bool lerNumero(const String &nome, float &valor) {
  if (!server.hasArg(nome)) return false;

  String texto = server.arg(nome);
  char *fim = nullptr;
  double numero = strtod(texto.c_str(), &fim);
  if (fim == texto.c_str() || *fim != '\0' || !isfinite(numero) ||
      numero < 0.0 || numero > 1000.0) {
    return false;
  }

  valor = (float)numero;
  return true;
}

void configurarApi() {
  server.on("/api/status", HTTP_GET, []() {
    responderJson(200, statusJson());
  });

  server.on("/api/status", HTTP_OPTIONS, []() {
    adicionarCabecalhosCors();
    server.send(204, "text/plain", "");
  });

  server.on("/api/config", HTTP_POST, []() {
    float kpRecebido;
    float kdRecebido;
    float referenciaRecebida;
    if (!lerNumero("kp", kpRecebido) ||
        !lerNumero("kd", kdRecebido) ||
        !lerNumero("setpoint", referenciaRecebida)) {
      responderJson(400, "{\"error\":\"Informe Kp, Kd e referência como números entre 0 e 1000.\"}");
      return;
    }

    portENTER_CRITICAL(&estadoMux);
    KP = kpRecebido;
    KD = kdRecebido;
    velocidade_ref = referenciaRecebida;
    portEXIT_CRITICAL(&estadoMux);
    responderJson(200, "{\"ok\":true,\"status\":" + statusJson() + "}");
  });

  server.on("/api/config", HTTP_OPTIONS, []() {
    adicionarCabecalhosCors();
    server.send(204, "text/plain", "");
  });

  server.on("/api/control", HTTP_POST, []() {
    if (!server.hasArg("running") ||
        (server.arg("running") != "0" && server.arg("running") != "1")) {
      responderJson(400, "{\"error\":\"O campo running deve ser 0 ou 1.\"}");
      return;
    }

    portENTER_CRITICAL(&estadoMux);
    executar = server.arg("running") == "1";
    if (executar) {
      erro_antes = velocidade_ref - velocidade_ang;
    } else {
      sinal_saida = 0;
      erro_antes = velocidade_ref - velocidade_ang;
    }
    portEXIT_CRITICAL(&estadoMux);
    responderJson(200, "{\"ok\":true,\"status\":" + statusJson() + "}");
  });

  server.on("/api/control", HTTP_OPTIONS, []() {
    adicionarCabecalhosCors();
    server.send(204, "text/plain", "");
  });

  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) {
      adicionarCabecalhosCors();
      server.send(204, "text/plain", "");
      return;
    }
    responderJson(404, "{\"error\":\"Rota não encontrada.\"}");
  });

  server.begin();
}

void tarefaServidor(void *parametro) {
  for (;;) {
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(1));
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
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(WIFI_SSID, WIFI_PASSWORD)) {
    Serial.println("Falha ao iniciar o ponto de acesso Wi-Fi.");
  } else {
    Serial.print("Wi-Fi: ");
    Serial.println(WIFI_SSID);
    Serial.print("Endereço da API: http://");
    Serial.println(WiFi.softAPIP());
  }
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

  configurarApi();
  if (xTaskCreatePinnedToCore(tarefaServidor, "servidor-web", 6144, nullptr, 1, nullptr, 0) != pdPASS) {
    Serial.println("Falha ao iniciar a tarefa do servidor web.");
  }

  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
  Serial.println("ref_rad_s,w_rad_s,rpm,freq_hz,erro,u");
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================

}

void loop() {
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
  // ==================================================================================================
  // Saída serial (Isso vai sair depois. Está aqui apenas para fins de teste por meio da saída Serial)
  // ==================================================================================================
}
