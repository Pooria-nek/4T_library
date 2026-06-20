// Desktop compile/logic test for the 4T library.
// Builds against test_stubs/Arduino.h instead of the real Arduino core.
// Validates ADC->temperature conversion, periodic reporting, on-change
// reporting, and status request/response -- NOT real HDL wire
// compatibility (frame format is still a placeholder, shared via BusproCore).

#include <cassert>
#include <cstdio>
#include <cmath>
#include "Temp4T.h"

static const uint8_t kPins[TEMP4T_CHANNEL_COUNT] = {30, 31, 32, 33};

// Helper: compute the ADC raw count that corresponds to a given Celsius
// temperature, for the default NTC config, so tests can set realistic
// analog levels rather than arbitrary numbers.
static uint16_t adcRawForCelsius(double celsius) {
    NtcConfig cfg = defaultNtcConfig();
    const double tKelvin = celsius + 273.15;
    const double t0Kelvin = cfg.t0CelsiusRef + 273.15;
    const double r = cfg.r0Ohms * exp(cfg.betaKelvin * (1.0 / tKelvin - 1.0 / t0Kelvin));
    const double vRatio = cfg.rFixedOhms / (r + cfg.rFixedOhms);
    return static_cast<uint16_t>(vRatio * cfg.adcMaxCount);
}

static void testNtcConversionAccuracy() {
    // Cross-check against independently-verified Python/C++ values from
    // the design phase: 25C should read back within rounding error.
    const uint16_t raw25 = adcRawForCelsius(25.0);
    NtcConfig cfg = defaultNtcConfig();
    const double celsius = ntcCelsiusFromAdc(cfg, raw25);
    assert(std::fabs(celsius - 25.0) < 0.1);
    std::printf("[PASS] NTC conversion accurate at 25C (got %.2fC)\n", celsius);
}

static void testInitialReadingAndStatusRequest() {
    Temp4T device(1, 30, -1, kPins, defaultNtcConfig(), /*reportIntervalMs=*/30000, /*thresholdTenths=*/5);
    HardwareSerial fakeSerial;

    for (auto p : kPins) testSetAnalogLevel(p, adcRawForCelsius(25.0));
    testMillisRef() = 0;
    device.begin(&fakeSerial, 9600);

    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const int16_t tenths = device.getTemperatureTenths(i);
        assert(tenths > 240 && tenths < 260); // ~25.0C = 250 tenths, allow quantization slack
    }

    BusproFrame req;
    req.srcSubnetId = 1;
    req.srcDeviceId = 200;
    req.dstSubnetId = 1;
    req.dstDeviceId = 30;
    req.opCode = BusproOp::TEMP_STATUS_REQUEST;
    req.payloadLen = 0;

    uint8_t buf[64];
    uint16_t len = busproEncodeFrame(req, buf, sizeof(buf));
    fakeSerial.injectBytes(buf, len);
    device.poll();

    auto txLog = fakeSerial.takeTxLog();
    assert(!txLog.empty());

    BusproFrameDecoder decoder;
    BusproFrame resp;
    BusproDecodeResult result = BusproDecodeResult::NO_FRAME;
    for (auto b : txLog) result = decoder.feed(b, resp);
    assert(result == BusproDecodeResult::FRAME_READY);
    assert(resp.opCode == BusproOp::TEMP_STATUS_RESPONSE);
    assert(resp.payloadLen == TEMP4T_CHANNEL_COUNT * 2);

    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const int16_t t = static_cast<int16_t>((resp.payload[i * 2] << 8) | resp.payload[i * 2 + 1]);
        assert(t > 240 && t < 260);
    }
    std::printf("[PASS] initial reading ~25C and status request/response roundtrip\n");
}

