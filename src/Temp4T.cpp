#include "Temp4T.h"

namespace {
    void onStatusRequest(void* ctx, const BusproFrame& f, BusproTransport& t) {
        static_cast<Temp4T*>(ctx)->handleStatusRequest(f, t);
    }

    const BusproOpBinding kBindings[] = {
        { BusproOp::TEMP_STATUS_REQUEST, onStatusRequest },
    };
    constexpr uint8_t kBindingCount = sizeof(kBindings) / sizeof(kBindings[0]);
}

Temp4T::Temp4T(uint8_t mySubnetId, uint8_t myDeviceId, int8_t dePin,
               const uint8_t adcPins[TEMP4T_CHANNEL_COUNT],
               NtcConfig ntcConfig, uint32_t reportIntervalMs,
               int16_t changeThresholdTenths)
    : reportIntervalMs_(reportIntervalMs),
      changeThresholdTenths_(changeThresholdTenths),
      transport_(mySubnetId, myDeviceId, dePin),
      device_(transport_) {
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        adcPins_[i] = adcPins[i];
        ntcConfig_[i] = ntcConfig; // same config for all 4 by default
    }
}

void Temp4T::setNtcConfig(uint8_t channel, const NtcConfig& cfg) {
    if (channel >= TEMP4T_CHANNEL_COUNT) return;
    ntcConfig_[channel] = cfg;
}

void Temp4T::begin(HardwareSerial* serial, uint32_t baud) {
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        pinMode(adcPins_[i], INPUT);
    }
    sampleAllChannels(); // get an initial reading before the first report
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        lastReportedTenths_[i] = currentTenths_[i];
    }
    transport_.begin(serial, baud);
    device_.configure(kBindings, kBindingCount, this);
    lastReportMs_ = millis();
}

void Temp4T::sampleAllChannels() {
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const uint16_t adcRaw = static_cast<uint16_t>(analogRead(adcPins_[i]));
        const double celsius = ntcCelsiusFromAdc(ntcConfig_[i], adcRaw);
        currentTenths_[i] = celsiusToTenthsClamped(celsius);
    }
}

int16_t Temp4T::getTemperatureTenths(uint8_t channel) const {
    if (channel >= TEMP4T_CHANNEL_COUNT) return 0;
    return currentTenths_[channel];
}

void Temp4T::maybeReport() {
    const uint32_t now = millis();
    const bool periodicDue = (now - lastReportMs_) >= reportIntervalMs_;

    bool changeExceeded = false;
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const int16_t delta = currentTenths_[i] - lastReportedTenths_[i];
        const int16_t absDelta = delta < 0 ? static_cast<int16_t>(-delta) : delta;
        if (absDelta >= changeThresholdTenths_) {
            changeExceeded = true;
            break;
        }
    }

    if (periodicDue || changeExceeded) {
        sendStatusPush();
        for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
            lastReportedTenths_[i] = currentTenths_[i];
        }
        lastReportMs_ = now;
    }
}

void Temp4T::sendStatusPush() {
    // TODO_VERIFY_HDL: same placeholder-destination reasoning as 4Z --
    // broadcasting by default. Change to sendStatusTo(masterSubnet,
    // masterDevice) if your setup needs unicast to a specific master.
    sendStatusTo(BusproAddr::BROADCAST_SUBNET, BusproAddr::BROADCAST_DEVICE);
}

void Temp4T::sendStatusTo(uint8_t dstSubnet, uint8_t dstDevice) {
    BusproFrame frame;
    frame.srcSubnetId = transport_.subnetId();
    frame.srcDeviceId = transport_.deviceId();
    frame.dstSubnetId = dstSubnet;
    frame.dstDeviceId = dstDevice;
    frame.opCode = BusproOp::TEMP_STATUS_PUSH;
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const int16_t t = currentTenths_[i];
        frame.payload[i * 2]     = static_cast<uint8_t>(static_cast<uint16_t>(t) >> 8);
        frame.payload[i * 2 + 1] = static_cast<uint8_t>(static_cast<uint16_t>(t) & 0xFF);
    }
    frame.payloadLen = TEMP4T_CHANNEL_COUNT * 2;
    transport_.send(frame);
}

void Temp4T::handleStatusRequest(const BusproFrame& frame, BusproTransport& transport) {
    BusproFrame resp;
    resp.srcSubnetId = transport.subnetId();
    resp.srcDeviceId = transport.deviceId();
    resp.dstSubnetId = frame.srcSubnetId;
    resp.dstDeviceId = frame.srcDeviceId;
    resp.opCode = BusproOp::TEMP_STATUS_RESPONSE;
    for (uint8_t i = 0; i < TEMP4T_CHANNEL_COUNT; ++i) {
        const int16_t t = currentTenths_[i];
        resp.payload[i * 2]     = static_cast<uint8_t>(static_cast<uint16_t>(t) >> 8);
        resp.payload[i * 2 + 1] = static_cast<uint8_t>(static_cast<uint16_t>(t) & 0xFF);
    }
    resp.payloadLen = TEMP4T_CHANNEL_COUNT * 2;
    transport.send(resp);
}

void Temp4T::poll() {
    sampleAllChannels();
    maybeReport();
    device_.poll();
}
