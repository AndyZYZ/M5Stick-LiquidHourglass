// LiquidHourglass.ino
// Water hourglass for M5StickCPlus (135 × 240 display)
//
// Controls
//   Flip device upside-down  →  reverses gravity (water flows back up)
//   Button A                 →  manual flip
//
// Timer: one full drain takes exactly 25 minutes.
// Libraries: M5Unified (includes M5GFX / M5Canvas)

#include <M5Unified.h>

// ── Grid & sprite ─────────────────────────────────────────────────────────────
static const int CELL = 2;          // pixels per simulation cell

static int GW, GH, CX, CY, neckHW;
static uint8_t *grid = nullptr;     // 0 = empty, 1 = water

static M5Canvas canvas(&M5.Display);

// ── Physics / timer state ─────────────────────────────────────────────────────
static int      gdx            = 0;   // gravity X: -1 / 0 / +1
static int      gdy            = 1;   // gravity Y: -1 / 0 / +1
static uint32_t lastFlipMs     = 0;
static uint32_t neckNextMs     = 0;   // earliest time the next drop may pass the neck
static uint32_t neckInterval   = 0;   // ms between successive drops through the neck
static uint32_t lastActivityMs  = 0;   // last user-input timestamp for auto power-off
static uint32_t battViewUntilMs = 0;   // non-zero = battery screen visible until this time
static bool     chargingView   = false; // true = stay on battery screen while charging
static bool     wasCharging    = false; // previous charging state for edge detection


// ── Hourglass geometry ────────────────────────────────────────────────────────
static int hwAt(int gy)
{
  const float NECK = 3.5f;
  const float EDGE = 30.0f;
  float t = fabsf((float)(gy - CY) / (float)CY);
  return max(2, (int)(NECK + (EDGE - NECK) * t * t));
}

static inline bool inside(int x, int y)
{
  if ((unsigned)y >= (unsigned)GH || (unsigned)x >= (unsigned)GW) return false;
  return abs(x - CX) < hwAt(y);
}

static inline uint8_t &cell(int x, int y) { return grid[y * GW + x]; }

// ── Grid init ──────────────────────────────────────────────────────────────────
static void initGrid()
{
  memset(grid, 0, (size_t)GW * GH);
  for (int y = 2; y < CY - 1; y++)
    for (int x = 0; x < GW; x++)
      if (inside(x, y)) cell(x, y) = 1;
}

// ── Neck gate helper ──────────────────────────────────────────────────────────
// 1-cell-thin gate at the hourglass waist. neckHW is precomputed in setup().
static inline bool inNeckZone(int x, int y)
{
  if (gdy != 0 && y == CY && abs(x - CX) < neckHW) return true;
  if (gdx != 0 && x == CX && abs(y - CY) < neckHW) return true;
  return false;
}

