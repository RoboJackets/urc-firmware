#include "Dynamixel.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {

constexpr uint8_t TORQUE_ON  = 1;
constexpr uint8_t TORQUE_OFF = 0;
constexpr uint8_t STATUS_ALERT_BIT = 0x80;

std::string idPrefix(uint8_t id) { return "Dynamixel ID " + std::to_string(id) + ": "; }

int16_t toInt16(const uint8_t* p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }
int32_t toInt32(const uint8_t* p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                                (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24));
}

}  // namespace

// ============================== DynamixelBus ==============================

DynamixelBus::DynamixelBus(const std::string& device, int baudrate)
    : port_(dynamixel::PortHandler::getPortHandler(device.c_str())),
      packet_(dynamixel::PacketHandler::getPacketHandler(dxl::PROTOCOL_VERSION)) {
    if (!port_->openPort()) {
        delete port_;
        throw std::runtime_error("Dynamixel: cannot open " + device +
                                 " (does it exist? is your user in the dialout group?)");
    }
    if (!port_->setBaudRate(baudrate)) {
        port_->closePort();
        delete port_;
        throw std::runtime_error("Dynamixel: cannot set baud rate " + std::to_string(baudrate) +
                                 " on " + device);
    }
}

DynamixelBus::~DynamixelBus() {
    port_->closePort();
    delete port_;
    // packet_ is a singleton owned by the SDK: do not delete it.
}

bool DynamixelBus::check(int comm_result, uint8_t status_error, uint8_t id) {
    if (comm_result != COMM_SUCCESS) {
        last_error_ = idPrefix(id) + packet_->getTxRxResult(comm_result);
        return false;
    }
    if (status_error & STATUS_ALERT_BIT) alert_ = true;
    if (status_error & ~STATUS_ALERT_BIT) {
        last_error_ = idPrefix(id) + packet_->getRxPacketError(status_error & ~STATUS_ALERT_BIT);
        return false;
    }
    return true;
}

bool DynamixelBus::ping(uint8_t id, uint16_t* model_number) {
    uint16_t model = 0;
    uint8_t err = 0;
    const bool ok = check(packet_->ping(port_, id, &model, &err), err, id);
    if (ok && model_number) *model_number = model;
    return ok;
}

bool DynamixelBus::write1(uint8_t id, uint16_t addr, uint8_t value) {
    uint8_t err = 0;
    return check(packet_->write1ByteTxRx(port_, id, addr, value, &err), err, id);
}

bool DynamixelBus::write2(uint8_t id, uint16_t addr, uint16_t value) {
    uint8_t err = 0;
    return check(packet_->write2ByteTxRx(port_, id, addr, value, &err), err, id);
}

bool DynamixelBus::write4(uint8_t id, uint16_t addr, uint32_t value) {
    uint8_t err = 0;
    return check(packet_->write4ByteTxRx(port_, id, addr, value, &err), err, id);
}

bool DynamixelBus::read1(uint8_t id, uint16_t addr, uint8_t& value) {
    uint8_t err = 0;
    return check(packet_->read1ByteTxRx(port_, id, addr, &value, &err), err, id);
}

bool DynamixelBus::read(uint8_t id, uint16_t addr, uint16_t length, uint8_t* data) {
    uint8_t err = 0;
    return check(packet_->readTxRx(port_, id, addr, length, data, &err), err, id);
}

// ============================== DynamixelServo ==============================

DynamixelServo::DynamixelServo(DynamixelBus& bus, uint8_t id, float current_unit_ma)
    : bus_(bus), id_(id), current_unit_ma_(current_unit_ma) {}

void DynamixelServo::init(dxl::OperatingMode mode, float profile_velocity_rpm, uint32_t profile_accel_raw) {
    auto fail = [this](const std::string& what) {
        throw std::runtime_error(idPrefix(id_) + what + " failed: " + bus_.lastError());
    };

    uint16_t model = 0;
    if (!bus_.ping(id_, &model)) fail("ping");

    // Operating mode lives in EEPROM, which is only writable with torque off.
    if (!release()) fail("torque off");
    if (!bus_.write1(id_, dxl::ADDR_OPERATING_MODE, static_cast<uint8_t>(mode))) fail("set operating mode");
    mode_ = mode;

    if (!bus_.write4(id_, dxl::ADDR_PROFILE_ACCELERATION, profile_accel_raw)) fail("set profile acceleration");
    setSpeed(profile_velocity_rpm);

    // Make the goal the present position before enabling torque, so the servo
    // does not jump to whatever goal was left in its registers.
    if (!update()) fail("read position");
    if (!setPositionTicks(state_.position_ticks)) fail("set goal position");
    if (!enableTorque()) fail("torque on");
}

int32_t DynamixelServo::degreesToTicks(float degrees) const {
    const auto ticks = static_cast<int32_t>(std::lround(degrees / dxl::DEG_PER_TICK));
    if (mode_ == dxl::OperatingMode::Position)
        return std::clamp(ticks, dxl::POSITION_MIN_TICKS, dxl::POSITION_MAX_TICKS);
    return std::clamp(ticks, -dxl::EXTENDED_LIMIT_TICKS, dxl::EXTENDED_LIMIT_TICKS);
}

