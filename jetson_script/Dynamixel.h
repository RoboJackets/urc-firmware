#ifndef DYNAMIXEL_H
#define DYNAMIXEL_H

// Dynamixel X-series driver (Protocol 2.0) for Linux / Jetson, built on the
// ROBOTIS DynamixelSDK v4.1.0 in include/dynamixel_sdk.
//
// Several servos can share one bus (daisy-chained power + signal). Each servo on
// the chain needs its own ID and they must all use the same baud rate: set both
// once in Dynamixel Wizard 2.0 before using this code (factory default is ID 1,
// 57600 bps, so a fresh pair will collide until one is changed to ID 2).
//
// Control table addresses below are for the X series (XL430, XC430, XM430,
// XM540, XH430, XH540, XW...). Address 126 is "Present Current" on XM/XH/XW but
// "Present Load" (0.1 % units) on XL430/XC430: see DynamixelServo's current unit.
//
// Build (from jetson_script/):
//   g++ -std=c++17 -Wall -Wextra -I../include Dynamixel.cpp Dynamixel_Control.cpp ../include/dynamixel_sdk/*.cpp -o dynamixel_control

#include "Motor.h"
#include "dynamixel_sdk/dynamixel_sdk.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dxl {

constexpr float PROTOCOL_VERSION = 2.0f;
constexpr int   DEFAULT_BAUDRATE = 57600;

// X-series control table (EEPROM area: write only while torque is off)
constexpr uint16_t ADDR_OPERATING_MODE       = 11;   // 1 byte
constexpr uint16_t ADDR_CURRENT_LIMIT        = 38;   // 2 bytes
// RAM area
constexpr uint16_t ADDR_TORQUE_ENABLE        = 64;   // 1 byte
constexpr uint16_t ADDR_HARDWARE_ERROR       = 70;   // 1 byte
constexpr uint16_t ADDR_GOAL_CURRENT         = 102;  // 2 bytes
constexpr uint16_t ADDR_PROFILE_ACCELERATION = 108;  // 4 bytes
constexpr uint16_t ADDR_PROFILE_VELOCITY     = 112;  // 4 bytes
constexpr uint16_t ADDR_GOAL_POSITION        = 116;  // 4 bytes
constexpr uint16_t ADDR_PRESENT_CURRENT      = 126;  // 2 bytes (Present Load on XL/XC)
constexpr uint16_t ADDR_PRESENT_VELOCITY     = 128;  // 4 bytes
constexpr uint16_t ADDR_PRESENT_POSITION     = 132;  // 4 bytes

// Present current, velocity and position are contiguous (126..135), so one
// read of this block refreshes all three.
constexpr uint16_t FEEDBACK_START  = ADDR_PRESENT_CURRENT;
constexpr uint16_t FEEDBACK_LENGTH = 10;

enum class OperatingMode : uint8_t {
    Position             = 3,  // 0..4095 ticks (one turn), every X model
    ExtendedPosition     = 4,  // multi-turn, +/-1,048,575 ticks
    CurrentBasedPosition = 5,  // position with a current cap (XM/XH/XW only): best for grippers
};

constexpr int32_t POSITION_MIN_TICKS = 0;
constexpr int32_t POSITION_MAX_TICKS = 4095;
constexpr int32_t EXTENDED_LIMIT_TICKS = 1048575;
constexpr float   DEG_PER_TICK = 360.0f / 4096.0f;   // 0.088 deg
constexpr float   RPM_PER_UNIT = 0.229f;              // velocity / profile velocity unit

// Current units (mA per LSB) for common models.
constexpr float CURRENT_UNIT_XM = 2.69f;   // XM430, XM540, XW
constexpr float CURRENT_UNIT_XH = 1.34f;   // XH430 (check your model's e-manual)

}  // namespace dxl

// One serial port (USB2Dynamixel / U2D2) shared by every servo on the chain.
// Opens the port in the constructor and throws std::runtime_error on failure.
class DynamixelBus {
public:
    explicit DynamixelBus(const std::string& device, int baudrate = dxl::DEFAULT_BAUDRATE);
    ~DynamixelBus();

    DynamixelBus(const DynamixelBus&)            = delete;
    DynamixelBus& operator=(const DynamixelBus&) = delete;

    // True if a servo with this ID answers. model_number is optional.
    bool ping(uint8_t id, uint16_t* model_number = nullptr);

    // Single-servo register access. Return false (and set lastError()) on a
    // communication failure or an error in the servo's status packet.
    bool write1(uint8_t id, uint16_t addr, uint8_t value);
    bool write2(uint8_t id, uint16_t addr, uint16_t value);
    bool write4(uint8_t id, uint16_t addr, uint32_t value);
    bool read1(uint8_t id, uint16_t addr, uint8_t& value);
    bool read(uint8_t id, uint16_t addr, uint16_t length, uint8_t* data);

