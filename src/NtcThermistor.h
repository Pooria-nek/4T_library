#pragma once
/*
 * NtcThermistor.h
 *
 * Converts a raw ADC reading from an NTC-thermistor voltage divider into
 * a temperature, using the Beta equation. Deliberately isolated from any
 * Arduino/bus code so it can be desktop-tested with plain math and
 * swapped to Steinhart-Hart (3-coefficient) later if Beta-equation
 * accuracy isn't good enough across your full temperature range.
 *
 * Circuit assumed (CONFIRM AGAINST YOUR ACTUAL SCHEMATIC):
 *
 *   Vref ---[ NTC ]---+---[ R_fixed ]--- GND
 *                      |
 *                    ADC pin
 *
 * i.e. "NTC on top": as temperature rises, NTC resistance falls, so more
 * of Vref appears across R_fixed, so the ADC reading RISES with
 * temperature. If your board wires it the other way (R_fixed on top,
 * NTC to GND), swap the formula in resistanceFromAdc() -- see the
 * commented alternative below.
 */

#include <stdint.h>
#include <math.h>

struct NtcConfig {
    double r0Ohms;      // NTC nominal resistance at t0CelsiusRef (e.g. 10000.0 for "10k NTC")
    double t0CelsiusRef; // reference temperature for r0Ohms (almost always 25.0)
    double betaKelvin;   // Beta coefficient from datasheet (e.g. 3950.0)
    double rFixedOhms;   // the other (fixed, non-NTC) resistor in the divider
    double adcMaxCount;  // e.g. 4095.0 for a 12-bit ADC
    double vRef;         // ADC reference voltage, e.g. 3.3 -- not used directly in the
                          // ratio-based formula below, kept for documentation/future use
};

// Common default: 10k NTC, Beta=3950, 10k fixed resistor, 3.3V/12-bit ADC,
// NTC-on-top wiring. OVERRIDE THIS once you have real datasheet values --
// see README for how these were derived/verified.
inline NtcConfig defaultNtcConfig() {
    NtcConfig cfg;
    cfg.r0Ohms = 10000.0;
    cfg.t0CelsiusRef = 25.0;
    cfg.betaKelvin = 3950.0;
    cfg.rFixedOhms = 10000.0;
    cfg.adcMaxCount = 4095.0; // 12-bit
    cfg.vRef = 3.3;
    return cfg;
}

// Returns NTC resistance in ohms given a raw ADC count, for the
// "NTC on top" wiring (Vref -> NTC -> ADC node -> R_fixed -> GND).
//
// Derivation: V_adc = Vref * R_fixed / (R_ntc + R_fixed)
//          => R_ntc = R_fixed * (Vref/V_adc - 1) = R_fixed * (adcMax/adcRaw - 1)
inline double ntcResistanceFromAdc(const NtcConfig& cfg, uint16_t adcRaw) {
    if (adcRaw == 0) return INFINITY; // avoid divide-by-zero; open circuit / sensor fault
    return cfg.rFixedOhms * (cfg.adcMaxCount / static_cast<double>(adcRaw) - 1.0);

    // --- Alternative wiring ("NTC on bottom": Vref -> R_fixed -> ADC
    //     node -> NTC -> GND). If your hardware is wired this way
    //     instead, use this formula and DELETE the one above:
    //
    //   return cfg.rFixedOhms / (cfg.adcMaxCount / static_cast<double>(adcRaw) - 1.0);
}

// Beta equation: 1/T = 1/T0 + (1/Beta) * ln(R/R0). Returns Celsius.
inline double ntcTemperatureCelsius(const NtcConfig& cfg, double rNtcOhms) {
    const double t0Kelvin = cfg.t0CelsiusRef + 273.15;
    const double invT = (1.0 / t0Kelvin) + (1.0 / cfg.betaKelvin) * log(rNtcOhms / cfg.r0Ohms);
    const double tKelvin = 1.0 / invT;
    return tKelvin - 273.15;
}

// Convenience: raw ADC count straight to Celsius.
inline double ntcCelsiusFromAdc(const NtcConfig& cfg, uint16_t adcRaw) {
    return ntcTemperatureCelsius(cfg, ntcResistanceFromAdc(cfg, adcRaw));
}

// Wire encoding: tenths of a degree, signed 16-bit (e.g. 235 = 23.5C),
// per your confirmed convention. Clamped to int16_t range to avoid
// overflow on a sensor fault reading (e.g. open circuit -> infinite R ->
// extreme negative temperature in the Beta equation).
inline int16_t celsiusToTenthsClamped(double celsius) {
    double tenths = celsius * 10.0;
    if (tenths > 32767.0) tenths = 32767.0;
    if (tenths < -32768.0) tenths = -32768.0;
    return static_cast<int16_t>(tenths);
}
