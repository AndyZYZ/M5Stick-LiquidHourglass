# M5Stick-LiquidHourglass

A liquid hourglass simulation for the **M5StickC Plus** (ESP32, 135x240 TFT). Water particles flow through a glass hourglass shape with realistic liquid physics and full rotational gravity.

![M5StickC Plus](https://static-cdn.m5stack.com/resource/docs/products/core/StickCPlus/StickCPlus_01.webp)

## Features

- **Water simulation** -- Cellular automaton with liquid physics (fall, slide, horizontal spread)
- **8-direction gravity** -- Tilt the device in any direction and water follows; smoothed IMU with 300ms debounce
- **25-minute timer** -- Neck gate throttles flow so a full drain takes exactly 25 minutes
- **Battery view** -- Press Button B to show battery percentage for 3 seconds
- **Charging animation** -- Auto-displays battery with pulsing lightning bolt and scan line when plugged in
- **Power management** -- Hold M5 button 3s to power off; auto power-off after 26 min of inactivity
- **Visual polish** -- Blue water with animated shimmer, glass walls with highlight/shadow

## Controls

| Input | Action |
|---|---|
| Tilt device | Water flows in the direction of gravity (8 directions) |
| Button A | Full reset -- refills hourglass, resets timer, gravity to default |
| Button B | Show battery percentage for 3 seconds |
| M5 button (hold 3s) | Power off |

## Hardware

- **M5StickC Plus** (ESP32-PICO-D4, 135x240 ST7789 TFT, MPU6886 IMU)
- No additional hardware required

## Dependencies

- [M5Unified](https://github.com/m5stack/M5Unified) (includes M5GFX)

Install via Arduino Library Manager or PlatformIO.

## Build & Flash

1. Open `LiquidHourglass.ino` in Arduino IDE
2. Select board: **M5StickC Plus** (or ESP32 Pico Kit with correct partition)
3. Install **M5Unified** library
4. Upload to device via USB-C

## How It Works

The display is divided into a 67x120 cell grid (2 pixels per cell). An hourglass shape is defined by a quadratic half-width function that narrows to a 3.5-cell neck at the centre.

Each frame, the cellular automaton processes every water particle with three movement priorities:
1. **Primary fall** -- move in the gravity direction `(gdx, gdy)`
2. **Slide** -- diagonal alternatives when primary is blocked
3. **Spread** -- perpendicular movement for liquid behaviour

The IMU accelerometer is smoothed with an exponential moving average and quantised into one of 8 compass directions (or gravity-down as default when flat).

A neck gate at the hourglass waist allows only one particle through per ~1095ms interval, calibrated from the total particle count to achieve exactly 25 minutes for a full drain.

## License

MIT