    const std::string& lastError() const { return last_error_; }
    // True (once) if a servo's last reply had its hardware-alert bit set
    // (overload, overheating, voltage, encoder...). The servo then needs a reboot.
    bool takeAlert() { bool a = alert_; alert_ = false; return a; }
    // Turn a status packet's error byte into an alert flag / error message.
    bool check(int comm_result, uint8_t status_error, uint8_t id);

    dynamixel::PortHandler*   port()   { return port_; }
    dynamixel::PacketHandler* packet() { return packet_; }

private:
    dynamixel::PortHandler*   port_;
    dynamixel::PacketHandler* packet_;
    std::string last_error_;
    bool        alert_ = false;
};

// Latest values read from a servo (call update() or syncUpdate() first).
struct DynamixelState {
    int32_t position_ticks = 0;
    int32_t velocity_raw   = 0;   // x 0.229 rpm
    int16_t current_raw    = 0;   // x current unit (signed)
    bool    valid          = false;
};

class DynamixelServo : public Motor {
public:
    // current_unit_ma: mA per LSB of Present Current (dxl::CURRENT_UNIT_XM etc.).
    // On XL430/XC430 this register is load in 0.1 % steps: pass 0.1f and treat
    // every "mA" below as "% of max torque".
    DynamixelServo(DynamixelBus& bus, uint8_t id, float current_unit_ma = dxl::CURRENT_UNIT_XM);
    ~DynamixelServo() override = default;

    // Ping the servo, set its operating mode (needs torque off) and motion
    // profile, then enable torque. Throws std::runtime_error on failure.
    // profile_velocity_rpm / profile_accel_raw of 0 mean "as fast as possible".
    void init(dxl::OperatingMode mode = dxl::OperatingMode::Position,
              float profile_velocity_rpm = 0.0f, uint32_t profile_accel_raw = 0);

    // ---- Motor interface (signatures match Motor.h) ----

    // In position modes this is the top speed of a move (Profile Velocity), in rpm.
    void setSpeed(float rpm) override;
    // Goal position in degrees. Position mode: 0..360 (clamped). Extended: +/-92,160.
    void setPosition(float degrees) override;
    // Motor.h's getters return void: these refresh the cached state. Read the
    // values with positionDeg() etc.
    void getSpeed() override        { update(); }
    void getPosition() override     { update(); }
    void getEffort(float) override  { update(); }   // argument unused
    // Motor.h's no-argument setEffort(): torque off, the servo goes limp.
    void setEffort() override       { release(); }
    // Hold the current position.
    void stop() override;

    // ---- Extra commands ----
    bool enableTorque();
    bool release();                        // torque off
    bool setPositionTicks(int32_t ticks);  // raw goal position
    // Current cap in mA (Current-based position mode only).
    bool setGoalCurrent(float milliamps);

    // ---- Feedback ----

    // Read current, velocity and position in one transaction. False on failure.
    bool update();
    // Hardware Error Status register (0 = OK). Read when a status packet flags it.
    uint8_t hardwareError() const { return hardware_error_; }

    float   positionDeg() const { return state_.position_ticks * dxl::DEG_PER_TICK; }
    float   velocityRpm() const { return state_.velocity_raw * dxl::RPM_PER_UNIT; }
    float   currentMa()   const { return state_.current_raw * current_unit_ma_; }
    const DynamixelState& state() const { return state_; }
    uint8_t id() const { return id_; }

    // ---- Grab detection ----
    //
    // isGrabbing() is true once |current| has been above threshold_ma for
    // `samples` updates in a row. Each update() / syncUpdate() counts as one
    // sample, so short current spikes while accelerating are ignored. Pick the
    // threshold by watching currentMa() while the gripper closes on nothing
    // and then on an object, and set it between the two.
    void setGrabThreshold(float threshold_ma, int samples = 3);
    bool isGrabbing() const { return over_threshold_count_ >= grab_samples_; }

private:
    friend bool syncUpdate(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos);
    friend bool syncSetPositions(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos,
                                 const std::vector<float>& degrees);

    void applyFeedback(const uint8_t* data);
    int32_t degreesToTicks(float degrees) const;

    DynamixelBus&      bus_;
    uint8_t            id_;
    float              current_unit_ma_;
    dxl::OperatingMode mode_ = dxl::OperatingMode::Position;
    DynamixelState     state_;
    uint8_t            hardware_error_ = 0;

    float grab_threshold_ma_    = 300.0f;
    int   grab_samples_         = 3;
    int   over_threshold_count_ = 0;
};

// ---- Commands for several servos on the same bus ----

// Send each servo its goal position (degrees) in one Sync Write packet, so they
// start moving together. degrees[i] goes to servos[i]. False on failure.
bool syncSetPositions(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos,
                      const std::vector<float>& degrees);

// Refresh every servo's feedback with one Sync Read. False if any servo did not
// answer (servos that did answer are still updated).
bool syncUpdate(DynamixelBus& bus, const std::vector<DynamixelServo*>& servos);

#endif
