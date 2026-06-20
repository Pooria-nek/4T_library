# 4T — 4-Channel NTC Temperature Subdevice Library (HDL Buspro-style)

Arduino-framework library (works with STM32duino / "STM32 Cores" board package)
for a 4-channel NTC-thermistor temperature input board that acts as a
**subdevice** on a shared RS485 bus, using HDL Buspro-style addressing
(Subnet ID / Device ID) and operation codes -- designed to share the same
bus as the `4R` (relay) and `4Z` (dry-contact input) libraries.

## Depends on BusproCore

Same as `4R` and `4Z`: this library depends on `BusproCore` for the frame
codec, transport (RS485 DE/RE, address filtering), and dispatch layer.
Install `BusproCore` alongside this library.

## ⚠️ Two separate things are unverified here -- don't conflate them

1. **Wire frame format and op-codes** (same caveat as 4R/4Z): lives in
   `BusproCore/src/BusproFrame.cpp`, marked `TODO_VERIFY_HDL`. This
   library's own op-codes (`TEMP_STATUS_PUSH`/`_REQUEST`/`_RESPONSE`,
   0x0051-0x0053) are placeholder numbers I picked to avoid colliding
   with 4R/4Z, not researched HDL values.

2. **NTC circuit constants** (specific to this library): `defaultNtcConfig()`
   in `src/NtcThermistor.h` uses common default values (10k NTC @ 25°C,
   Beta=3950, 10k fixed resistor, 3.3V/12-bit ADC) because exact datasheet
   values weren't available when this was built. **Even once the bus
   format is verified, the temperatures reported will be wrong if these
   constants don't match your actual sensor and resistor.** Update
   `NtcConfig` (or call `setNtcConfig()` per channel) once you have your
   sensor's real datasheet numbers and confirm your actual fixed-resistor
   value from the schematic.

These are independent failure modes: you can have correct bus framing
with wrong temperatures (bad NTC constants), or correct temperatures with
a bus the master can't decode (bad frame format). Fix them separately.

## NTC math: how it works

See `src/NtcThermistor.h` -- deliberately isolated from Arduino/bus code
so the conversion math (ADC raw -> resistance -> Celsius via the Beta
equation) can be tested with plain doubles, no hardware involved.

Circuit assumed ("NTC on top" -- **confirm this matches your schematic**):

```
3.3V (Vref) ---[ NTC ]---+---[ R_fixed ]--- GND
                          |
                        ADC pin
```

As temperature rises, NTC resistance falls, so the ADC reading **rises**.
If your board wires it the other way (fixed resistor on top, NTC to
ground), there's a commented alternative formula right in
`ntcResistanceFromAdc()` -- swap it in.

If Beta-equation accuracy isn't good enough across your full range
(Beta is a decent approximation near 25°C but drifts at the extremes),
the same file is a natural place to add a 3-coefficient Steinhart-Hart
conversion later without touching anything else.

## What this library does

- Samples 4 ADC channels each `poll()`, converts to Celsius via NTC math.
- Reports on the bus **both**:
  - **Periodically**, every `reportIntervalMs` regardless of change.
  - **Immediately**, when any channel's reading moves by at least
    `changeThresholdTenths` (tenths of a degree) since the last report.
- Wire encoding: tenths of a degree, **signed 16-bit**, per your
  confirmed convention (e.g. 235 = 23.5°C, -50 = -5.0°C).
- Responds to `TEMP_STATUS_REQUEST` with current readings for all 4
  channels (for master resync, same reasoning as 4Z's status request).

## Quick start

```cpp
#include <Temp4T.h>

const uint8_t adcPins[TEMP4T_CHANNEL_COUNT] = {PA0, PA1, PA2, PA3};

// VERIFY these against your actual sensor + resistor before trusting readings.
NtcConfig myConfig = defaultNtcConfig(); // 10k @ 25C, Beta=3950, 10k fixed

Temp4T temp4t(/*subnet=*/1, /*device=*/30, /*dePin=*/PA8, adcPins,
              myConfig, /*reportIntervalMs=*/30000, /*changeThresholdTenths=*/5);

void setup() {
    temp4t.begin(&Serial1, 9600);
}

void loop() {
    temp4t.poll(); // non-blocking; call frequently
}
```

## Running the desktop logic tests

```sh
g++ -std=c++17 -Wall -Wextra \
  -I test_stubs -I src -I ../BusproCore/src \
  ../BusproCore/src/BusproFrame.cpp ../BusproCore/src/BusproTransport.cpp \
  src/Temp4T.cpp test_stubs/test_main.cpp -o test_4t
./test_4t
```

Covers: NTC conversion accuracy (cross-checked against independently
verified math), periodic push firing on schedule even with zero
temperature change, an above-threshold change triggering an immediate
push (and a below-threshold change correctly NOT triggering one), status
request/response, and address filtering. This validates library logic +
NTC math only -- not real HDL wire compatibility, and not whether the
default NTC constants match your actual hardware.
