// ===============================================================
// Código do trabalho de sistemas embarcados (Controle PD)
// ===============================================================

#include "MQTT_config.h" // interface do módulo de comunicação

// Saturação do sinal de controle
#define MIN_PWM 0
#define MAX_PWM 255

// Fail-safe: se o dashboard já estava em execução e a comunicação cair por
// mais que este tempo, o motor é parado. Use 0 para desativar.
#define FAILSAFE_COMUNICACAO_MS 5000

// Variáveis do Encoder
double RPM = 0;
volatile uint32_t ultimo_pulso = 0;
volatile uint32_t periodo_pulso = 0;
double frequencia_pulsos = 0;
const int PPR = 10; // Pulsos Por Revolução (Quantidade de furos/dentes do disco)
const uint32_t TIMEOUT_PULSO_US = 200000; // sem pulso por 200 ms => velocidade 0

// Variáveis do controle PD
// ATENÇÃO: com Ts = 10 ms o termo D efetivo (KD/Ts) é 10x menor que com 1 ms.
// KP e KD precisam ser re-sintonizados com os dados reais do motor.
float KP = 0.2;
float KD = 0.005;
const uint32_t TS_US = 1000;         // período de amostragem: 1 ms
const float Ts = TS_US / 1000000.0f;  // em segundos

// Filtro passa-baixa opcional da velocidade (0..1). 1.0 = SEM filtro (roteiro).
// Valores menores (ex.: 0.3) reduzem o ruído da derivada; útil para comparar nos testes.
const float ALFA_FILTRO = 0.3f;

double velocidade_ang = 0;   // rad/s (filtrada)
double velocidade_ref = 10.0;
double erro = 0;
double erro_antes = 0;
uint32_t sinal_saida = 0;
uint32_t ultima_amostragem = 0;

// Controle da execução do sistema (começa parado até receber comando)
bool executar = false;

// Pinos
const int PINO_ENB = 27;
const int PINO_IN3 = 26;
const int PINO_IN4 = 25;
const int PINO_ENCODER = 19;

// Contagem do intervalo entre pulsos
void IRAM_ATTR contador() {

    uint32_t agora = micros();
    uint32_t intervalo = agora - ultimo_pulso;

    // Elimina ruído (pulsos com menos de 18 ms de intervalo)
    if (ultimo_pulso != 0 && intervalo < 18000) { return; }

    // Primeiro pulso, ou pulso após parada longa: o intervalo não é válido
    periodo_pulso = (ultimo_pulso != 0 && intervalo < TIMEOUT_PULSO_US) ? intervalo : 0;
    ultimo_pulso = agora;
}

void setup() {

  // Saída serial
  Serial.begin(115200);

  // Configuração dos pinos
  pinMode(PINO_IN3, OUTPUT);
  pinMode(PINO_IN4, OUTPUT);
  pinMode(PINO_ENCODER, INPUT);
  ledcAttach(PINO_ENB, 1000, 8);
  ledcWrite(PINO_ENB, 0);

  // Ativação do pino IN1 da ponte H (IN2 deve estar ligado ao GND)
  digitalWrite(PINO_IN3, HIGH);
  digitalWrite(PINO_IN4, LOW);

  // Interrupção do encoder: conta o pulso a cada borda de subida
  attachInterrupt(digitalPinToInterrupt(PINO_ENCODER), contador, RISING);

  // Cria a task de WiFi/MQTT e retorna imediatamente
  iniciarComunicacao();
}

void loop() {

  // --------------------------------
  // Receber comandos do dashboard
  // --------------------------------

  ComandoMotor comando;

  if (receberComando(comando)) {

    if (comando.nova_referencia) {
      velocidade_ref = comando.velocidade_ref;
    }

    if (comando.novo_estado) {
      executar = comando.executar;
    }

    if (comando.novo_kp) {
      KP = comando.kp;
    }

    if (comando.novo_kd) {
      KD = comando.kd;
    }
  }

  // --------------------------------
  // Fail-safe de comunicação
  // --------------------------------
  #if FAILSAFE_COMUNICACAO_MS > 0
    static unsigned long ultimo_com_ok = 0;

    if (comunicacaoConectada()) {
      ultimo_com_ok = millis();
    } else if (executar && ultimo_com_ok != 0 &&
              millis() - ultimo_com_ok > FAILSAFE_COMUNICACAO_MS) {
      executar = false;
    }
  #endif

  // --------------------------------
  // Controle PD (a cada Ts)
  // --------------------------------

  uint32_t agora = micros();

  if ((uint32_t)(agora - ultima_amostragem) >= TS_US) {

    ultima_amostragem += TS_US; // evita acumular deriva no período

    // Se o loop atrasou muito, ressincroniza
    if ((uint32_t)(agora - ultima_amostragem) >= TS_US) {
      ultima_amostragem = agora;
    }

    // Leitura segura das informações do encoder
    uint32_t periodo_lido;
    uint32_t ultimo_pulso_lido;

    noInterrupts();
    periodo_lido = periodo_pulso;
    ultimo_pulso_lido = ultimo_pulso;
    interrupts();

    // Cálculo da velocidade e RPM
    if (periodo_lido > 0 && (uint32_t)(agora - ultimo_pulso_lido) < TIMEOUT_PULSO_US) {
      RPM = 60000000.0 / ((double)PPR * periodo_lido);
      frequencia_pulsos = (PPR * RPM) / 60.0;

      double w_bruta = RPM * 2.0 * PI / 60.0;
      velocidade_ang += ALFA_FILTRO * (w_bruta - velocidade_ang); // filtro passa-baixa
    } else {
      RPM = 0;
      frequencia_pulsos = 0;
      velocidade_ang = 0;
    }

    if (executar) {
      // Erro
      erro = velocidade_ref - velocidade_ang;

      // Controle PD
      float P = KP * erro;
      float D = KD * (erro - erro_antes) / Ts;
      float u = P + D;

      if (u < MIN_PWM) u = MIN_PWM;
      if (u > MAX_PWM) u = MAX_PWM;

      sinal_saida = (uint32_t)u;

      // Aplicação do PWM
      ledcWrite(PINO_ENB, sinal_saida);
    } else {
      ledcWrite(PINO_ENB, 0);

      sinal_saida = 0;
      erro = velocidade_ref - velocidade_ang;
    }

    erro_antes = erro; // atualizado sempre, inclusive com o motor parado

    // --------------------------------
    // Entrega dos dados à task MQTT (não bloqueante; ela publica a cada 100 ms)
    // --------------------------------
    DadosMotor dados;

    dados.rpm = RPM;
    dados.velocidade_ang = velocidade_ang;
    dados.velocidade_ref = velocidade_ref;
    dados.erro = erro;
    dados.pwm = sinal_saida;
    dados.executar = executar;
    dados.kp = KP;
    dados.kd = KD;

    publicarDados(dados);
  }

}