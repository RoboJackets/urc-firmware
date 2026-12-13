#include "StepDirAxis.h"

StepDirAxis::StepDirAxis(const Config& cfg)
    // last argument false: do not touch pins during global construction
    : cfg_(cfg),
      stepper_(AccelStepper::DRIVER, cfg.stepPin, cfg.dirPin, 0, 0, false) {}

void StepDirAxis::begin() {
    stepper_.setPinsInverted(cfg_.invertDirection, false, cfg_.enableActiveLow);
    if (cfg_.enablePin != NO_PIN) {
        stepper_.setEnablePin(cfg_.enablePin);
    }
    stepper_.setMinPulseWidth(cfg_.minPulseWidthUs);
    stepper_.setMaxSpeed(cfg_.maxSpeed * cfg_.stepsPerUnit);
    stepper_.setAcceleration(cfg_.acceleration * cfg_.stepsPerUnit);

    if (cfg_.minSwitchPin != NO_PIN) pinMode(cfg_.minSwitchPin, INPUT_PULLUP);
    if (cfg_.maxSwitchPin != NO_PIN) pinMode(cfg_.maxSwitchPin, INPUT_PULLUP);

    stepper_.enableOutputs();
    stepper_.setCurrentPosition(0);
}

bool StepDirAxis::minSwitchHit() const {
    return cfg_.minSwitchPin != NO_PIN && digitalRead(cfg_.minSwitchPin) == LOW;
}

bool StepDirAxis::maxSwitchHit() const {
    return cfg_.maxSwitchPin != NO_PIN && digitalRead(cfg_.maxSwitchPin) == LOW;
}

void StepDirAxis::update() {
    // Never keep driving into a tripped limit switch; moving away is still allowed.
    long togo = stepper_.distanceToGo();
    if (togo < 0 && minSwitchHit()) {
        emergencyStop();
    } else if (togo > 0 && maxSwitchHit()) {
        emergencyStop();
    }
    stepper_.run();
}

void StepDirAxis::setVelocity(float unitsPerSec) {
    float speed = fabsf(unitsPerSec);
    if (speed > cfg_.maxSpeed) speed = cfg_.maxSpeed;

    if (speed < 0.001f) {
        stop();
        return;
    }

    // Move toward the soft limit at the requested speed; AccelStepper handles
    // the acceleration, direction reversal, and the deceleration into the limit.
    stepper_.setMaxSpeed(speed * cfg_.stepsPerUnit);
    float target = (unitsPerSec > 0) ? cfg_.maxPosition : cfg_.minPosition;
    stepper_.moveTo(lroundf(target * cfg_.stepsPerUnit));
}

void StepDirAxis::moveTo(float units) {
    if (units > cfg_.maxPosition) units = cfg_.maxPosition;
    if (units < cfg_.minPosition) units = cfg_.minPosition;
    stepper_.setMaxSpeed(cfg_.maxSpeed * cfg_.stepsPerUnit);
    stepper_.moveTo(lroundf(units * cfg_.stepsPerUnit));
}

void StepDirAxis::stop() {
    stepper_.stop();
}

void StepDirAxis::emergencyStop() {
    stepper_.setCurrentPosition(stepper_.currentPosition());
}

void StepDirAxis::enable(bool on) {
    if (on) {
        stepper_.enableOutputs();
    } else {
        stepper_.disableOutputs();
    }
}

void StepDirAxis::setZero() {
    stepper_.setCurrentPosition(0);
}

float StepDirAxis::position() const {
    return const_cast<AccelStepper&>(stepper_).currentPosition() / cfg_.stepsPerUnit;
}

bool StepDirAxis::isMoving() const {
    return const_cast<AccelStepper&>(stepper_).isRunning();
}
