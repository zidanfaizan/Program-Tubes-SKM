#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

unsigned long lastClientCheck = 0;
const unsigned long clientCheckInterval = 3000;

/* ================= WIFI AP (OPEN) ================= */
const char* ap_ssid = "ESP32-Car";

WebServer server(80);
DNSServer dnsServer;
const byte DNS_PORT = 53;

/* ================= LOGIN ================= */
const char* WEB_USER = "admin";
const char* WEB_PASS = "1234";

bool userLoggedIn = false;
IPAddress activeIP;

unsigned long kickTimer = 0;
bool kickActive = false;

#define PWM_MIN 205
#define PWM_MAX 255

#define M1_OFFSET  0    // motor kiri
#define M2_OFFSET  10

bool avoidActive = false;

/* ================= MOTOR PIN ================= */
#define M1_IN1 27
#define M1_IN2 26
#define M1_EN  14

#define M2_IN1 33
#define M2_IN2 25
#define M2_EN  32

/* ================= ULTRASONIC ================= */
#define TRIG_PIN 18
#define ECHO_PIN 34

/* ================= PWM ================= */
const int pwmFreq = 20000;
const int pwmResolution = 8;
int dutyCycle = 180;

/* ================= STATE ================= */
enum MotorCmd {STOP, FORWARD, LEFT, RIGHT, REVERSE};
MotorCmd currentCmd = STOP;
int distanceCM = 0;
const int DEFAULT_SPEED = 100; // persen

/* ================= ULTRASONIC TIMER ================= */
unsigned long lastUltrasonic = 0;
const unsigned long ultrasonicInterval = 100; // 10 Hz

void checkAPClients() {
  unsigned long now = millis();

  if (now - lastClientCheck >= clientCheckInterval) {
    lastClientCheck = now;

    if (WiFi.softAPgetStationNum() == 0) {
      // Tidak ada client
      userLoggedIn = false;
      activeIP = IPAddress();
    }
  }
}

/* ================= AUTH ================= */
bool checkAuth() {
  return userLoggedIn && server.client().remoteIP() == activeIP;
}

/* ================= LOGIN PAGE ================= */
void handleLoginPage() {
  server.send(200, "text/html",
R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Login</title>

<style>
body{
  margin:0;
  height:100vh;
  display:flex;
  align-items:center;
  justify-content:center;
  font-family:Arial, sans-serif;
  background:#f4f6f8;
}

.card{
  background:white;
  width:90%;
  max-width:360px;
  padding:25px;
  border-radius:14px;
  box-shadow:0 5px 15px rgba(0,0,0,.15);
}

h2{
  margin-bottom:20px;
}

input{
  width:100%;
  padding:12px;
  margin:8px 0;
  font-size:18px;
  border-radius:8px;
  border:1px solid #ccc;
}

button{
  width:100%;
  padding:12px;
  margin-top:12px;
  font-size:18px;
  border:none;
  border-radius:8px;
  background:#2196F3;
  color:white;
}

button:active{
  transform:scale(.97);
}
</style>
</head>

<body>
  <div class="card">
    <h2>ESP32 Car Login</h2>
    <form action="/login" method="POST">
      <input name="u" placeholder="Username" required>
      <input name="p" type="password" placeholder="Password" required>
      <button type="submit">LOGIN</button>
    </form>
  </div>
</body>
</html>
)rawliteral");
}

/* ================= LOGIN PROCESS ================= */
void handleLogin() {
  if (userLoggedIn) {
    server.send(403, "text/plain", "User already logged in");
    return;
  }

  if (server.arg("u") == WEB_USER && server.arg("p") == WEB_PASS) {
    userLoggedIn = true;
    activeIP = server.client().remoteIP();

    // Redirect ke IP ESP32 (bukan "/")
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302);
  } else {
    server.send(401, "text/plain", "Login Failed");
  }
}


