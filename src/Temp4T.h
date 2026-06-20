#pragma once
/*
 * Temp4T.h
 *
 * The "4T" device: 4 NTC-thermistor temperature input channels, exposed
 * as a subdevice on a shared HDL-Buspro-style RS485 bus (same bus as
 * 4R / 4Z).
 *
 * Behavior:
 *  - Each channel reads a raw ADC value from a voltage-divider circuit
 *    and converts it to Celsius via the Beta equation (see NtcThermistor.h).
 *  - Per your requirement, reports BOTH periodically (every reportIntervalMs,
 *    regardless of change) AND immediately on a significant change
 *    (configurable per-instance delta threshold, in tenths of a degree).
 *  - Responds to TEMP_STATUS_REQUEST with current readings for all 4
 *    channels, so a master can poll/resync.
 *  - Wire encoding: tenths of a degree, signed 16-bit per channel (your
 *    confirmed convention, e.g. 235 = 23.5C) -- still TODO_VERIFY_HDL as
 *    far as whether real HDL devices use this exact convention.
 */

#include <Arduino.h>
#include "BusproFrame.h"
#include "BusproTransport.h"
#include "BusproDevice.h"
#include "NtcThermistor.h"

constexpr uint8_t TEMP4T_CHANNEL_COUNT = 4;

class Temp4T {
public:
    // mySubnetId/myDeviceId: this device's own bus address (1-254 each).
    // dePin: RS485 transceiver DE/RE control pin (-1 if not used).
    // adcPins: array of exactly TEMP4T_CHANNEL_COUNT analog input pins.
    // ntcConfig: shared NTC circuit parameters. If your 4 channels use
    //            different sensors/resistors, use the per-channel
    //            overload of setNtcConfig() after construction.
    // reportIntervalMs: periodic push interval (applies even with no change).
    // changeThresholdTenths: minimum |delta| (in tenths of a degree) since
    //            the last reported value to trigger an immediate push.
    Temp4T(uint8_t mySubnetId, uint8_t myDeviceId, int8_t dePin,
           const uint8_t adcPins[TEMP4T_CHANNEL_COUNT],
           NtcConfig ntcConfig = defaultNtcConfig(),
           uint32_t reportIntervalMs = 30000,
           int16_t changeThresholdTenths = 5 /*0.5C default*/);

    void begin(HardwareSerial* serial, uint32_t baud = 9600);

    // Call frequently from loop(); non-blocking.
    void poll();

    // Override NTC circuit parameters for one specific channel, in case
    // your 4 channels don't all use identical sensors/resistors.
    void setNtcConfig(uint8_t channel, const NtcConfig& cfg);

    // Last-read temperature for a channel, in tenths of a degree Celsius
    // (e.g. 235 = 23.5C). Reflects the most recent ADC sample, not
    // necessarily what's been reported on the bus yet.
    int16_t getTemperatureTenths(uint8_t channel) const;

    // --- Internal handler (public so the C-style dispatch table in
    //     BusproDevice can call it; not intended for direct use) ---
    void handleStatusRequest(const BusproFrame& frame, BusproTransport& transport);

private:
    void sampleAllChannels();
    void maybeReport();
    void sendStatusPush();
    void sendStatusTo(uint8_t dstSubnet, uint8_t dstDevice);

    uint8_t adcPins_[TEMP4T_CHANNEL_COUNT];
    NtcConfig ntcConfig_[TEMP4T_CHANNEL_COUNT];

    int16_t currentTenths_[TEMP4T_CHANNEL_COUNT] = {0, 0, 0, 0};
    int16_t lastReportedTenths_[TEMP4T_CHANNEL_COUNT] = {0, 0, 0, 0};

    uint32_t reportIntervalMs_;
    int16_t changeThresholdTenths_;
    uint32_t lastReportMs_ = 0;
    bool everReported_ = false;

    BusproTransport transport_;
    BusproDevice device_;
};
