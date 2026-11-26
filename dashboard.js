"use strict";

(() => {
  const POLL_INTERVAL_MS = 200;
  const MAX_HISTORY_MS = 60000;
  const history = [];
  let apiBase = localStorage.getItem("pd-api-url") || "http://192.168.4.1";
  let requestInProgress = false;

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
    applyButton: document.getElementById("apply-button"),
    startButton: document.getElementById("start-button"),
    stopButton: document.getElementById("stop-button"),
    feedback: document.getElementById("feedback"),
    canvas: document.getElementById("response-chart"),
    chartEmpty: document.getElementById("chart-empty"),
    historyWindow: document.getElementById("history-window"),
    sampleInfo: document.getElementById("sample-info")
  };

  elements.apiUrl.value = apiBase;

  function setFeedback(message, isSuccess) {
    elements.feedback.textContent = message;
    elements.feedback.classList.toggle("is-success", Boolean(isSuccess));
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

  function currentApiUrl(path) {
    return `${apiBase}${path}`;
  }

  async function request(path, options) {
    let response;
    try {
      response = await fetch(currentApiUrl(path), {
        ...options,
        cache: "no-store",
        signal: AbortSignal.timeout(2500)
      });
    } catch (error) {
      throw new Error("Não foi possível acessar o ESP32. Verifique o Wi-Fi e o endereço da API.");
    }

    let data;
    try {
      data = await response.json();
    } catch (error) {
      throw new Error("O ESP32 respondeu com dados inválidos.");
    }
    if (!response.ok) {
      throw new Error(data.error || `Falha na comunicação (HTTP ${response.status}).`);
    }
    return data;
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

  async function poll() {
    if (!requestInProgress) {
      requestInProgress = true;
      try {
        const status = await request("/api/status");
        renderStatus(status);
        setConnectionState("connected", "ESP32 conectado");
      } catch (error) {
        setConnectionState("error", "ESP32 desconectado");
        setFeedback(error.message, false);
      } finally {
        requestInProgress = false;
      }
    }
    window.setTimeout(poll, POLL_INTERVAL_MS);
  }

  async function submitParameters(event) {
    event.preventDefault();
    if (!elements.parametersForm.reportValidity()) return;

    const formData = new FormData(elements.parametersForm);
    const body = new URLSearchParams();
    for (const [key, value] of formData.entries()) body.set(key, String(value));

    elements.applyButton.disabled = true;
    try {
      const result = await request("/api/config", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded;charset=UTF-8" },
        body
      });
      if (result.status) renderStatus(result.status);
      setFeedback("Parâmetros aplicados com sucesso.", true);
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
      const body = new URLSearchParams({ running: running ? "1" : "0" });
      const result = await request("/api/control", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded;charset=UTF-8" },
        body
      });
      if (result.status) renderStatus(result.status);
      setFeedback(running ? "Controlador iniciado." : "Motor parado.", true);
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
      if (parsed.protocol !== "http:" && parsed.protocol !== "https:") {
        throw new Error("Use um endereço HTTP ou HTTPS.");
      }
      apiBase = parsed.origin;
      localStorage.setItem("pd-api-url", apiBase);
      history.length = 0;
      elements.chartEmpty.classList.remove("is-hidden");
      setConnectionState("connecting", "Conectando ao ESP32…");
      setFeedback("Endereço atualizado. Tentando conectar…", true);
    } catch (error) {
      setFeedback(error.message || "Endereço da API inválido.", false);
    }
  });

  poll();
})();
