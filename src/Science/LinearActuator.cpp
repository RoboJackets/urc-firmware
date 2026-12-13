#include "LinearActuator.h"
#include <Arduino.h>

static constexpr float PWM_FREQ_HZ   = 20000.0f;  // above audible range
static constexpr float MIN_MOVE_MM   = 0.5f;      // ignore moves smaller than this
static constexpr float END_MARGIN_S  = 1.0f;      // extra run at either end (limit switch)
static constexpr float HOME_MARGIN_S = 2.0f;
static constexpr float MIN_FRACTION  = 0.2f;      // slower than this may stall

LinearActuator::LinearActuator(uint8_t pwmExtendPin, uint8_t pwmRetractPin,
                               int8_t enablePin, float strokeMm,
                               float maxSpeedMmPerS, bool invertDirection)
    : pinExt_(pwmExtendPin), pinRet_(pwmRetractPin), pinEn_(enablePin),
      strokeMm_(strokeMm), maxSpeed_(maxSpeedMmPerS), invert_(invertDirection) {}

void LinearActuator::begin() {
    pinMode(pinExt_, OUTPUT);
    pinMode(pinRet_, OUTPUT);
    analogWriteFrequency(pinExt_, PWM_FREQ_HZ);
    analogWriteFrequency(pinRet_, PWM_FREQ_HZ);
    if (pinEn_ >= 0) {
        pinMode(pinEn_, OUTPUT);
        digitalWrite(pinEn_, HIGH);   // enable the bridge
    }
    stop();
    lastUs_ = micros();
}

// Raw output: duty in -1..1, + = extend
void LinearActuator::drive(float duty) {
    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;
    duty_ = duty;
    if (invert_) duty = -duty;

    int pwm = (int)(fabsf(duty) * 255.0f);
    if (duty > 0)      { analogWrite(pinRet_, 0); analogWrite(pinExt_, pwm); }
    else if (duty < 0) { analogWrite(pinExt_, 0); analogWrite(pinRet_, pwm); }
    else               { analogWrite(pinExt_, 0); analogWrite(pinRet_, 0);   }
}

// Integrates position from run time and ends timed moves
void LinearActuator::update() {
    uint32_t now = micros();
    float dt = (now - lastUs_) * 1e-6f;
    lastUs_ = now;

    speedMmPerS_ = duty_ * maxSpeed_;
    posMm_ += speedMmPerS_ * dt;
    if (posMm_ < 0.0f)      posMm_ = 0.0f;
    if (posMm_ > strokeMm_) posMm_ = strokeMm_;

    if (moving_ && (uint32_t)(now - moveStartUs_) >= moveDurationUs_) {
        stop();
        posMm_ = targetMm_;   // snap to the commanded position
    }
}

// Timed move: run for |distance| / speed seconds, then stop
void LinearActuator::moveTo(float mm, float speedFraction) {
    if (mm < 0.0f)      mm = 0.0f;
    if (mm > strokeMm_) mm = strokeMm_;
    if (speedFraction > 1.0f)         speedFraction = 1.0f;
    if (speedFraction < MIN_FRACTION) speedFraction = MIN_FRACTION;

    update();   // bring the position estimate up to date first
    float delta = mm - posMm_;
    if (fabsf(delta) < MIN_MOVE_MM) {
        stop();
        return;
    }

    float seconds = fabsf(delta) / (maxSpeed_ * speedFraction);
    if (mm <= 0.0f || mm >= strokeMm_) seconds += END_MARGIN_S;

    targetMm_       = mm;
    moveDurationUs_ = (uint32_t)(seconds * 1e6f);
    moveStartUs_    = micros();
    moving_         = true;
    drive(delta > 0 ? speedFraction : -speedFraction);
}

void LinearActuator::home() {
    moving_ = false;
    drive(-1.0f);
    delay((uint32_t)((strokeMm_ / maxSpeed_ + HOME_MARGIN_S) * 1000.0f));
    drive(0.0f);
    posMm_ = 0.0f;
    targetMm_ = 0.0f;
    speedMmPerS_ = 0.0f;
    lastUs_ = micros();
}

void LinearActuator::setMaxSpeed(float mmPerS) {
    if (mmPerS > 0.0f) maxSpeed_ = mmPerS;
}

void LinearActuator::setSpeed(float mmPerSec) {
    moving_ = false;
    drive(mmPerSec / maxSpeed_);
}

void LinearActuator::getSpeed()    { speedMmPerS_ = duty_ * maxSpeed_; }
void LinearActuator::getPosition() { update(); }

void LinearActuator::setPosition(float mm) { moveTo(mm, 1.0f); }

void LinearActuator::getEffort(float /*amps*/) { /* no current sensing */ }

void LinearActuator::setEffortPercent(float pct) { effortPct_ = pct; }
void LinearActuator::setEffort() {
    moving_ = false;
    drive(effortPct_ / 100.0f);
}

void LinearActuator::stop() {
    moving_ = false;
    drive(0.0f);
    speedMmPerS_ = 0.0f;
}
