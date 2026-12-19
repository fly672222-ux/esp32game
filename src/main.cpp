#include <Arduino.h>
#include <TFT_eSPI.h>
#include <math.h>

// GPIOs match docs/wiring.md. OLED GPIO32/17 are intentionally unused.
constexpr int JOY_X = 34, JOY_Y = 35, JOY_SW = 25;
constexpr int BTN_FIRE = 26, BTN_DASH = 27, BTN_START = 33, BUZZER = 13;
constexpr int W = 480, H = 320, STRIPE = 16;
constexpr int MAX_SHOTS = 10, MAX_ENEMIES = 12;
constexpr uint16_t BG = 0x0005;
TFT_eSPI tft;
TFT_eSprite strip = TFT_eSprite(&tft);

struct Button {
  int pin; bool raw = HIGH, stable = HIGH; uint32_t changed = 0;
  void begin() { pinMode(pin, INPUT_PULLUP); raw = stable = digitalRead(pin); }
  bool update(uint32_t now) {
    bool v = digitalRead(pin);
    if (v != raw) { raw = v; changed = now; }
    if (v != stable && now - changed >= 25) {
      stable = v;
      return stable == LOW;
    }
    return false;
  }
  bool down() const { return stable == LOW; }
};
Button fire{BTN_FIRE}, dash{BTN_DASH}, start{BTN_START}, stick{JOY_SW};
struct Entity { float x, y; bool active; };
Entity shots[MAX_SHOTS], enemies[MAX_ENEMIES];
enum class State { Title, Playing, Paused, GameOver };
State state = State::Title;
float playerX = 240, playerY = 260;
int centerX = 2048, centerY = 2048, lives = 3, score = 0;
uint32_t lastFrame = 0, lastShot = 0, lastSpawn = 0, lastHit = 0;
uint32_t dashUntil = 0, dashReady = 0, soundUntil = 0;
bool invulnerable = false, dashing = false, dashCooling = false;

