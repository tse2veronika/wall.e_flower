#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>

#define AIN1 13
#define BIN1 12
#define AIN2 14
#define BIN2 27
#define PWMA 26
#define PWMB 25
#define STBY 33

#define LIFT_M3_PIN 15

const uint8_t discoPins[6] = {2, 4, 16, 17, 5, 18};

#define MUX_ADDR 0x70
uint8_t lightChannels[4] = {1, 2, 3, 4};
uint8_t lightAddr[4]     = {0, 0, 0, 0};
float   currentLux[4]    = {0, 0, 0, 0};
float   triggerLux[4]    = {600, 600, 600, 600};

int invert1 = 1;
int invert2 = 1;

int joyX = 0;
int joyY = 0;
bool autoLightMode   = false;
bool isEscapingLight = false;

unsigned long lastCommandTime = 0;
unsigned long lastSensorTime  = 0;
const long COMMAND_TIMEOUT = 3000;

const char* ssid = "bot1";
const char* password = "12345678";

WebServer server(80);

void selectChannel(uint8_t ch) {
  if (ch > 7) return;
  Wire.beginTransmission(MUX_ADDR);
  Wire.write(1 << ch);
  Wire.endTransmission();
}

bool initBH1750(uint8_t addr) {
  Wire.beginTransmission(addr);
  Wire.write(0x01);
  if (Wire.endTransmission() != 0) return false;
  Wire.beginTransmission(addr);
  Wire.write(0x10);
  return (Wire.endTransmission() == 0);
}

float readBH1750(uint8_t addr) {
  if (addr == 0) return -1;
  if (Wire.requestFrom(addr, (uint8_t)2) == 2) {
    uint16_t raw = (Wire.read() << 8) | Wire.read();
    return raw / 1.2;
  }
  return -1;
}

void setMotor(int in1, int in2, int pwmPin, int speed) {
  speed = constrain(speed, -255, 255);
  if (speed > 0) {
    digitalWrite(in1, HIGH);
    digitalWrite(in2, LOW);
    analogWrite(pwmPin, speed);
  } else if (speed < 0) {
    digitalWrite(in1, LOW);
    digitalWrite(in2, HIGH);
    analogWrite(pwmPin, -speed);
  } else {
    digitalWrite(in1, HIGH);
    digitalWrite(in2, HIGH);
    analogWrite(pwmPin, 0);
  }
}

void applyMotors(int leftSpeed, int rightSpeed) {
  leftSpeed  = constrain(leftSpeed,  -255, 255) * invert1;
  rightSpeed = constrain(rightSpeed, -255, 255) * invert2;

  if (leftSpeed == 0 && rightSpeed == 0) {
    digitalWrite(STBY, LOW);
    setMotor(AIN1, AIN2, PWMA, 0);
    setMotor(BIN1, BIN2, PWMB, 0);
  } else {
    digitalWrite(STBY, HIGH);
    setMotor(AIN1, AIN2, PWMA, leftSpeed);
    setMotor(BIN1, BIN2, PWMB, rightSpeed);
  }
}

void setDiscoBall(int state) {
  for (int i = 0; i < 6; i++) {
    digitalWrite(discoPins[i], state ? HIGH : LOW);
  }
}