// ── Water physics (8-direction gravity) ───────────────────────────────────────
// Priority: 1) primary (gdx,gdy)  2) slide A/B  3) spread (perpendicular)
// Neck gate: only one particle may exit the neck zone per neckInterval ms.
static void updateSim()
{
  // ── Derive movement vectors from gravity direction ─────────────────────────
  // slide: two alternatives when primary is blocked
  // spread: perpendicular to gravity (water behaviour)
  int s1x, s1y, s2x, s2y, spx, spy;

  if (gdx != 0 && gdy != 0) {
    // Diagonal gravity → slides along each axis
    s1x = gdx; s1y = 0;
    s2x = 0;   s2y = gdy;
    // Spread perpendicular to diagonal
    spx = -gdy; spy = gdx;
  } else {
    // Cardinal gravity → slides are diagonal in gravity direction
    if (gdx != 0) {
      // Horizontal gravity
      s1x = gdx; s1y =  1;
      s2x = gdx; s2y = -1;
      spx = 0;   spy =  1;  // spread along Y
    } else {
      // Vertical gravity
      s1x =  1; s1y = gdy;
      s2x = -1; s2y = gdy;
      spx =  1; spy = 0;    // spread along X
    }
  }

  // ── Scan order: process cells furthest in gravity direction first ──────────
  int y0, y1, ys;
  if (gdy > 0)      { y0 = GH - 2; y1 = -1; ys = -1; }
  else if (gdy < 0) { y0 = 1;      y1 = GH; ys =  1; }
  else              { y0 = GH - 2; y1 = -1; ys = -1; } // gdy==0: default bottom-up

  uint32_t now      = millis();
  bool     neckOpen = (now >= neckNextMs);

  for (int y = y0; y != y1; y += ys)
  {
    int xs, x0, xe;
    if (gdx > 0)      { xs = -1; x0 = GW - 2; xe = 0; }
    else if (gdx < 0) { xs =  1; x0 = 1;      xe = GW - 1; }
    else               { xs = (y & 1) ? 1 : -1; x0 = (xs > 0) ? 1 : GW - 2; xe = (xs > 0) ? GW - 1 : 0; }

    for (int x = x0; x != xe; x += xs)
    {
      if (cell(x, y) != 1) continue;

      int px = x + gdx, py = y + gdy;

      // ── Primary direction blocked by wall → spread ────────────────────────
      if (!inside(px, py))
      {
        int r = random(2) ? 1 : -1;
        int ax = x + spx * r, ay = y + spy * r;
        int bx = x - spx * r, by = y - spy * r;
        if      (inside(ax, ay) && cell(ax, ay) == 0) { cell(x, y) = 0; cell(ax, ay) = 1; }
        else if (inside(bx, by) && cell(bx, by) == 0) { cell(x, y) = 0; cell(bx, by) = 1; }
        continue;
      }

      // ── Neck gate ─────────────────────────────────────────────────────────
      if (inNeckZone(x, y) && !neckOpen) continue;

      // ── Try primary fall (gdx, gdy) ───────────────────────────────────────
      if (cell(px, py) == 0)
      {
        cell(x, y) = 0; cell(px, py) = 1;
        if (inNeckZone(x, y)) { neckOpen = false; neckNextMs = now + neckInterval; }
      }
      else
      {
        // ── Try slide A / slide B (randomised order) ────────────────────────
        bool tryA = random(2);
        int a1x = x + (tryA ? s1x : s2x), a1y = y + (tryA ? s1y : s2y);
        int a2x = x + (tryA ? s2x : s1x), a2y = y + (tryA ? s2y : s1y);

        if (inside(a1x, a1y) && cell(a1x, a1y) == 0)
        {
          cell(x, y) = 0; cell(a1x, a1y) = 1;
          if (inNeckZone(x, y)) { neckOpen = false; neckNextMs = now + neckInterval; }
        }
        else if (inside(a2x, a2y) && cell(a2x, a2y) == 0)
        {
          cell(x, y) = 0; cell(a2x, a2y) = 1;
          if (inNeckZone(x, y)) { neckOpen = false; neckNextMs = now + neckInterval; }
        }
        else
        {
          // ── Fully blocked → spread perpendicular (water behaviour) ────────
          int r = random(2) ? 1 : -1;
          int ax = x + spx * r, ay = y + spy * r;
          int bx = x - spx * r, by = y - spy * r;
          if      (inside(ax, ay) && cell(ax, ay) == 0) { cell(x, y) = 0; cell(ax, ay) = 1; }
          else if (inside(bx, by) && cell(bx, by) == 0) { cell(x, y) = 0; cell(bx, by) = 1; }
        }
      }
    }
  }
}

// ── Colour helpers ────────────────────────────────────────────────────────────
static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Blue water with animated shimmer
static inline uint16_t waterColor(int x, int y)
{
  uint8_t v = (uint8_t)((x * 7u ^ y * 13u) + (x * 3u ^ y * 17u)) & 0x1Fu;
  // ~4% of cells get a bright sparkle that shifts over time
  bool sparkle = ((((uint8_t)(x * 11u + y * 7u)) ^ (uint8_t)(millis() >> 7)) < 10);
  if (sparkle) return rgb(90, 180, 245);
  return rgb((uint8_t)(10 + (v >> 3)),
             (uint8_t)(65 + v),
             (uint8_t)(165 + (v >> 1)));
}

// Glass wall: cool blue-white, brightness varies along height
static inline uint16_t glassColor(int y)
{
  uint8_t b = (uint8_t)(160 + (int)(44.0f * sinf((float)y * 3.14159f / GH)));
  return rgb(b, b, (uint8_t)min(255, (int)b + 70));
}