/* ================= MAIN PAGE ================= */
void handleRoot() {
  if (!checkAuth()) {
    server.sendHeader("Location", "/login");
    server.send(302);
    return;
  }

server.send(200, "text/html",
R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 WiFi Car</title>

<style>
body{
  font-family: Arial, sans-serif;
  text-align: center;
  background:#f4f6f8;
  margin:0;
  padding:15px;
}

h2{margin-top:5px}
h3{margin-bottom:10px}

.panel{
  max-width:420px;
  margin:auto;
  background:white;
  padding:15px;
  border-radius:12px;
  box-shadow:0 0 10px rgba(0,0,0,.1);
}

.barBox{
  width:100%;
  background:#ddd;
  border-radius:10px;
  overflow:hidden;
  margin:10px 0 20px;
}

.bar{
  height:22px;
  width:0%;
  background:#4CAF50;
  transition:.2s;
}

.grid{
  display:grid;
  grid-template-columns: 1fr 1fr 1fr;
  gap:10px;
  margin:15px 0;
}

button{
  font-size:18px;
  padding:14px;
  border:none;
  border-radius:10px;
  background:#2196F3;
  color:white;
}

button:active{transform:scale(.95)}

.stop{background:#f44336}

.speedBox{
  margin-top:10px;
}

input[type=range]{
  width:100%;
}

.logout{
  display:block;
  margin-top:15px;
  color:#555;
  text-decoration:none;
  font-size:14px;
}
</style>

<script>
function cmd(c){ fetch('/'+c); }

function setSpeed(v){
  document.getElementById('spd').innerHTML=v;
  fetch('/speed?value='+v);
}

setInterval(()=>{
 fetch('/distance')
  .then(r=>r.text())
  .then(d=>{
    document.getElementById('d').innerHTML=d;
    let b=document.getElementById('bar');
    let p=Math.min(d,100);
    b.style.width=p+'%';
    b.style.background=(d<=15)?'#f44336':(d<=30)?'#ff9800':'#4CAF50';
 });
},200);
</script>
</head>

<body>
<div class="panel">
  <h2>ESP32 WiFi Car</h2>
  <h3>Distance: <span id="d">0</span> cm</h3>

  <div class="barBox">
    <div id="bar" class="bar"></div>
  </div>

  <div class="grid">
    <div></div>
    <button onclick="cmd('forward')">▲</button>
    <div></div>

    <button onclick="cmd('left')">◀</button>
    <button class="stop" onclick="cmd('stop')">■</button>
    <button onclick="cmd('right')">▶</button>

    <div></div>
    <button onclick="cmd('reverse')">▼</button>
    <div></div>
  </div>

  <div class="speedBox">
    Speed: <b><span id="spd">50</span>%</b>
    <input type="range" min="0" max="100" step="25" value="50"
           oninput="setSpeed(this.value)">
  </div>

  <a class="logout" href="/logout">Logout</a>
</div>
</body>
</html>
)rawliteral");
}

/* ================= ULTRASONIC ================= */
int readUltrasonic() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long d = pulseIn(ECHO_PIN, HIGH, 30000);
  if (d == 0) return 999;
  return d * 0.034 / 2;
}

/* ================= MOTOR ================= */
void applyMotor() {
  // IZINKAN MOTOR JALAN MESKI BELUM LOGIN
  digitalWrite(M1_IN1, LOW); digitalWrite(M1_IN2, LOW);
  digitalWrite(M2_IN1, LOW); digitalWrite(M2_IN2, LOW);

  if (currentCmd == FORWARD) { 
    digitalWrite(M1_IN2, HIGH); 
    digitalWrite(M2_IN2, HIGH); 
  }
  if (currentCmd == LEFT)    { digitalWrite(M2_IN2, HIGH); }
  if (currentCmd == RIGHT)   { digitalWrite(M1_IN2, HIGH); }
  if (currentCmd == REVERSE) { 
    digitalWrite(M1_IN1, HIGH); 
    digitalWrite(M2_IN1, HIGH); 
  }
}

void motorKickStart() {
  ledcWrite(M1_EN, 220);
  ledcWrite(M2_EN, 220);
  delay(80);
  ledcWrite(M1_EN, dutyCycle);
  ledcWrite(M2_EN, dutyCycle);
}

/* ================= HANDLER ================= */
void handleForward(){
  if (avoidActive) return;
  currentCmd = FORWARD;
  applyMotor();
  server.send(200);
}

