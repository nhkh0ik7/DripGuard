# DripGuard — Low-Cost Automated IV Infusion Monitoring System

**DripGuard** is a low-cost, non-contact intravenous (IV) drop-rate monitor built with off-the-shelf components for gravity-fed infusion sets. It samples the analog output (`AO`) of a photodiode/LM393 receiver across the drip chamber at **333 Hz** (`3 ms` interval) on an **ATmega328P (Arduino Uno R3)**, applies baseline self-calibration, a 3-point moving-average filter, adaptive hysteresis, and a `300 ms` refractory lockout to compute real-time drip rate (`drops/min`), cumulative drop count, and priority-ordered local alarms.

> **Course Project:** ET2041E — Electronic Components | Class `176181` | Group `46`  
> **Institution:** School of Electrical and Electronic Engineering, Hanoi University of Science and Technology (HUST)  
> **Disclaimer:** DripGuard is an academic research prototype and is **not** a certified medical device.

---

## Key Features

- **Non-Contact Optical Sensing:** 650 nm KY-008 laser module paired with a photodiode + LM393 receiver mounted externally in a light-shielding clip-on foam chassis (~25 mm below the drip orifice).
- **Software-Configurable DSP Pipeline:** Samples receiver **AO** via 10-bit ADC instead of using the fixed LM393 digital comparator (`DO`), enabling:
  - **Baseline Self-Calibration:** 1,000 samples over `3 s` to compute ambient mean `μ_b` and adaptive hysteresis thresholds (`θ_H`, `θ_L`).
  - **3-Point Moving-Average Filter:** Suppresses 100 Hz mains lighting flicker.
  - **300 ms Refractory Window:** Rejects drop tails and splashes (max measurable rate `200 drops/min`).
  - **5-Interval Sliding Window:** Smooths drop-to-drop jitter using `millis()` timestamps.
- **Reliability & Power Saving:**
  - Non-blocking `millis()` scheduling with `2 s` hardware watchdog (`WDTO_2S`).
  - External interrupt push button (`INT1` / `D3`) with `500 ms` debounce for on-demand re-calibration.
  - Automatic `IDLE` power-saving mode if `EMPTY!` persists over `60 s` (laser and LCD backlight off while buzzer remains active until acknowledged).

---

## Hardware & Pinout (Arduino Uno R3)

| Component | Arduino Pin | Notes |
| :--- | :--- | :--- |
| **Photodiode + LM393 (`AO`)** | `A0` | 10-bit ADC polling at 333 Hz (`DO` unused) |
| **KY-008 Laser (650 nm)** | `D4` | Powered only in `CALIB` and `RUN` modes (with `100 Ω` series resistor if fitted) |
| **Piezo Buzzer** | `D2` | Priority-coded audible alerts |
| **Push Button (Calibration)** | `D3` (`INT1`) | `INPUT_PULLUP`, active `LOW` (`FALLING` ISR) |
| **16×2 LCD + I2C Adapter** | `A4` (`SDA`), `A5` (`SCL`) | I2C address `0x27`, refreshed every `500 ms` |
| **Power Supply** | `5V`, `GND` | Shared regulated 5 V bus (USB / 5 V power bank) |

**Total Prototype BOM:** 425,000 VND (~17 USD).

---

## Getting Started (Arduino IDE)

### 1. Required Libraries
- `Wire.h` *(built-in)*
- `avr/wdt.h` *(built-in AVR libc)*
- **`LiquidCrystal_I2C`** *(install via Arduino IDE Library Manager; configured for `0x27`, `16x2`)*

### 2. Upload Firmware
1. Open `DripGuard.ino` in **Arduino IDE**.
2. Go to **Tools → Board** and select **Arduino Uno**.
3. Go to **Tools → Port** and select your Arduino COM port.
4. Click **Verify** and **Upload**.
5. *(Optional)* Open **Serial Monitor** at **`115200` baud** for debug output.

> **Firmware Variants Note:**  
> - **Standard Validation Firmware (`SAMPLE_INTERVAL = 3` ms / `333 Hz`):** Used for all bench accuracy and robustness benchmarks.  
> - **Power-Saving Variant (`SAMPLE_INTERVAL = 7` ms, `AUTO_IDLE_TIMEOUT = 60000` ms):** Reduces CPU load and turns off the laser/LCD backlight after `60 s` in `EMPTY!` state.

---

## Operating Modes & Alarm Priority

1. **Power On (`MODE_IDLE`):** Laser and LCD backlight remain off (`DripGuard Ready`).
2. **Calibrate (`MODE_CALIBRATING`):** Press the button (`D3`) with the drip chamber mounted and **no drop falling**. The system emits a `100 ms` confirmation beep and collects `1,000` baseline samples over `3 s`.
3. **Monitor (`MODE_RUNNING`):** LCD displays real-time rate `R` (`drops/min`), cumulative count `T`, and alarm status in strict descending priority:

| Priority | LCD Status | Trigger Condition | Buzzer Pattern | Meaning |
| :---: | :--- | :--- | :--- | :--- |
| **1** | `STREAM!` | Beam blocked continuously `> 1 s` | Continuous tone | Free-flow / valve jam |
| **2** | `EMPTY!` | No drop detected for `Δt > 10 s` | `0.5 s` toggle beep | Empty bag / full occlusion |
| **3** | `FAST!` | 5-drop mean interval `< 1.5 s` (`> 40 dpm`) & `Δt ≤ 2 s` | `0.1 s` rapid beep | Excessive drip rate |
| **4** | `NORMAL` | All other operating conditions | Off | Normal gravity infusion |

---

## Preliminary Bench Results

- **Counting Accuracy (E1, 120 fps video reference):** Across 6 stationary trials (`386` drops, `18–122 drops/min`), per-trial error ranged from `-3.6%` to `+2.8%` (mean `|ε_N| = 1.2%`, `≥ 6` total errors / `≥ 1.6%`, Wilson 95% CI: `0.7%–3.3%`).
- **Ambient Light Robustness (E2):** `61/61` drops counted accurately (`0.0%` error) under direct smartphone flashlight illumination (`555 → ~729 lux`) without recalibration.
- **Mechanical Shock (E3):** `92/96` drops counted (`-4.2%` pooled, mean `|ε_N| = 3.4%`) across 4 trials with firm IV-stand tapping.
- **Power Draw (PPK2 @ 5 V):** `57.3 mA` (`~0.29 W`) normal operation; `80.4 mA` (`~0.40 W`) worst-case with buzzer sounding continuously.

*Note: DripGuard measures and is validated in `drops/min` only; volumetric `mL/h` conversion accuracy remains unvalidated.*

---

## Authors (Group 46 — Class 176181)

- **Nguyễn Hữu Khôi** (`202514759`) — Optical sensing, DSP firmware, 120 fps video validation
- **Nguyễn Vũ Minh** (`202514770`) — Hardware integration, chassis prototyping, PPK2 & BOM profiling
- **Instructor:** Hoàng Quang Huy