// ── Render ────────────────────────────────────────────────────────────────────
static void drawFrame()
{
  canvas.fillScreen(rgb(8, 8, 24));

  // Interior background (slightly lighter)
  for (int y = 0; y < GH; y++)
  {
    int hw = hwAt(y);
    int ix = (CX - hw + 1) * CELL, iw = (hw * 2 - 2) * CELL;
    if (iw > 0) canvas.fillRect(ix, y * CELL, iw, CELL, rgb(15, 15, 38));
  }

  // Water particles
  for (int y = 0; y < GH; y++)
    for (int x = 0; x < GW; x++)
      if (cell(x, y) == 1)
        canvas.fillRect(x * CELL, y * CELL, CELL, CELL, waterColor(x, y));

  // Glass walls: outer edge + inner highlight
  const uint16_t hiColor = rgb(210, 225, 255);
  for (int y = 0; y < GH; y++)
  {
    int hw = hwAt(y), py = y * CELL;
    int lWall = (CX - hw) * CELL, rWall = (CX + hw) * CELL;
    uint16_t gc = glassColor(y);
    for (int c = 0; c < CELL; c++)
    {
      canvas.drawPixel(lWall,          py + c, gc);
      canvas.drawPixel(lWall + CELL-1, py + c, hiColor);
      canvas.drawPixel(rWall,          py + c, hiColor);
      canvas.drawPixel(rWall + CELL-1, py + c, gc);
    }
  }

  // Top & bottom caps
  auto drawCap = [&](int capY) {
    int hw = hwAt(capY);
    int px = (CX - hw) * CELL, pw = (hw * 2 + 1) * CELL, py = capY * CELL;
    uint16_t gc = glassColor(capY);
    for (int c = 0; c < CELL; c++) canvas.drawFastHLine(px, py + c, pw, gc);
  };
  drawCap(0);
  drawCap(GH - 1);

  canvas.pushSprite(0, 0);
}

// ── Battery screen ────────────────────────────────────────────────────────────
static void drawBattery()
{
  int32_t level    = M5.Power.getBatteryLevel();   // 0–100
  bool    charging = (M5.Power.isCharging() == 1);

  canvas.fillScreen(rgb(8, 8, 24));

  // ── Battery icon ──────────────────────────────────────────────────────────
  const int W = 52, H = 90;
  const int ix = (M5.Display.width()  - W) / 2;
  const int iy = (M5.Display.height() - H) / 2 - 20;

  // Cap
  const int capW = 16, capH = 6;
  canvas.fillRect(ix + (W - capW) / 2, iy - capH, capW, capH, rgb(160, 170, 200));

  // Outline
  canvas.drawRect(ix, iy, W, H, rgb(160, 170, 200));

  // Fill bar — always green while charging, otherwise colour by level
  uint16_t fillCol = charging          ? rgb(40, 200, 80)
                   : (level >= 50)     ? rgb(40, 200, 80)
                   : (level >= 20)     ? rgb(230, 160, 0)
                                       : rgb(220, 40, 40);
  int fillH = max(0, (int)((H - 4) * level / 100));
  if (fillH > 0)
    canvas.fillRect(ix + 2, iy + H - 2 - fillH, W - 4, fillH, fillCol);

  // ── Charging animation ────────────────────────────────────────────────────
  if (charging)
  {
    // Scan line sweeping upward through the fill bar
    if (fillH > 0)
    {
      int scan = (int)(millis() / 25) % (fillH + 20);
      if (scan < fillH)
        canvas.drawFastHLine(ix + 2, iy + H - 2 - scan, W - 4, rgb(160, 255, 160));
    }

    // Pulsing lightning bolt (two triangles + bridge)
    float phase  = (sinf((float)millis() * 0.004f) + 1.0f) * 0.5f;  // 0–1
    uint8_t br   = (uint8_t)(180 + 75 * phase);
    uint16_t boltCol = rgb(br, br, (uint8_t)(br >> 1));  // warm yellow-white
    int bx = ix + W / 2, by = iy + H / 2;
    canvas.fillTriangle(bx - 2, by - 16, bx + 10, by - 16, bx - 2, by,     boltCol); // upper
    canvas.fillTriangle(bx + 2, by + 16, bx - 10, by + 16, bx + 2, by,     boltCol); // lower
    canvas.fillRect    (bx - 3, by - 2,  6,        4,                        boltCol); // bridge
  }

  // ── Percentage text ───────────────────────────────────────────────────────
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(rgb(230, 235, 255));
  canvas.setFont(&fonts::Font4);
  canvas.drawString((String(level) + "%").c_str(),
                    M5.Display.width() / 2, iy + H + 22);

  // ── Status label ──────────────────────────────────────────────────────────
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(rgb(130, 140, 180));
  canvas.drawString(charging ? "CHARGING" : "BATTERY",
                    M5.Display.width() / 2, iy + H + 44);

  canvas.pushSprite(0, 0);
}