void handleLeft(){ currentCmd=LEFT; applyMotor(); server.send(200); }
void handleRight(){ currentCmd=RIGHT; applyMotor(); server.send(200); }
void handleReverse(){ currentCmd=REVERSE; applyMotor(); server.send(200); }
void handleStop(){ currentCmd=STOP; applyMotor(); server.send(200); }

void handleSpeed(){
  if(!checkAuth()) return server.send(403);

  int v = server.arg("value").toInt(); // 0–100%

  if (v == 0) {
    dutyCycle = 0;
  } else {
    dutyCycle = map(v, 25, 100, PWM_MIN, PWM_MAX);
    dutyCycle = constrain(dutyCycle, PWM_MIN, PWM_MAX);
  }

  ledcWrite(M1_EN, dutyCycle);
  ledcWrite(M2_EN, dutyCycle);

  server.send(200);
}

void handleDistance(){
  server.send(200,"text/plain",String(distanceCM));
}

void handleLogout(){
  userLoggedIn=false;
  currentCmd=STOP;
  applyMotor();
  server.sendHeader("Location","/login");
  server.send(302);
}

/* ================= CAPTIVE PORTAL ================= */
void handleNotFound() {
  server.sendHeader("Location", "/login");
  server.send(302);
}

/* ================= PID ================= */
float Kp = 4.0;
float Ki = 0.0;
float Kd = 1.8;

float pidError = 0;
float pidPrevError = 0;
float pidIntegral = 0;

unsigned long lastPIDTime = 0;

// target jarak ideal
const float PID_SETPOINT = 30.0; // cm

void resetPID() {
  pidError = 0;
  pidPrevError = 0;
  pidIntegral = 0;
  lastPIDTime = millis();
}

int computePID(int distance) {
  unsigned long now = millis();
  float dt = (now - lastPIDTime) / 1000.0;
  if (dt <= 0) dt = 0.01;
  lastPIDTime = now;

  pidError = PID_SETPOINT - distance;
  pidIntegral += pidError * dt;
  pidIntegral = constrain(pidIntegral, -20, 20);

  float derivative = (pidError - pidPrevError) / dt;
  pidPrevError = pidError;

  float output = Kp * pidError + Ki * pidIntegral + Kd * derivative;

  int pwm = dutyCycle + output;

  // 🚧 FLOOR & CEILING
  pwm = constrain(pwm, PWM_MIN, PWM_MAX);

  return pwm;
}


/* ================= AUTO AVOID (AUTO TURN) ================= */
enum AvoidState {
  AVOID_NONE,
  AVOID_SLOW,
  AVOID_STOP,
  AVOID_STOP2,
  AVOID_REVERSE,
  AVOID_TURN,
  AVOID_CHECK
};

// ===== STATE VARIABLE =====
AvoidState avoidState = AVOID_NONE;
unsigned long avoidTimer = 0;

// ===== TURN CONTROL =====
MotorCmd turnDir = LEFT;
unsigned long turnTime = 400;

// ===== STUCK HANDLING =====
int stuckCounter = 0;
#define MAX_STUCK 3

// ===== DISTANCE THRESHOLD =====
#define SAFE_DIST_CM   30   
#define WARN_DIST_CM   20   
#define AVOID_DIST_CM  12   

// ===== TIMING =====
#define STOP_TIME_MS     120
#define REVERSE_TIME_MS  500
#define STOP2_TIME_MS 250