void updateMovement() {
  bool L1_sideR = (currentLux[0] > triggerLux[0]);
  bool L2_front = (currentLux[1] > triggerLux[1]);
  bool L3_sideL = (currentLux[2] > triggerLux[2]);
  bool L4_back  = (currentLux[3] > triggerLux[3]);

  isEscapingLight = autoLightMode && (L1_sideR || L2_front || L3_sideL || L4_back);

  if (!isEscapingLight) {
    int leftMotor  = constrain(joyY + joyX, -255, 255);
    int rightMotor = constrain(joyY - joyX, -255, 255);
    applyMotors(leftMotor, rightMotor);
    return;
  }

  int escapeDir = 0;
  if (L2_front && !L4_back) {
    escapeDir = -1;
  } else if (L4_back && !L2_front) {
    escapeDir = 1;  
  } else {
    escapeDir = (joyY < 0) ? -1 : 1;
  }

  int leftSpeed  = 255;
  int rightSpeed = 255;

  if (L3_sideL && !L1_sideR) {
    leftSpeed  = 255;
    rightSpeed = 0; 
  } else if (L1_sideR && !L3_sideL) {
    leftSpeed  = 0;
    rightSpeed = 255;
  }

  applyMotors(leftSpeed * escapeDir, rightSpeed * escapeDir);
}

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
    <title>Bot Controller</title>
    <style>
        :root {
            --bg-color: #121212; --card-bg: #1e1e1e; --text-color: #ffffff;
            --btn-bg: #2c2c2c; --accent: #bb86fc; --fire-color: #cf6679;
            --led-color: #03dac6; --invert-color: #ffb74b; --auto-color: #00e676;
        }
        * { box-sizing: border-box; margin: 0; padding: 0; }
        body {
            background-color: var(--bg-color); color: var(--text-color);
            font-family: sans-serif; height: 100dvh; width: 100vw;
            overflow: hidden; display: flex; justify-content: center; align-items: center;
            user-select: none; touch-action: none;
        }
        .controller {
            display: flex; flex-direction: column; width: 100%; max-width: 500px;
            height: 100%; padding: 12px; gap: 10px;
        }
        .sensors-bar {
            display: grid; grid-template-columns: repeat(4, 1fr); gap: 6px;
        }
        .s-box {
            background: var(--card-bg); border: 2px solid #333; border-radius: 10px;
            padding: 5px 2px; text-align: center; font-size: 11px; font-weight: bold;
        }
        .s-box.lit {
            border-color: #ffeb3b; background: #4a4200; color: #ffeb3b;
            box-shadow: 0 0 10px #ffeb3b;
        }
        .s-val { font-size: 13px; margin-top: 2px; }
        .joystick-section { flex: 1; display: flex; justify-content: center; align-items: center; min-height: 0; }
        .joystick-zone {
            position: relative; width: min(65vw, 290px); aspect-ratio: 1 / 1;
            background-color: var(--card-bg); border-radius: 50%; border: 2px solid #333;
            box-shadow: inset 0 0 20px rgba(0,0,0,0.5);
        }
        .joystick-zone::before, .joystick-zone::after { content: ''; position: absolute; background: #333; }
        .joystick-zone::before { top: 50%; left: 10%; right: 10%; height: 1px; }
        .joystick-zone::after { left: 50%; top: 10%; bottom: 10%; width: 1px; }
        .joystick-knob {
            position: absolute; width: 35%; height: 35%; background-color: var(--accent);
            border-radius: 50%; top: 50%; left: 50%; transform: translate(-50%, -50%);
            box-shadow: 0 4px 10px rgba(0,0,0,0.5); pointer-events: none;
        }
        .action-section {
            display: grid; grid-template-columns: 1fr 1fr; gap: 10px; padding-bottom: 4px;
        }
        .action-btn {
            width: 100%; height: 54px; background-color: var(--btn-bg);
            border: 3px solid transparent; border-radius: 16px; color: var(--text-color);
            font-size: 13px; font-weight: bold; display: flex; flex-direction: column;
            justify-content: center; align-items: center; gap: 4px;
        }
        .action-btn.wide {
            grid-column: span 2; height: 48px;
        }
        .indicator { width: 10px; height: 10px; border-radius: 50%; background-color: #555; }
        .fire-active { border-color: var(--fire-color); }
        .fire-active .indicator { background-color: var(--fire-color); box-shadow: 0 0 10px var(--fire-color); }
        .auto-active { border-color: var(--auto-color); }
        .auto-active .indicator { background-color: var(--auto-color); box-shadow: 0 0 10px var(--auto-color); }
        .led-active { border-color: var(--led-color); }
        .led-active .indicator { background-color: var(--led-color); box-shadow: 0 0 10px var(--led-color); }
        .invert-active { border-color: var(--invert-color); }
        .invert-active .indicator { background-color: var(--invert-color); box-shadow: 0 0 10px var(--invert-color); }
    </style>
</head>
<body>
    <div class="controller">
        <div class="sensors-bar">
            <div class="s-box" id="sb0">1:SIDE<div class="s-val" id="sv0">0</div></div>
            <div class="s-box" id="sb1">2:FRONT<div class="s-val" id="sv1">0</div></div>
            <div class="s-box" id="sb2">3:SIDE<div class="s-val" id="sv2">0</div></div>
            <div class="s-box" id="sb3">4:BACK<div class="s-val" id="sv3">0</div></div>
        </div>
        <div class="joystick-section">
            <div class="joystick-zone" id="joystick-zone">
                <div class="joystick-knob" id="joystick-knob"></div>
            </div>
        </div>
        <div class="action-section">
            <button class="action-btn" id="btn-m3"><div class="indicator"></div>LIFT (M3)</button>
            <button class="action-btn" id="btn-disco"><div class="indicator"></div>DISCO BALL</button>
            <button class="action-btn wide" id="btn-auto"><div class="indicator"></div>ANTI-LIGHT MODE</button>
            <button class="action-btn" id="btn-invert1"><div class="indicator"></div>INVERT M1</button>
            <button class="action-btn" id="btn-invert2"><div class="indicator"></div>INVERT M2</button>
        </div>
    </div>
<script>
const zone = document.getElementById('joystick-zone');
const knob = document.getElementById('joystick-knob');
let isDragging = false, zoneRect, maxRadius, lastSend = 0;

function updateUI(d) {
    if (!d || !d.l) return;
    for (let i = 0; i < 4; i++) {
        document.getElementById('sv' + i).innerText = d.l[i] + ' lx';
        const box = document.getElementById('sb' + i);
        if (d.t[i]) box.classList.add('lit');
        else box.classList.remove('lit');
    }
}

function sendCmd(params) {
    fetch('/cmd?' + params).then(r => r.json()).then(updateUI).catch(()=>{});
}

setInterval(() => { if (!isDragging) sendCmd('ping=1'); }, 350);

function handleMove(clientX, clientY) {
    let dx = clientX - (zoneRect.left + maxRadius);
    let dy = clientY - (zoneRect.top + maxRadius);
    const distance = Math.min(Math.sqrt(dx*dx + dy*dy), maxRadius);
    const angle = Math.atan2(dy, dx);
    const clampedX = distance * Math.cos(angle);
    const clampedY = distance * Math.sin(angle);
    knob.style.transform = `translate(calc(-50% + ${clampedX}px), calc(-50% + ${clampedY}px))`;

    const now = Date.now();
    if (now - lastSend > 60) {
        lastSend = now;
        const outX = Math.round((clampedX / maxRadius) * 255);
        const outY = Math.round((-clampedY / maxRadius) * 255);
        sendCmd(`x=${outX}&y=${outY}`);
    }
}

function endMove() {
    isDragging = false;
    knob.style.transform = `translate(-50%, -50%)`;
    sendCmd('x=0&y=0');
}

zone.addEventListener('touchstart', (e) => {
    e.preventDefault(); isDragging = true;
    zoneRect = zone.getBoundingClientRect(); maxRadius = zoneRect.width / 2;
    handleMove(e.touches[0].clientX, e.touches[0].clientY);
});
zone.addEventListener('touchmove', (e) => {
    e.preventDefault();
    if(isDragging) handleMove(e.touches[0].clientX, e.touches[0].clientY);
});
zone.addEventListener('touchend', (e) => { e.preventDefault(); endMove(); });
zone.addEventListener('touchcancel', (e) => { e.preventDefault(); endMove(); });

document.querySelector('#btn-m3').onclick = function() {
    this.classList.toggle('fire-active');
    sendCmd('m3=' + (this.classList.contains('fire-active') ? 1 : 0));
};
document.querySelector('#btn-disco').onclick = function() {
    this.classList.toggle('led-active');
    sendCmd('disco=' + (this.classList.contains('led-active') ? 1 : 0));
};
document.querySelector('#btn-auto').onclick = function() {
    this.classList.toggle('auto-active');
    sendCmd('auto=' + (this.classList.contains('auto-active') ? 1 : 0));
};
document.querySelector('#btn-invert1').onclick = function() {
    this.classList.toggle('invert-active');
    sendCmd('inv1=' + (this.classList.contains('invert-active') ? 1 : 0));
};
document.querySelector('#btn-invert2').onclick = function() {
    this.classList.toggle('invert-active');
    sendCmd('inv2=' + (this.classList.contains('invert-active') ? 1 : 0));
};
</script>
</body>
</html>
)rawliteral";

void handleCmd() {
  if (server.hasArg("x") && server.hasArg("y")) {
    lastCommandTime = millis();
    joyX = server.arg("x").toInt();
    joyY = server.arg("y").toInt();
    updateMovement();
  }
  if (server.hasArg("auto")) {
    autoLightMode = (server.arg("auto").toInt() == 1);
    updateMovement();
  }
  if (server.hasArg("m3")) {
    digitalWrite(LIFT_M3_PIN, server.arg("m3").toInt() ? HIGH : LOW);
  }
  if (server.hasArg("disco")) {
    setDiscoBall(server.arg("disco").toInt());
  }
  if (server.hasArg("inv1")) {
    invert1 = (server.arg("inv1").toInt() == 1) ? -1 : 1;
    updateMovement();
  }
  if (server.hasArg("inv2")) {
    invert2 = (server.arg("inv2").toInt() == 1) ? -1 : 1;
    updateMovement();
  }

  String json = "{\"l\":[";
  for (int i = 0; i < 4; i++) {
    json += String((int)currentLux[i]) + (i < 3 ? "," : "");
  }
  json += "],\"t\":[";
  for (int i = 0; i < 4; i++) {
    json += String(currentLux[i] > triggerLux[i] ? 1 : 0) + (i < 3 ? "," : "");
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  pinMode(AIN1, OUTPUT); pinMode(AIN2, OUTPUT); pinMode(PWMA, OUTPUT);
  pinMode(BIN1, OUTPUT); pinMode(BIN2, OUTPUT); pinMode(PWMB, OUTPUT);
  pinMode(STBY, OUTPUT);
  pinMode(LIFT_M3_PIN, OUTPUT);
  digitalWrite(LIFT_M3_PIN, LOW);

  for (int i = 0; i < 6; i++) {
    pinMode(discoPins[i], OUTPUT);
    digitalWrite(discoPins[i], LOW);
  }

  digitalWrite(STBY, LOW);

  for (int i = 0; i < 4; i++) {
    selectChannel(lightChannels[i]);
    if (initBH1750(0x23)) lightAddr[i] = 0x23;
    else if (initBH1750(0x5C)) lightAddr[i] = 0x5C;
    else if (i == 1) {
      selectChannel(5);
      if (initBH1750(0x23)) { lightChannels[1] = 5; lightAddr[1] = 0x23; }
      else if (initBH1750(0x5C)) { lightChannels[1] = 5; lightAddr[1] = 0x5C; }
    }
  }

  delay(300);
  for (int i = 0; i < 4; i++) {
    selectChannel(lightChannels[i]);
    float startLux = readBH1750(lightAddr[i]);
    if (startLux >= 0) {
      currentLux[i] = startLux;
      triggerLux[i] = min(startLux, 500.0f) + 350.0f;
    }
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid, password);
  server.on("/", []() { server.send_P(200, "text/html", index_html); });
  server.on("/cmd", handleCmd);
  server.begin();
}

void loop() {
  server.handleClient();

  if (millis() - lastSensorTime > 80) {
    lastSensorTime = millis();
    for (int i = 0; i < 4; i++) {
      selectChannel(lightChannels[i]);
      float val = readBH1750(lightAddr[i]);
      if (val >= 0) currentLux[i] = val;
    }
    updateMovement();
  }

  if ((joyX != 0 || joyY != 0) && (millis() - lastCommandTime > COMMAND_TIMEOUT)) {
    joyX = 0;
    joyY = 0;
    updateMovement();
  }
}