void DynamixelServo::setSpeed(float rpm) {
    // Profile Velocity: 0 = no limit. Negative makes no sense for a profile.
    const auto raw = static_cast<uint32_t>(std::lround(std::max(0.0f, rpm) / dxl::RPM_PER_UNIT));
    bus_.write4(id_, dxl::ADDR_PROFILE_VELOCITY, raw);
}

void DynamixelServo::setPosition(float degrees) {
    setPositionTicks(degreesToTicks(degrees));
}

bool DynamixelServo::setPositionTicks(int32_t ticks) {
    return bus_.write4(id_, dxl::ADDR_GOAL_POSITION, static_cast<uint32_t>(ticks));
}

void DynamixelServo::stop() {
    if (update()) setPositionTicks(state_.position_ticks);
}

bool DynamixelServo::enableTorque() { return bus_.write1(id_, dxl::ADDR_TORQUE_ENABLE, TORQUE_ON); }
bool DynamixelServo::release()      { return bus_.write1(id_, dxl::ADDR_TORQUE_ENABLE, TORQUE_OFF); }

bool DynamixelServo::setGoalCurrent(float milliamps) {
    const long raw = std::lround(std::fabs(milliamps) / current_unit_ma_);
    return bus_.write2(id_, dxl::ADDR_GOAL_CURRENT, static_cast<uint16_t>(std::min(raw, 32767L)));
}

bool DynamixelServo::update() {
    uint8_t data[dxl::FEEDBACK_LENGTH];
    if (!bus_.read(id_, dxl::FEEDBACK_START, dxl::FEEDBACK_LENGTH, data)) {
        state_.valid = false;
        return false;
    }
    applyFeedback(data);
    if (bus_.takeAlert()) bus_.read1(id_, dxl::ADDR_HARDWARE_ERROR, hardware_error_);
    return true;
}

void DynamixelServo::applyFeedback(const uint8_t* data) {
    // data starts at ADDR_PRESENT_CURRENT: current (2), velocity (4), position (4)
    state_.current_raw    = toInt16(data);
    state_.velocity_raw   = toInt32(data + 2);
    state_.position_ticks = toInt32(data + 6);
    state_.valid = true;

    if (std::fabs(currentMa()) > grab_threshold_ma_)
        over_threshold_count_ = std::min(over_threshold_count_ + 1, grab_samples_);
    else
        over_threshold_count_ = 0;
}

void DynamixelServo::setGrabThreshold(float threshold_ma, int samples) {
    grab_threshold_ma_    = std::fabs(threshold_ma);
    grab_samples_         = std::max(1, samples);
    over_threshold_count_ = 0;
}

// ============================== Group commands ==============================

bool syncSetPositions(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos,
                      const std::vector<float>& degrees) {
    if (servos.size() != degrees.size()) return false;

    dynamixel::GroupSyncWrite write(bus.port(), bus.packet(), dxl::ADDR_GOAL_POSITION, 4);
    for (size_t i = 0; i < servos.size(); ++i) {
        const uint32_t t = static_cast<uint32_t>(servos[i]->degreesToTicks(degrees[i]));
        uint8_t param[4] = {DXL_LOBYTE(DXL_LOWORD(t)), DXL_HIBYTE(DXL_LOWORD(t)),
                            DXL_LOBYTE(DXL_HIWORD(t)), DXL_HIBYTE(DXL_HIWORD(t))};
        if (!write.addParam(servos[i]->id(), param)) return false;   // duplicate ID
    }
    // Sync Write is a broadcast: servos send no reply, so only TX errors show up here.
    return bus.check(write.txPacket(), 0, BROADCAST_ID);
}

bool syncUpdate(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos) {
    dynamixel::GroupSyncRead read(bus.port(), bus.packet(), dxl::FEEDBACK_START, dxl::FEEDBACK_LENGTH);
    for (auto* s : servos)
        if (!read.addParam(s->id())) return false;   // duplicate ID

    read.txRxPacket();   // a missing reply is caught per servo below

    bool all_ok = true;
    for (auto* s : servos) {
        if (!read.isAvailable(s->id(), dxl::FEEDBACK_START, dxl::FEEDBACK_LENGTH)) {
            s->state_.valid = false;
            all_ok = false;
            continue;
        }
        uint8_t data[dxl::FEEDBACK_LENGTH];
        const uint32_t cur = read.getData(s->id(), dxl::ADDR_PRESENT_CURRENT, 2);
        const uint32_t vel = read.getData(s->id(), dxl::ADDR_PRESENT_VELOCITY, 4);
        const uint32_t pos = read.getData(s->id(), dxl::ADDR_PRESENT_POSITION, 4);
        for (int b = 0; b < 2; ++b) data[b]     = (cur >> (8 * b)) & 0xFF;
        for (int b = 0; b < 4; ++b) data[2 + b] = (vel >> (8 * b)) & 0xFF;
        for (int b = 0; b < 4; ++b) data[6 + b] = (pos >> (8 * b)) & 0xFF;
        s->applyFeedback(data);

        uint8_t err = 0;
        if (read.getError(s->id(), &err) && (err & STATUS_ALERT_BIT))
            bus.read1(s->id(), dxl::ADDR_HARDWARE_ERROR, s->hardware_error_);
    }
    if (!all_ok) bus.check(COMM_RX_TIMEOUT, 0, BROADCAST_ID);   // record an error message
    return all_ok;
}
