"use strict";

(() => {
  const STATUS_TIMEOUT_MS = 5000;
  const MAX_HISTORY_MS = 60000;
  const history = [];
  let brokerUrl = localStorage.getItem("pd-mqtt-url") || "wss://test.mosquitto.org:8081";
  let topicPrefix = localStorage.getItem("pd-mqtt-topic-prefix") || "trabalho-embarcados/pd";
  let mqttClient = null;
  let lastStatusAt = 0;

  const elements = {
    connection: document.getElementById("connection"),
    connectionText: document.getElementById("connection-text"),
    controllerState: document.getElementById("controller-state"),
    controllerStateText: document.getElementById("controller-state-text"),
    omega: document.getElementById("omega-value"),
    rpm: document.getElementById("rpm-value"),
    error: document.getElementById("error-value"),
    pwm: document.getElementById("pwm-value"),
    kp: document.getElementById("kp-input"),
    kd: document.getElementById("kd-input"),
    setpoint: document.getElementById("setpoint-input"),
    parametersForm: document.getElementById("parameters-form"),
    connectionForm: document.getElementById("connection-form"),
    apiUrl: document.getElementById("api-url"),
    topicPrefix: document.getElementById("topic-prefix"),
    applyButton: document.getElementById("apply-button"),
    startButton: document.getElementById("start-button"),
    stopButton: document.getElementById("stop-button"),
    feedback: document.getElementById("feedback"),
    canvas: document.getElementById("response-chart"),
    chartEmpty: document.getElementById("chart-empty"),
    historyWindow: document.getElementById("history-window"),
    sampleInfo: document.getElementById("sample-info")
  };

  elements.apiUrl.value = brokerUrl;
  elements.topicPrefix.value = topicPrefix;

  function setFeedback(message, isSuccess) {
    elements.feedback.textContent = message;
    elements.feedback.classList.toggle("is-success", Boolean(isSuccess));
  }

  function topicStatus() {
    return `${topicPrefix}/status`;
  }

  function topicConfig() {
    return `${topicPrefix}/cmd/config`;
  }

  function topicControl() {
    return `${topicPrefix}/cmd/control`;
  }

  function setConnectionState(state, message) {
    elements.connection.classList.toggle("is-connected", state === "connected");
    elements.connection.classList.toggle("is-error", state === "error");
    elements.connectionText.textContent = message;
  }

  function setControllerState(running) {
    elements.controllerState.classList.toggle("is-running", running);
    elements.controllerStateText.textContent = running ? "Sistema em execução" : "Sistema parado";
  }

  function formatNumber(value, digits) {
    return Number(value).toLocaleString("pt-BR", {
      minimumFractionDigits: digits,
      maximumFractionDigits: digits
    });
  }

  function renderStatus(status) {
    if (!status || typeof status !== "object") {
      throw new Error("O ESP32 respondeu com dados inválidos.");
    }
    const values = ["omega", "rpm", "error", "pwm", "kp", "kd", "setpoint", "samplePeriodMs"];
    if (values.some((key) => !Number.isFinite(Number(status[key])))) {
      throw new Error("A telemetria recebida está incompleta ou inválida.");
    }

    elements.omega.textContent = formatNumber(status.omega, 2);
    elements.rpm.textContent = formatNumber(status.rpm, 1);
    elements.error.textContent = formatNumber(status.error, 2);
    elements.pwm.textContent = formatNumber(status.pwm, 0);
    [elements.kp, elements.kd, elements.setpoint].forEach((input, index) => {
      if (document.activeElement !== input) {
        input.value = [status.kp, status.kd, status.setpoint][index];
      }
    });
    elements.sampleInfo.textContent = `Período de amostragem: ${status.samplePeriodMs} ms`;
    setControllerState(Boolean(status.running));

    const now = Date.now();
    history.push({ time: now, reference: Number(status.setpoint), measured: Number(status.omega) });
    while (history.length && now - history[0].time > MAX_HISTORY_MS) history.shift();
    elements.chartEmpty.classList.add("is-hidden");
    drawChart();
  }

  function publish(topic, payload) {
    if (!mqttClient || !mqttClient.connected) {
      throw new Error("Sem conexão MQTT com o ESP32.");
    }
    mqttClient.publish(topic, JSON.stringify(payload), { qos: 1 });
  }

  function connectMqtt() {
    if (mqttClient) {
      mqttClient.end(true);
      mqttClient = null;
    }

    setConnectionState("connecting", "Conectando ao broker MQTT…");
    mqttClient = mqtt.connect(brokerUrl, {
      clean: true,
      reconnectPeriod: 2000,
      connectTimeout: 4000,
      clientId: `dashboard-pd-${Math.random().toString(16).slice(2, 10)}`
    });

    mqttClient.on("connect", () => {
      mqttClient.subscribe(topicStatus(), { qos: 1 }, (error) => {
        if (error) {
          setFeedback("Conectado ao broker, mas sem assinatura no tópico de status.", false);
          return;
        }
        setConnectionState("connected", "MQTT conectado");
        setFeedback("Conexão MQTT estabelecida.", true);
      });
    });

    mqttClient.on("message", (topic, payloadBytes) => {
      if (topic !== topicStatus()) return;
      let status;
      try {
        status = JSON.parse(payloadBytes.toString());
      } catch (error) {
        setFeedback("Mensagem MQTT inválida recebida do ESP32.", false);
        return;
      }

      try {
        renderStatus(status);
        lastStatusAt = Date.now();
      } catch (error) {
        setFeedback(error.message, false);
      }
    });

    mqttClient.on("reconnect", () => {
      setConnectionState("connecting", "Reconectando ao broker MQTT…");
    });

    mqttClient.on("close", () => {
      setConnectionState("error", "MQTT desconectado");
    });

    mqttClient.on("error", (error) => {
      setConnectionState("error", "Falha na conexão MQTT");
      setFeedback(error.message || "Erro de conexão MQTT.", false);
    });
  }

  function drawChart() {
    const canvas = elements.canvas;
    const bounds = canvas.getBoundingClientRect();
    if (!bounds.width || !bounds.height) return;

    const ratio = window.devicePixelRatio || 1;
    const width = bounds.width;
    const height = bounds.height;
    if (canvas.width !== Math.round(width * ratio) || canvas.height !== Math.round(height * ratio)) {
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
    }

    const context = canvas.getContext("2d");
    context.setTransform(ratio, 0, 0, ratio, 0, 0);
    context.clearRect(0, 0, width, height);

    const padding = { top: 14, right: 12, bottom: 30, left: 48 };
    const plotWidth = width - padding.left - padding.right;
    const plotHeight = height - padding.top - padding.bottom;
    const windowMs = Number(elements.historyWindow.value) * 1000;
    const now = Date.now();
    const points = history.filter((point) => point.time >= now - windowMs);
    if (!points.length || plotWidth <= 0 || plotHeight <= 0) return;

    const maxValue = Math.max(1, ...points.map((point) => Math.max(point.reference, point.measured)));
    const yMax = Math.ceil(maxValue * 1.15);
    const yFor = (value) => padding.top + plotHeight - (value / yMax) * plotHeight;
    const xFor = (time) => padding.left + ((time - (now - windowMs)) / windowMs) * plotWidth;

    context.font = "10px 'DM Sans', sans-serif";
    context.textAlign = "right";
    context.textBaseline = "middle";
    context.lineWidth = 1;
    for (let index = 0; index <= 4; index += 1) {
      const value = yMax * index / 4;
      const y = yFor(value);
      context.strokeStyle = "#2b3a47";
      context.beginPath();
      context.moveTo(padding.left, y);
      context.lineTo(width - padding.right, y);
      context.stroke();
      context.fillStyle = "#82919d";
      context.fillText(formatNumber(value, value < 10 ? 1 : 0), padding.left - 9, y);
    }

    context.textAlign = "center";
    context.textBaseline = "top";
    for (let index = 0; index <= 4; index += 1) {
      const elapsed = windowMs * index / 4;
      const x = padding.left + plotWidth * index / 4;
      context.fillStyle = "#82919d";
      context.fillText(`${Math.round((elapsed - windowMs) / 1000)} s`, x, height - padding.bottom + 10);
    }

    function drawSeries(key, color, dashed) {
      context.beginPath();
      context.strokeStyle = color;
      context.lineWidth = 2;
      context.setLineDash(dashed ? [5, 5] : []);
      points.forEach((point, index) => {
        const x = xFor(point.time);
        const y = yFor(point[key]);
        if (index === 0) context.moveTo(x, y);
        else context.lineTo(x, y);
      });
      context.stroke();
    }

    drawSeries("reference", "#d2a76e", true);
    drawSeries("measured", "#4ed6bd", false);
    context.setLineDash([]);
  }

  async function submitParameters(event) {
    event.preventDefault();
    if (!elements.parametersForm.reportValidity()) return;

    elements.applyButton.disabled = true;
    try {
      publish(topicConfig(), {
        kp: Number(elements.kp.value),
        kd: Number(elements.kd.value),
        setpoint: Number(elements.setpoint.value)
      });
      setFeedback("Parâmetros enviados via MQTT.", true);
    } catch (error) {
      setFeedback(error.message, false);
    } finally {
      elements.applyButton.disabled = false;
    }
  }

  async function setRunning(running) {
    elements.startButton.disabled = running;
    elements.stopButton.disabled = !running;
    try {
      publish(topicControl(), { running: Boolean(running) });
      setFeedback(running ? "Comando de início enviado." : "Comando de parada enviado.", true);
    } catch (error) {
      setFeedback(error.message, false);
    } finally {
      elements.startButton.disabled = false;
      elements.stopButton.disabled = false;
    }
  }

  elements.parametersForm.addEventListener("submit", submitParameters);
  elements.startButton.addEventListener("click", () => setRunning(true));
  elements.stopButton.addEventListener("click", () => setRunning(false));
  elements.historyWindow.addEventListener("change", drawChart);
  window.addEventListener("resize", drawChart);
  elements.connectionForm.addEventListener("submit", (event) => {
    event.preventDefault();
    if (!elements.connectionForm.reportValidity()) return;
    try {
      const parsed = new URL(elements.apiUrl.value.trim());
      if (parsed.protocol !== "ws:" && parsed.protocol !== "wss:") {
        throw new Error("Use um endereço MQTT por WebSocket (ws:// ou wss://).");
      }
      const prefix = elements.topicPrefix.value.trim().replace(/\/+$/g, "");
      if (!prefix) {
        throw new Error("Informe um prefixo de tópicos válido.");
      }

      brokerUrl = `${parsed.protocol}//${parsed.host}${parsed.pathname}`.replace(/\/$/, "");
      topicPrefix = prefix;
      localStorage.setItem("pd-mqtt-url", brokerUrl);
      localStorage.setItem("pd-mqtt-topic-prefix", topicPrefix);
      history.length = 0;
      elements.chartEmpty.classList.remove("is-hidden");
      connectMqtt();
    } catch (error) {
      setFeedback(error.message || "Configuração MQTT inválida.", false);
    }
  });

  window.setInterval(() => {
    if (!lastStatusAt) return;
    if (Date.now() - lastStatusAt > STATUS_TIMEOUT_MS) {
      setConnectionState("error", "Sem telemetria do ESP32");
    }
  }, 1000);

  connectMqtt();
})();
