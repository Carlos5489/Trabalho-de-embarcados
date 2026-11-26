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

1. Grave `Trabalho_sistemas_embarcados_teste.ino` no ESP32. O firmware cria o ponto de acesso Wi-Fi `Controle-PD-ESP32` com a senha `pdcontrole`; a API fica disponível em `http://192.168.4.1`.
2. Conecte o computador ou celular a esse Wi-Fi. Para abrir a interface no computador, sirva os arquivos desta pasta com uma extensão como **Live Server** do VS Code ou execute `python -m http.server 8000` nesta pasta e acesse `http://localhost:8000/dashboard.html`.
3. O dashboard conecta automaticamente à API em `http://192.168.4.1`. Se necessário, ajuste o endereço em **Conexão do ESP32**.

O dashboard e a API comunicam-se pela rede Wi-Fi. O servidor de arquivos pode ser executado no mesmo computador conectado ao ponto de acesso. A API oferece `GET /api/status` e `POST /api/config` e `POST /api/control` (campos de formulário), com telemetria atualizada pelo controlador a cada 1 ms.

## 👥 Colaboradores

[![GitHub](https://img.shields.io/badge/GitHub-Carlos_Augusto-blue?logo=github)](https://github.com/Carlos5489)
[![GitHub](https://img.shields.io/badge/GitHub-Paulo_Chagas-blue?logo=github)](https://github.com/pv-Chagas)
[![GitHub](https://img.shields.io/badge/GitHub-Igor_Barros-blue?logo=github)](https://github.com/ibgrilo)
[![GitHub](https://img.shields.io/badge/GitHub-Rayara_Vitória-blue?logo=github)](https://github.com/Rayara21)
