#ifndef LINEAR_ACTUATOR_H
#define LINEAR_ACTUATOR_H

#include "Motor.h"
#include <cstdint>

// 12V brushed-DC linear actuator (150 mm stroke, ~10 mm/s) on an H-bridge
// (L298N / BTS7960) with two PWM inputs. No position sensor: position is
// controlled by RUN TIME. A move to X mm runs the motor for
// |X - current| / speed seconds, then stops. Moves to either end add a short
// overrun so the actuator's internal limit switch re-zeroes any drift.
//
// Unit mapping onto the generic Motor interface:
//   setSpeed(x)     -> x is mm/s, signed (+ = extend, - = retract), runs until stop()
//   setPosition(x)  -> x is mm from fully retracted (0..stroke), timed move
//   setEffort()     -> applies the duty set by setEffortPercent()
//   getSpeed()/getPosition()/getEffort() -> refresh cached values; read them
//       with speedMmPerS() / positionMm() / effortAmps() (Motor.h getters
//       return void, so values can't come back through them)
class LinearActuator : public Motor {
public:
    LinearActuator(uint8_t pwmExtendPin, uint8_t pwmRetractPin,
                   int8_t enablePin = -1,
                   float strokeMm = 150.0f,
                   float maxSpeedMmPerS = 10.0f,
                   bool invertDirection = true);
    ~LinearActuator() override = default;

    void begin();
    void update();                                   // call every loop()
    void home();                                     // retract fully, zero position (blocks)
    void moveTo(float mm, float speedFraction = 1.0f); // timed move, fraction 0.2..1
    void setMaxSpeed(float mmPerS);                  // calibrate: stroke / measured full-stroke time

    void setSpeed(float mmPerSec)  override;
    void getSpeed()                override;
    void setPosition(float mm)     override;
    void getPosition()             override;
    void getEffort(float amps)     override;         // no current sensor: no-op
    void setEffort()               override;
    void stop()                    override;

    void  setEffortPercent(float pct);               // -100..100
    float speedMmPerS() const { return speedMmPerS_; }
    float positionMm()  const { return posMm_; }
    float targetMm()    const { return targetMm_; }
    float effortAmps()  const { return -1.0f; }      // -1 = unavailable
    bool  isMoving()    const { return moving_; }

private:
    void drive(float duty);                          // -1..1 signed, raw output

    uint8_t pinExt_, pinRet_;
    int8_t  pinEn_;
    float   strokeMm_, maxSpeed_;
    bool    invert_;

    float    duty_ = 0.0f;
    float    effortPct_ = 0.0f;
    float    posMm_ = 0.0f;
    float    targetMm_ = 0.0f;
    float    speedMmPerS_ = 0.0f;
    bool     moving_ = false;
    uint32_t moveStartUs_ = 0;
    uint32_t moveDurationUs_ = 0;
    uint32_t lastUs_ = 0;
};

#endif
