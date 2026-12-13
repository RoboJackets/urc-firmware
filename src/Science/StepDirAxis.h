#ifndef STEP_DIR_AXIS_H
#define STEP_DIR_AXIS_H

#include <Arduino.h>
#include <AccelStepper.h>

// Reusable STEP/DIR stepper axis (lead screw, belt, etc.) for Teensy.
// Works with any STEP/DIR driver: TMC2209 in standalone mode, CL57, DM556, ...
// Units are whatever you choose for stepsPerUnit (this project uses mm).
//
// Position 0 is wherever the axis is at power-up (or after setZero()).
// Call update() as often as possible from loop(); do not block for long.

constexpr uint8_t NO_PIN = 255;

class StepDirAxis {
public:
    struct Config {
        uint8_t stepPin = 0;
        uint8_t dirPin = 0;
        uint8_t enablePin = NO_PIN;        // NO_PIN = not wired
        bool enableActiveLow = true;       // TMC2209 EN is active LOW
        bool invertDirection = false;
        uint8_t minSwitchPin = NO_PIN;     // limit switch, active LOW (INPUT_PULLUP)
        uint8_t maxSwitchPin = NO_PIN;
        float stepsPerUnit = 1.0f;         // microsteps per mm
        float maxSpeed = 10.0f;            // units/s
        float acceleration = 50.0f;        // units/s^2
        float minPosition = -100.0f;       // soft limits, units
        float maxPosition = 100.0f;
        unsigned int minPulseWidthUs = 3;  // CL57 needs >= 2.5 us
    };

    explicit StepDirAxis(const Config& cfg);

    void begin();
    void update();                         // call every loop iteration

    // Velocity command: signed units/s. 0 decelerates to a stop.
    // Motion stops at the soft limits (and at limit switches if wired).
    void setVelocity(float unitsPerSec);

    // Position command in units, clamped to the soft limits.
    void moveTo(float units);

    void stop();                           // decelerate to a stop
    void emergencyStop();                  // stop immediately (can lose steps)
    void enable(bool on);
    void setZero();                        // declare the current position as 0

    float position() const;                // units
    bool isMoving() const;

private:
    bool minSwitchHit() const;
    bool maxSwitchHit() const;

    Config cfg_;
    AccelStepper stepper_;
};

#endif