void sound(unsigned hz, uint32_t duration, uint32_t now) {
  ledcWriteTone(0, hz);
  soundUntil = now + duration;
}
bool reached(uint32_t now, uint32_t target) { return (int32_t)(now - target) >= 0; }
float axis(int value, int center) {
  int d = value - center;
  if (abs(d) < 350) return 0;
  return constrain((float)d / 1500.0f, -1.0f, 1.0f);
}
void resetGame(uint32_t now) {
  for (auto &s : shots) s.active = false;
  for (auto &e : enemies) e.active = false;
  playerX = W / 2; playerY = H - 48; lives = 3; score = 0;
  lastFrame = lastShot = lastSpawn = now;
  invulnerable = dashing = dashCooling = false;
  state = State::Playing;
}
void shoot(uint32_t now) {
  if (now - lastShot < 160) return;
  for (auto &s : shots) if (!s.active) {
    s = {playerX, playerY - 16, true}; lastShot = now;
    sound(1400, 35, now); return;
  }
}
void spawnEnemy() {
  for (auto &e : enemies) if (!e.active) {
    e = {(float)random(18, W - 18), -12.0f, true}; return;
  }
}
void updateGame(uint32_t now, bool dashPressed) {
  float dt = min((uint32_t)(now - lastFrame), (uint32_t)80) / 1000.0f;
  lastFrame = now;
  if (dashing && reached(now, dashUntil)) dashing = false;
  if (dashCooling && reached(now, dashReady)) dashCooling = false;
  if (invulnerable && now - lastHit >= 1200) invulnerable = false;
  if (dashPressed && !dashCooling) {
    dashing = dashCooling = true; dashUntil = now + 350; dashReady = now + 2500;
    sound(850, 100, now);
  }
  float speed = dashing ? 330.0f : 185.0f;
  playerX = constrain(playerX + axis(analogRead(JOY_X), centerX) * speed * dt, 12.0f, W - 12.0f);
  playerY = constrain(playerY + axis(analogRead(JOY_Y), centerY) * speed * dt, 30.0f, H - 14.0f);
  if (fire.down()) shoot(now);
  uint32_t spawnMs = max(350, 1000 - min(score * 12, 650));
  if (now - lastSpawn >= spawnMs) { spawnEnemy(); lastSpawn = now; }
  for (auto &s : shots) if (s.active) {
    s.y -= 360.0f * dt;
    if (s.y < 20) s.active = false;
  }
  for (auto &e : enemies) if (e.active) {
    e.y += (80.0f + min(score * 1.0f, 100.0f)) * dt;
    if (e.y > H + 15) { e.active = false; continue; }
    for (auto &s : shots) if (s.active && fabsf(s.x - e.x) < 13 && fabsf(s.y - e.y) < 14) {
      s.active = e.active = false; ++score; sound(2000, 45, now); break;
    }
    if (e.active && !invulnerable && fabsf(e.x - playerX) < 18 && fabsf(e.y - playerY) < 18) {
      e.active = false; --lives; lastHit = now; invulnerable = true;
      sound(220, 180, now);
      if (lives <= 0) state = State::GameOver;
    }
  }
}
void render() {
  char hud[64];
  snprintf(hud, sizeof(hud), "SCORE %d    LIVES %d    DASH %s", score, lives, dashCooling ? "WAIT" : "READY");
  for (int top = 0; top < H; top += STRIPE) {
    strip.fillSprite(BG);
    // Each stripe redraws the same scene with a vertical offset; sprites clip it.
    for (int i = 0; i < 35; ++i) {
      int x = (i * 83 + 17) % W, y = (i * 61 + 11) % H;
      strip.drawPixel(x, y - top, TFT_DARKGREY);
    }
    strip.setTextColor(TFT_WHITE, BG);
    if (state == State::Title) {
      strip.drawCentreString("SPACE SHOOTER", W / 2, 75 - top, 2);
      strip.drawCentreString("JOYSTICK: MOVE", W / 2, 125 - top, 1);
      strip.drawCentreString("A: FIRE   B OR STICK: DASH", W / 2, 145 - top, 1);
      strip.drawCentreString("C: START / PAUSE", W / 2, 165 - top, 1);
      strip.drawCentreString("PRESS C TO START", W / 2, 205 - top, 2);
    } else {
      strip.drawString(hud, 5, 5 - top, 1);
      for (auto &s : shots) if (s.active) strip.fillRect((int)s.x - 2, (int)s.y - 6 - top, 4, 12, TFT_YELLOW);
      for (auto &e : enemies) if (e.active) {
        int x = (int)e.x, y = (int)e.y - top;
        strip.fillTriangle(x, y + 11, x - 12, y - 9, x + 12, y - 9, TFT_RED);
        strip.fillCircle(x, y - 2, 3, TFT_ORANGE);
      }
      if (!invulnerable || (millis() / 120) % 2) {
        int x = (int)playerX, y = (int)playerY - top;
        strip.fillTriangle(x, y - 14, x - 12, y + 10, x + 12, y + 10, dashing ? TFT_CYAN : TFT_GREEN);
        strip.fillRect(x - 2, y, 4, 7, TFT_WHITE);
      }
      if (state == State::Paused) strip.drawCentreString("PAUSED - PRESS C", W / 2, 145 - top, 2);
      if (state == State::GameOver) {
        strip.drawCentreString("GAME OVER", W / 2, 130 - top, 2);
        strip.drawCentreString("PRESS C TO RESTART", W / 2, 160 - top, 2);
      }
    }
    strip.pushSprite(0, top);
  }
}
void setup() {
  fire.begin(); dash.begin(); start.begin(); stick.begin();
  analogReadResolution(12);
  // Keep the stick centered while powering on.
  long sx = 0, sy = 0;
  for (int i = 0; i < 32; ++i) { sx += analogRead(JOY_X); sy += analogRead(JOY_Y); delay(4); }
  centerX = sx / 32; centerY = sy / 32;
  ledcSetup(0, 2000, 8); ledcAttachPin(BUZZER, 0); ledcWriteTone(0, 0);
  randomSeed(esp_random());
  tft.init(); tft.setRotation(1); tft.fillScreen(BG);
  strip.setColorDepth(16);
  if (!strip.createSprite(W, STRIPE)) {
    tft.setTextColor(TFT_WHITE, BG); tft.drawString("Sprite allocation failed", 10, 10, 2);
    while (true) delay(1000);
  }
  lastFrame = millis();
}
void loop() {
  uint32_t now = millis();
  fire.update(now); bool d = dash.update(now); bool c = start.update(now); bool j = stick.update(now);
  if (soundUntil && reached(now, soundUntil)) { ledcWriteTone(0, 0); soundUntil = 0; }
  if (c) {
    if (state == State::Title || state == State::GameOver) resetGame(now);
    else if (state == State::Playing) { state = State::Paused; ledcWriteTone(0, 0); soundUntil = 0; }
    else { state = State::Playing; lastFrame = now; }
  }
  if (state == State::Playing) updateGame(now, d || j);
  static uint32_t lastRender = 0;
  if (now - lastRender >= 50) { lastRender = now; render(); }
  delay(1);
}