void autoAvoid() {
  unsigned long now = millis();

  // Update ultrasonic
  if (now - lastUltrasonic >= ultrasonicInterval) {
    lastUltrasonic = now;
    distanceCM = readUltrasonic();
  }

  int pwmPID = dutyCycle;   // ✅ deklarasi DI LUAR switch

  switch (avoidState) {

    case AVOID_NONE:

      // 🚨 TERLALU DEKAT → HINDARI
      if (distanceCM <= WARN_DIST_CM) {
        avoidActive = true;
        resetPID();
        currentCmd = STOP;
        applyMotor();
        avoidTimer = now;
        avoidState = AVOID_STOP;
        break;
      }

      // 🚗 JARAK AMAN → SPEED KONSTAN
      if (distanceCM > SAFE_DIST_CM) {
        resetPID();  // penting!
        currentCmd = FORWARD;
        applyMotor();
        ledcWrite(M1_EN, dutyCycle);
        ledcWrite(M2_EN, dutyCycle);
        break;
      }

      // 🎯 ZONA 20–30 cm → PID AKTIF
      pwmPID = computePID(distanceCM);

      currentCmd = FORWARD;
      applyMotor();
      ledcWrite(M1_EN, constrain(pwmPID + M1_OFFSET, PWM_MIN, PWM_MAX));
      ledcWrite(M2_EN, constrain(pwmPID + M2_OFFSET, PWM_MIN, PWM_MAX));

      break;


    /* ================= STOP ================= */
    case AVOID_STOP:
      resetPID();
      if (now - avoidTimer >= STOP_TIME_MS) {
        currentCmd = REVERSE;
        applyMotor();
        avoidTimer = now;
        avoidState = AVOID_REVERSE;
      }
      break;

    /* ================= REVERSE ================= */
    case AVOID_REVERSE:
      resetPID();
      if (now - avoidTimer >= REVERSE_TIME_MS) {
        currentCmd = STOP;
        applyMotor();
        turnDir = (random(0, 2) == 0) ? LEFT : RIGHT;
        avoidTimer = now;
        avoidState = AVOID_STOP2;
      }
      break;


    case AVOID_STOP2:
      if (now - avoidTimer >= STOP2_TIME_MS) {

        // set durasi belok
        turnTime = 500 + stuckCounter * 200;

        currentCmd = turnDir;
        applyMotor();

        avoidTimer = now;
        avoidState = AVOID_TURN;
      }
      break;

    /* ================= TURN ================= */
    case AVOID_TURN:
      currentCmd = turnDir;
      applyMotor();

      if (now - avoidTimer >= turnTime) {
        avoidTimer = now;
        avoidState = AVOID_CHECK;
      }
      break;

    /* ================= CHECK ================= */
    case AVOID_CHECK:
      distanceCM = readUltrasonic();

      if (distanceCM > SAFE_DIST_CM) {
        stuckCounter = 0;
        avoidActive = false;
        currentCmd = FORWARD;
        applyMotor();
        avoidState = AVOID_NONE;
      } else {
        stuckCounter++;
        turnDir = (turnDir == LEFT) ? RIGHT : LEFT;
        avoidTimer = now;
        avoidState = AVOID_TURN;
      }
      break;

  }
}


/* ================= SETUP ================= */
void setup(){
  Serial.begin(115200);

  pinMode(M1_IN1,OUTPUT); pinMode(M1_IN2,OUTPUT);
  pinMode(M2_IN1,OUTPUT); pinMode(M2_IN2,OUTPUT);
  pinMode(TRIG_PIN,OUTPUT); pinMode(ECHO_PIN,INPUT);

  ledcAttach(M1_EN,pwmFreq,pwmResolution);
  ledcAttach(M2_EN,pwmFreq,pwmResolution);

  WiFi.softAP(ap_ssid);                 // OPEN AP
  dnsServer.start(DNS_PORT,"*",WiFi.softAPIP());

  server.on("/",handleRoot);
  server.on("/login",HTTP_GET,handleLoginPage);
  server.on("/login",HTTP_POST,handleLogin);
  server.on("/logout",handleLogout);

  server.on("/generate_204", handleNotFound);
  server.on("/hotspot-detect.html", handleNotFound);
  server.onNotFound(handleNotFound);

  server.on("/forward",handleForward);
  server.on("/left",handleLeft);
  server.on("/right",handleRight);
  server.on("/reverse",handleReverse);
  server.on("/stop",handleStop);
  server.on("/speed",handleSpeed);
  server.on("/distance",handleDistance);

  server.begin();
  randomSeed(esp_random());

  // ==== AUTO START ====
  int pwm = map(DEFAULT_SPEED, 0, 100, PWM_MIN, PWM_MAX);
  ledcWrite(M1_EN, pwm);
  ledcWrite(M2_EN, pwm);

  currentCmd = FORWARD;
  applyMotor();
}

/* ================= LOOP ================= */
bool autoStartDone = false;

void loop(){
  if (!autoStartDone) {
    currentCmd = FORWARD;
    applyMotor();
    autoStartDone = true;
  }

  autoAvoid();
  server.handleClient();
}
