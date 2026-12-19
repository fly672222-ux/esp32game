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
enum class Game { Shooter, Snake, Breakout };
Game selectedGame = Game::Shooter;
float playerX = 240, playerY = 260;
int centerX = 2048, centerY = 2048, lives = 3, score = 0;
uint32_t lastFrame = 0, lastShot = 0, lastSpawn = 0, lastHit = 0;
uint32_t dashUntil = 0, dashReady = 0, soundUntil = 0;
bool invulnerable = false, dashing = false, dashCooling = false;

// 20 x 13 cells, each 16 pixels, centered on the 480 x 320 display.
constexpr int GRID_W = 20, GRID_H = 13, CELL = 16;
constexpr int GRID_X = 80, GRID_Y = 56, GRID_SIZE = GRID_W * GRID_H;
struct Cell { int8_t x, y; };
Cell snake[GRID_SIZE], food;
int snakeLength = 0, dx = 1, dy = 0;
uint32_t snakeStepAt = 0;
bool snakeWon = false;

constexpr int BRICK_ROWS = 4, BRICK_COLS = 10;
constexpr int BRICK_X = 30, BRICK_Y = 46, BRICK_DX = 42, BRICK_DY = 20;
constexpr int BRICK_W = 38, BRICK_H = 16, PADDLE_Y = 286, PADDLE_W = 72;
constexpr int BALL_R = 5;
bool bricks[BRICK_ROWS][BRICK_COLS];
int bricksLeft = 0;
float paddleX = W / 2, ballX = W / 2, ballY = PADDLE_Y - BALL_R - 1;
float ballVx = 100, ballVy = -180;
uint32_t ballLaunchAt = 0;
bool breakoutWon = false;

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
bool occupied(int x, int y, int count) {
  for (int i = 0; i < count; ++i)
    if (snake[i].x == x && snake[i].y == y) return true;
  return false;
}
void placeFood() {
  // Select uniformly from free cells without an unbounded retry loop.
  int target = random(GRID_SIZE - snakeLength);
  for (int y = 0; y < GRID_H; ++y) for (int x = 0; x < GRID_W; ++x) {
    if (!occupied(x, y, snakeLength) && target-- == 0) {
      food = {(int8_t)x, (int8_t)y}; return;
    }
  }
}
void resetSnake(uint32_t now) {
  snakeLength = 3; dx = 1; dy = 0; score = 0; snakeWon = false;
  snake[0] = {10, 6}; snake[1] = {9, 6}; snake[2] = {8, 6};
  placeFood(); snakeStepAt = now; state = State::Playing;
}
void updateSnake(uint32_t now) {
  if (now - snakeStepAt < 160) return;
  snakeStepAt = now;
  float x = axis(analogRead(JOY_X), centerX), y = axis(analogRead(JOY_Y), centerY);
  // Accept at most one turn per movement so a quick double turn cannot reverse.
  if (fabsf(x) >= fabsf(y) && x != 0 && dx == 0) { dx = x > 0 ? 1 : -1; dy = 0; }
  else if (fabsf(y) > fabsf(x) && y != 0 && dy == 0) { dy = y > 0 ? 1 : -1; dx = 0; }
  int nx = snake[0].x + dx, ny = snake[0].y + dy;
  bool grows = nx == food.x && ny == food.y;
  if (nx < 0 || nx >= GRID_W || ny < 0 || ny >= GRID_H ||
      occupied(nx, ny, snakeLength - (grows ? 0 : 1))) {
    state = State::GameOver; sound(220, 180, now); return;
  }
  if (grows) ++snakeLength;
  for (int i = snakeLength - 1; i > 0; --i) snake[i] = snake[i - 1];
  snake[0] = {(int8_t)nx, (int8_t)ny};
  if (grows) {
    ++score; sound(1500, 70, now);
    if (snakeLength == GRID_SIZE) { snakeWon = true; state = State::GameOver; }
    else placeFood();
  }
}
void resetBall(uint32_t now) {
  ballX = paddleX; ballY = PADDLE_Y - BALL_R - 1;
  ballVx = random(2) ? 100.0f : -100.0f; ballVy = -180.0f;
  ballLaunchAt = now + 1000;
}
void resetBreakout(uint32_t now) {
  for (int row = 0; row < BRICK_ROWS; ++row)
    for (int col = 0; col < BRICK_COLS; ++col) bricks[row][col] = true;
  bricksLeft = BRICK_ROWS * BRICK_COLS;
  paddleX = W / 2; score = 0; lives = 3; breakoutWon = false;
  lastFrame = now; resetBall(now); state = State::Playing;
}
void updateBreakout(uint32_t now) {
  float dt = min((uint32_t)(now - lastFrame), (uint32_t)80) / 1000.0f;
  lastFrame = now;
  paddleX = constrain(paddleX + axis(analogRead(JOY_X), centerX) * 280.0f * dt,
                      PADDLE_W / 2.0f, W - PADDLE_W / 2.0f);
  if (!reached(now, ballLaunchAt)) { ballX = paddleX; return; }
  float previousX = ballX, previousY = ballY;
  ballX += ballVx * dt; ballY += ballVy * dt;
  if (ballX < BALL_R) { ballX = BALL_R; ballVx = fabsf(ballVx); }
  if (ballX > W - BALL_R) { ballX = W - BALL_R; ballVx = -fabsf(ballVx); }
  if (ballY < 25 + BALL_R) { ballY = 25 + BALL_R; ballVy = fabsf(ballVy); }
  if (ballVy > 0 && previousY + BALL_R <= PADDLE_Y && ballY + BALL_R >= PADDLE_Y &&
      ballX + BALL_R >= paddleX - PADDLE_W / 2 && ballX - BALL_R <= paddleX + PADDLE_W / 2) {
    ballY = PADDLE_Y - BALL_R;
    float hit = constrain((ballX - paddleX) / (PADDLE_W / 2.0f), -1.0f, 1.0f);
    ballVx = hit * 170.0f; ballVy = -190.0f;
    sound(900, 35, now);
  }
  if (ballY - BALL_R > H) {
    --lives; sound(220, 160, now);
    if (lives == 0) state = State::GameOver;
    else resetBall(now);
    return;
  }
  for (int row = 0; row < BRICK_ROWS; ++row) {
    for (int col = 0; col < BRICK_COLS; ++col) {
      if (!bricks[row][col]) continue;
      int bx = BRICK_X + col * BRICK_DX, by = BRICK_Y + row * BRICK_DY;
      if (ballX + BALL_R < bx || ballX - BALL_R > bx + BRICK_W ||
          ballY + BALL_R < by || ballY - BALL_R > by + BRICK_H) continue;
      bricks[row][col] = false; --bricksLeft; ++score;
      if (previousY + BALL_R <= by) { ballY = by - BALL_R; ballVy = -fabsf(ballVy); }
      else if (previousY - BALL_R >= by + BRICK_H) { ballY = by + BRICK_H + BALL_R; ballVy = fabsf(ballVy); }
      else if (previousX < bx) { ballX = bx - BALL_R; ballVx = -fabsf(ballVx); }
      else { ballX = bx + BRICK_W + BALL_R; ballVx = fabsf(ballVx); }
      sound(1500, 45, now);
      if (bricksLeft == 0) { breakoutWon = true; state = State::GameOver; }
      return; // At most one brick per frame.
    }
  }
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
      strip.drawCentreString("SELECT GAME", W / 2, 45 - top, 2);
      strip.drawCentreString(selectedGame == Game::Shooter ? "> SPACE SHOOTER <" : "SPACE SHOOTER", W / 2, 88 - top, 2);
      strip.drawCentreString(selectedGame == Game::Snake ? "> SNAKE <" : "SNAKE", W / 2, 123 - top, 2);
      strip.drawCentreString(selectedGame == Game::Breakout ? "> BREAKOUT <" : "BREAKOUT", W / 2, 158 - top, 2);
      strip.drawCentreString("B: SWITCH   C: START", W / 2, 215 - top, 2);
      strip.drawCentreString("STICK: MOVE   C: PAUSE", W / 2, 245 - top, 1);
    } else if (selectedGame == Game::Snake) {
      char snakeHud[40];
      snprintf(snakeHud, sizeof(snakeHud), "SNAKE    SCORE %d", score);
      strip.drawString(snakeHud, 5, 5 - top, 1);
      strip.drawRect(GRID_X - 1, GRID_Y - 1 - top, GRID_W * CELL + 2, GRID_H * CELL + 2, TFT_WHITE);
      strip.fillRect(GRID_X + food.x * CELL + 3, GRID_Y + food.y * CELL + 3 - top, CELL - 6, CELL - 6, TFT_RED);
      for (int i = 0; i < snakeLength; ++i)
        strip.fillRect(GRID_X + snake[i].x * CELL + 1, GRID_Y + snake[i].y * CELL + 1 - top,
                       CELL - 2, CELL - 2, i == 0 ? TFT_CYAN : TFT_GREEN);
      if (state == State::Paused || state == State::GameOver) {
        strip.fillRect(115, 125 - top, 250, 65, BG);
        if (state == State::Paused) strip.drawCentreString("PAUSED - PRESS C", W / 2, 145 - top, 2);
        else {
          strip.drawCentreString(snakeWon ? "YOU WIN!" : "GAME OVER", W / 2, 130 - top, 2);
          strip.drawCentreString("C: RETRY   B: MENU", W / 2, 160 - top, 2);
        }
      }
    } else if (selectedGame == Game::Breakout) {
      char breakoutHud[48];
      snprintf(breakoutHud, sizeof(breakoutHud), "BREAKOUT   SCORE %d   LIVES %d", score, lives);
      strip.drawString(breakoutHud, 5, 5 - top, 1);
      const uint16_t colors[BRICK_ROWS] = {TFT_RED, TFT_ORANGE, TFT_YELLOW, TFT_CYAN};
      for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
          if (bricks[row][col]) strip.fillRect(BRICK_X + col * BRICK_DX, BRICK_Y + row * BRICK_DY - top,
                                               BRICK_W, BRICK_H, colors[row]);
      strip.fillRect((int)paddleX - PADDLE_W / 2, PADDLE_Y - top, PADDLE_W, 8, TFT_GREEN);
      strip.fillCircle((int)ballX, (int)ballY - top, BALL_R, TFT_WHITE);
      if (state == State::Paused || state == State::GameOver) {
        strip.fillRect(115, 160 - top, 250, 65, BG);
        if (state == State::Paused) strip.drawCentreString("PAUSED - PRESS C", W / 2, 180 - top, 2);
        else {
          strip.drawCentreString(breakoutWon ? "YOU WIN!" : "GAME OVER", W / 2, 165 - top, 2);
          strip.drawCentreString("C: RETRY   B: MENU", W / 2, 195 - top, 2);
        }
      }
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
        strip.drawCentreString("C: RETRY   B: MENU", W / 2, 160 - top, 2);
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
  if (d && state == State::Title) {
    if (selectedGame == Game::Shooter) selectedGame = Game::Snake;
    else if (selectedGame == Game::Snake) selectedGame = Game::Breakout;
    else selectedGame = Game::Shooter;
  }
  else if (d && state == State::GameOver) {
    state = State::Title; ledcWriteTone(0, 0); soundUntil = 0;
  }
  if (c) {
    if (state == State::Title || state == State::GameOver) {
      if (selectedGame == Game::Snake) resetSnake(now);
      else if (selectedGame == Game::Breakout) resetBreakout(now);
      else resetGame(now);
    }
    else if (state == State::Playing) { state = State::Paused; ledcWriteTone(0, 0); soundUntil = 0; }
    else { state = State::Playing; lastFrame = snakeStepAt = now; }
  }
  if (state == State::Playing) {
    if (selectedGame == Game::Snake) updateSnake(now);
    else if (selectedGame == Game::Breakout) updateBreakout(now);
    else updateGame(now, d || j);
  }
  static uint32_t lastRender = 0;
  if (now - lastRender >= 50) { lastRender = now; render(); }
  delay(1);
}