// ── Arduino entry points ──────────────────────────────────────────────────────
void setup()
{
  auto cfg = M5.config();
  M5.begin(cfg);

  if (M5.Display.width() > M5.Display.height())
    M5.Display.setRotation(M5.Display.getRotation() ^ 1);

  GW = M5.Display.width()  / CELL;   // 67
  GH = M5.Display.height() / CELL;   // 120
  CX = GW / 2;                        // 33
  CY = GH / 2;                        // 60
  neckHW = hwAt(CY) + 1;              // precomputed for neck gate

  grid = new uint8_t[(size_t)GW * GH]();
  canvas.setColorDepth(16);
  canvas.createSprite(M5.Display.width(), M5.Display.height());

  initGrid();

  // Count particles; set neck gate so full drain takes exactly 25 minutes.
  int total = 0;
  for (int i = 0; i < GW * GH; i++) if (grid[i] == 1) total++;
  neckInterval = (25UL * 60UL * 1000UL) / (uint32_t)total;  // ≈ 1 drop/sec

  M5.BtnPWR.setHoldThresh(2500);  // ~3 s felt (AXP192 adds ~20% internally)
  lastActivityMs = millis();
}

void loop()
{
  M5.update();

  // Power button: hold ~3 s to shut down; press power button to turn back on
  if (M5.BtnPWR.wasHold()) M5.Power.powerOff();

  // Charging detection: auto-show/hide battery view when cable is plugged in/out
  {
    bool nowCharging = (M5.Power.isCharging() == 1);
    if (nowCharging && !wasCharging) { chargingView = true;  lastActivityMs = millis(); }
    if (!nowCharging && wasCharging)   chargingView = false;
    if (nowCharging)                   lastActivityMs = millis(); // prevent auto-off while charging
    wasCharging = nowCharging;
  }

  // IMU: detect gravity direction (8 directions) + movement activity
  if (M5.Imu.update())
  {
    auto imu = M5.Imu.getImuData();
    uint32_t now = millis();

    // Any significant movement (≥ 0.2 g delta) counts as user activity
    static float pax = 0, pay = 0, paz = 0;
    float dx = imu.accel.x - pax, dy = imu.accel.y - pay, dz = imu.accel.z - paz;
    if ((dx*dx + dy*dy + dz*dz) > 0.04f) lastActivityMs = now;
    pax = imu.accel.x; pay = imu.accel.y; paz = imu.accel.z;

    // Smoothed accelerometer → 8-direction quantisation
    static float smx = 0, smy = 0;
    smx = smx * 0.8f + imu.accel.x * 0.2f;
    smy = smy * 0.8f + imu.accel.y * 0.2f;

    const float T = 0.35f;
    int nx = (smx >  T) ? -1 : (smx < -T) ? 1 : 0;  // screen X vs accel sign
    int ny = (smy >  T) ?  1 : (smy < -T) ? -1 : 0;
    if (nx == 0 && ny == 0) ny = 1;  // default: gravity down

    if ((nx != gdx || ny != gdy) && now - lastFlipMs > 300)
    {
      gdx            = nx;
      gdy            = ny;
      lastFlipMs     = now;
      neckNextMs     = 0;
      lastActivityMs = now;
    }
  }

  // Button B: show battery screen for 3 s
  if (M5.BtnB.wasPressed())
  {
    battViewUntilMs = millis() + 3000;
    lastActivityMs  = millis();
  }

  // Button A: full reset — refill water to top half and restart timer
  if (M5.BtnA.wasPressed())
  {
    gdx            = 0;        // gravity straight down
    gdy            = 1;
    lastFlipMs     = millis();
    neckNextMs     = 0;
    lastActivityMs = millis();
    initGrid();                // refill top half with water
  }

  // Auto power-off after 26 minutes of no user input
  if (millis() - lastActivityMs > 26UL * 60UL * 1000UL) M5.Power.powerOff();

  updateSim();   // always runs regardless of what's on screen

  if (chargingView || (battViewUntilMs && millis() < battViewUntilMs))
    drawBattery();
  else {
    battViewUntilMs = 0;
    drawFrame();
  }
}
