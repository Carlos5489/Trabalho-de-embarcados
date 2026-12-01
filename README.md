# Laboratório de Sistemas Embarcados

**Controle PD Digital com ESP32 e Motor com Encoder**

Atividade prática - Implementar um controlador PD digital tradicional (posição absoluta) para controlar a
velocidade de um motor CC, utilizando o sinal do encoder como realimentação, e exibir
os dados em tempo real em uma aplicação web de dashboard via Wi-Fi com:

- Caixa de texto para ajuste do ganho proporcional (Kp)
- Caixa de texto para ajuste do ganho derivativo (Kd)
- Botões para executar e parar o sistema
- Resposta ao degrau
- Período de amostram 1ms

## 📸 Foto do Kit de Robótica



## 🖥️ Lista de materiais e componentes

- Plataforma Robótica Falcon V2
- ESP32 - Responsável pelo controle do PD Digital
- Motor DC 3-6V com Caixa de Redução e Eixo Duplo
- Encoder Incremental - Sensor de velocidade
- Módulo Driver de motor: Ponte H (L298N ou TB6612FNG)
- Fonte externa (5V-9V)
- Jumpers e protoboard

## Estrutura

```
├── README.md
├── dashboard.html
├── dashboard.css
├── dashboard.js
└── Trabalho_sistemas_embarcados_teste.ino
```

## 🛠️ Como rodar

1. No Arduino IDE, instale as bibliotecas **PubSubClient** e **ArduinoJson**.
2. Em `Trabalho_sistemas_embarcados_teste.ino`, configure `WIFI_SSID` e `WIFI_PASSWORD` com sua rede Wi-Fi.
3. (Opcional) Ajuste broker e tópicos no firmware (`MQTT_BROKER`, `MQTT_PORT`, `MQTT_TOPIC_*`).
4. Grave `Trabalho_sistemas_embarcados_teste.ino` no ESP32.
5. Para abrir a interface no computador, sirva os arquivos desta pasta com uma extensão como **Live Server** do VS Code ou execute `python -m http.server 8000` nesta pasta e acesse `http://localhost:8000/dashboard.html`.
6. No dashboard, em **Conexão MQTT**, use o broker WebSocket e o mesmo prefixo de tópicos do firmware. Padrão:
	- Broker WebSocket: `wss://test.mosquitto.org:8081`
	- Prefixo: `trabalho-embarcados/pd`

### Tópicos MQTT

- `trabalho-embarcados/pd/status` (ESP32 publica telemetria em JSON)
- `trabalho-embarcados/pd/cmd/config` (dashboard publica `{kp, kd, setpoint}`)
- `trabalho-embarcados/pd/cmd/control` (dashboard publica `{running: true|false}`)

## 👥 Colaboradores

[![GitHub](https://img.shields.io/badge/GitHub-Carlos_Augusto-blue?logo=github)](https://github.com/Carlos5489)
[![GitHub](https://img.shields.io/badge/GitHub-Paulo_Chagas-blue?logo=github)](https://github.com/pv-Chagas)
[![GitHub](https://img.shields.io/badge/GitHub-Igor_Barros-blue?logo=github)](https://github.com/ibgrilo)
[![GitHub](https://img.shields.io/badge/GitHub-Rayara_Vitória-blue?logo=github)](https://github.com/Rayara21)
[![GitHub](https://img.shields.io/badge/GitHub-Maria_Tereza-blue?logo=github)](https://github.com/MariatAlbuquerque)
[![GitHub](https://img.shields.io/badge/GitHub-Matheus_Gustavo-blue?logo=github)](https://github.com/MaTheuz-dev)
