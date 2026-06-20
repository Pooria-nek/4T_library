/*
 * Basic4T.ino
 *
 * Example sketch for the 4T NTC temperature sensor subdevice library.
 *
 * Target: any Arduino-framework board, including STM32 via STM32duino.
 * Designed to share the same RS485 bus as 4R / 4Z subdevices -- each
 * device just needs a unique Subnet ID + Device ID pair.
 *
 * Wiring assumed below (CHANGE TO MATCH YOUR BOARD):
 *   - Serial1 wired to the same RS485 transceiver/bus as other subdevices.
 *   - PA8 drives the transceiver's combined DE/RE pin.
 *   - PA0..PA3 are ADC-capable pins, each reading a voltage divider:
 *       3.3V -> [NTC thermistor] -> (ADC pin) -> [10k fixed resistor] -> GND
 *
 * !!! REMINDER !!!
 * The wire frame format lives in BusproCore and is a PLACEHOLDER pending
 * verification against real captured HDL Buspro traffic -- see
 * BusproCore's README. The TEMP_STATUS_PUSH/REQUEST/RESPONSE op-codes
 * used here are also unverified guesses.
 *
 * ALSO IMPORTANT: the NTC constants below (10k @ 25C, Beta=3950, 10k
 * fixed resistor) are common DEFAULTS, not necessarily what's printed on
 * your actual sensor's datasheet. Check your sensor and update
 * `myNtcConfig` accordingly -- wrong constants here mean wrong
 * temperatures, even though the bus communication itself would still work.
 */

#include <Temp4T.h>

constexpr uint8_t MY_SUBNET_ID = 1;
constexpr uint8_t MY_DEVICE_ID = 30; // distinct from 4R (12) and 4Z (20) on the same bus

constexpr int8_t DE_PIN = PA8;

const uint8_t kAdcPins[TEMP4T_CHANNEL_COUNT] = {PA0, PA1, PA2, PA3};

// NTC circuit parameters -- VERIFY against your actual sensor's
// datasheet and your actual fixed-resistor value before trusting the
// reported temperatures.
NtcConfig myNtcConfig = defaultNtcConfig(); // 10k @ 25C, Beta=3950, 10k fixed, 12-bit ADC, 3.3V

// Report every 30s regardless of change, OR immediately if any channel
// moves by 0.5C (5 tenths) or more since the last report.
constexpr uint32_t REPORT_INTERVAL_MS = 30000;
constexpr int16_t CHANGE_THRESHOLD_TENTHS = 5;

Temp4T temp4t(MY_SUBNET_ID, MY_DEVICE_ID, DE_PIN, kAdcPins,
              myNtcConfig, REPORT_INTERVAL_MS, CHANGE_THRESHOLD_TENTHS);

void setup() {
    temp4t.begin(&Serial1, 9600);

    // If your 4 channels use different sensors/resistors, override
    // individually after begin(), e.g.:
    // NtcConfig ch3Config = defaultNtcConfig();
    // ch3Config.rFixedOhms = 4700.0; // different fixed resistor on this channel
    // temp4t.setNtcConfig(3, ch3Config);
}

void loop() {
    temp4t.poll(); // non-blocking; handles sampling, reporting, and bus polling
}