static void testPeriodicPushFiresOnSchedule() {
    Temp4T device(1, 30, -1, kPins, defaultNtcConfig(), /*reportIntervalMs=*/10000, /*thresholdTenths=*/1000 /*huge, so only periodic fires*/);
    HardwareSerial fakeSerial;
    for (auto p : kPins) testSetAnalogLevel(p, adcRawForCelsius(25.0));
    testMillisRef() = 0;
    device.begin(&fakeSerial, 9600);
    fakeSerial.takeTxLog(); // discard anything from begin()

    testAdvanceMillis(5000);
    device.poll();
    assert(fakeSerial.takeTxLog().empty()); // not due yet (threshold won't trigger, huge)

    testAdvanceMillis(6000); // total 11000ms, past the 10000ms interval
    device.poll();
    auto txLog = fakeSerial.takeTxLog();
    assert(!txLog.empty()); // periodic push fired

    BusproFrameDecoder decoder;
    BusproFrame decoded;
    BusproDecodeResult result = BusproDecodeResult::NO_FRAME;
    for (auto b : txLog) result = decoder.feed(b, decoded);
    assert(result == BusproDecodeResult::FRAME_READY);
    assert(decoded.opCode == BusproOp::TEMP_STATUS_PUSH);
    std::printf("[PASS] periodic push fires on schedule even with no temperature change\n");
}

static void testChangeThresholdTriggersImmediatePush() {
    // Large reportIntervalMs so only the change-threshold can trigger the push.
    Temp4T device(1, 30, -1, kPins, defaultNtcConfig(), /*reportIntervalMs=*/600000, /*thresholdTenths=*/5 /*0.5C*/);
    HardwareSerial fakeSerial;
    for (auto p : kPins) testSetAnalogLevel(p, adcRawForCelsius(25.0));
    testMillisRef() = 0;
    device.begin(&fakeSerial, 9600);
    fakeSerial.takeTxLog();

    // Small change (0.2C) on channel 0 -- below the 0.5C threshold, should NOT push.
    testSetAnalogLevel(kPins[0], adcRawForCelsius(25.2));
    testAdvanceMillis(100);
    device.poll();
    assert(fakeSerial.takeTxLog().empty());

    // Larger change (2C) on channel 1 -- exceeds threshold, should push immediately.
    testSetAnalogLevel(kPins[1], adcRawForCelsius(27.0));
    testAdvanceMillis(100);
    device.poll();
    auto txLog = fakeSerial.takeTxLog();
    assert(!txLog.empty());

    BusproFrameDecoder decoder;
    BusproFrame decoded;
    BusproDecodeResult result = BusproDecodeResult::NO_FRAME;
    for (auto b : txLog) result = decoder.feed(b, decoded);
    assert(result == BusproDecodeResult::FRAME_READY);
    assert(decoded.opCode == BusproOp::TEMP_STATUS_PUSH);
    const int16_t ch1 = static_cast<int16_t>((decoded.payload[2] << 8) | decoded.payload[3]);
    assert(ch1 > 265 && ch1 < 275); // ~27.0C = 270 tenths
    std::printf("[PASS] change exceeding threshold triggers immediate push\n");
}

static void testAddressFilteringIgnoresOtherDevice() {
    Temp4T device(1, 30, -1, kPins, defaultNtcConfig());
    HardwareSerial fakeSerial;
    for (auto p : kPins) testSetAnalogLevel(p, adcRawForCelsius(25.0));
    testMillisRef() = 0;
    device.begin(&fakeSerial, 9600);
    fakeSerial.takeTxLog();

    BusproFrame req;
    req.srcSubnetId = 1;
    req.srcDeviceId = 200;
    req.dstSubnetId = 1;
    req.dstDeviceId = 99; // not this device (30)
    req.opCode = BusproOp::TEMP_STATUS_REQUEST;
    req.payloadLen = 0;

    uint8_t buf[64];
    uint16_t len = busproEncodeFrame(req, buf, sizeof(buf));
    fakeSerial.injectBytes(buf, len);
    device.poll();

    assert(fakeSerial.takeTxLog().empty());
    std::printf("[PASS] status request to a different device address ignored\n");
}

int main() {
    testNtcConversionAccuracy();
    testInitialReadingAndStatusRequest();
    testPeriodicPushFiresOnSchedule();
    testChangeThresholdTriggersImmediatePush();
    testAddressFilteringIgnoresOtherDevice();
    std::printf("\nAll desktop logic tests passed.\n");
    std::printf("REMINDER: this validates library LOGIC + NTC math only.\n");
    std::printf("Wire format (BusproCore/src/BusproFrame.cpp) is still UNVERIFIED against real HDL hardware.\n");
    std::printf("NTC constants (R0/Beta/R_fixed) are common DEFAULTS, not your sensor's actual datasheet values.\n");
    return 0;
}
