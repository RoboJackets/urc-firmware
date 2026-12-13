#ifndef SCIENCE_H
#define SCIENCE_H

#include <cstdint>
#include "StepDirAxis.h"

// ---------------------------------------------------------------------------
// Pins (Teensy 4.1)
// ---------------------------------------------------------------------------
// Lead screw: NEMA 23 (Moons ML23HS8P4220, 2.2 A) on an Adafruit TMC2209 breakout
// in standalone STEP/DIR mode (3.3 V logic, no buffer needed).
constexpr uint8_t LEADSCREW_STEP_PIN   = 3;   // -> TMC2209 STEP
constexpr uint8_t LEADSCREW_DIR_PIN    = 4;   // -> TMC2209 DIR
constexpr uint8_t LEADSCREW_ENABLE_PIN = 5;   // -> TMC2209 EN (active LOW)

// Turntable: NEMA 17 (17HS19-2004S1) on a TMC2209, controlled over UART on Serial2.
// Teensy RX2 (pin 7) -> PDN_UART directly, TX2 (pin 8) -> ~1k resistor -> PDN_UART.
constexpr int TURNTABLE_ENABLE_PIN = 9;   // TMC2209 EN (active LOW)

constexpr int DRILL_ENABLE_PIN   = 29;
constexpr int DRILL_SIGNAL_1_PIN = 25;
constexpr int DRILL_SIGNAL_2_PIN = 24;

// Linear actuator (12V, 150 mm stroke) on an L298N H-bridge.
// Pins 4 and 5 are taken by the lead screw, so the actuator uses different pins.
constexpr uint8_t ACTUATOR_EXTEND_PIN  = 10;  // -> L298N IN1 (PWM)
constexpr uint8_t ACTUATOR_RETRACT_PIN = 12;  // -> L298N IN2 (PWM)
constexpr int8_t  ACTUATOR_ENABLE_PIN  = 6;   // -> L298N ENA

// ---------------------------------------------------------------------------
// Timing / network
// ---------------------------------------------------------------------------
constexpr int      BLINK_RATE_MS      = 500;
constexpr int      COMMAND_UPDATE_MS  = 100;
constexpr uint32_t COMMAND_TIMEOUT_MS = 500;   // stop the steppers if no packet arrives for this long
constexpr int      PORT               = 8443;
constexpr bool     DEBUG_PRINT        = true;  // serial printing can delay stepping slightly

// ---------------------------------------------------------------------------
// RoboClaw
// ---------------------------------------------------------------------------
constexpr int ROBOCLAW_DRILL_ADDR = 0x80;

// ---------------------------------------------------------------------------
// Lead screw (NEMA 23 + TMC2209) -- TODO: set to your real hardware
// ---------------------------------------------------------------------------
constexpr float LEADSCREW_FULL_STEPS_PER_REV = 200.0f;  // 1.8 degree motor
constexpr float LEADSCREW_MICROSTEPS         = 8.0f;    // MS1 = MS2 = GND on the TMC2209 board
constexpr float LEADSCREW_STEPS_PER_REV =
    LEADSCREW_FULL_STEPS_PER_REV * LEADSCREW_MICROSTEPS;
constexpr float LEADSCREW_LEAD_MM       = 8.0f;     // TODO: mm of travel per screw revolution
constexpr float LEADSCREW_STEPS_PER_MM  = LEADSCREW_STEPS_PER_REV / LEADSCREW_LEAD_MM;

constexpr float LEADSCREW_MAX_SPEED_MM_S = 20.0f;   // TODO: tune
constexpr float LEADSCREW_ACCEL_MM_S2    = 50.0f;   // TODO: tune

// Soft limits relative to the position at power-up (0 = where it starts).
// TODO: set from the real travel, or add limit switches, before running at speed.
constexpr float LEADSCREW_MIN_POS_MM = -100.0f;
constexpr float LEADSCREW_MAX_POS_MM = 100.0f;

constexpr bool LEADSCREW_INVERT_DIRECTION = false;

// leadscrewVel from the request: a value of +/-LEADSCREW_CMD_FULL_SCALE = max speed.
// ASSUMPTION: range is about +/-100. Change if your command range differs.
constexpr float LEADSCREW_CMD_FULL_SCALE = 100.0f;
constexpr int   LEADSCREW_CMD_DEADBAND   = 5;

// ---------------------------------------------------------------------------
// Turntable (NEMA 17 + TMC2209 over UART)
// ---------------------------------------------------------------------------
constexpr long     TURNTABLE_SERIAL_BAUD_RATE     = 115200;
constexpr uint8_t  TURNTABLE_RUN_CURRENT_PERCENT  = 70;   // % of the driver's current limit (ILimit switch)
constexpr uint8_t  TURNTABLE_HOLD_CURRENT_PERCENT = 0;    // 0 = no holding torque at standstill
constexpr uint16_t TURNTABLE_MICROSTEPS           = 256;  // TMC2209 default

// moveAtVelocity() takes VACTUAL: microsteps per second ~= VACTUAL * 0.715
// revolutions/sec = (VACTUAL * 0.715) / (200 * TURNTABLE_MICROSTEPS)
constexpr int32_t TURNTABLE_VELOCITY_PER_COMMAND_UNIT = 50;
constexpr int32_t TURNTABLE_MIN_RUN_VELOCITY          = 1000;  // below this magnitude the turntable stops
constexpr int     TURNTABLE_DIRECTION_SIGN            = 1;     // flip to -1 if it turns the wrong way

// ---------------------------------------------------------------------------
// Linear actuator (12V, no feedback: position is controlled by run time)
// ---------------------------------------------------------------------------
constexpr float ACTUATOR_STROKE_MM        = 150.0f;
constexpr float ACTUATOR_MAX_SPEED_MM_S   = 10.0f;   // calibrate: stroke / measured full-stroke time
constexpr bool  ACTUATOR_INVERT_DIRECTION = true;
constexpr bool  ACTUATOR_HOME_ON_BOOT     = true;    // retracts fully at power-up (~17 s, blocking)
constexpr bool  ACTUATOR_SERIAL_TEST      = true;    // USB serial bench commands: h e r s p<mm> ?

// Set to 1 once ScienceMotorRequest has an optional float 'actuatorPos' field (mm, 0..150).
// With 0 the actuator is only driven by the serial test commands.
#define SCIENCE_HAS_ACTUATOR_FIELD 0

// ---------------------------------------------------------------------------
// Function prototypes
// ---------------------------------------------------------------------------
void setup_turntable();
void run_turntable(int speed);
void stop_turntable();
void run_leadscrew(int cmd);
void run_roboclaw_effort(int address, int effort);
void setup_actuator();
void run_actuator(float positionMm);
void stop_actuator();
void actuator_serial_test();

#endif
