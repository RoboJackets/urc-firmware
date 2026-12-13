#include <Arduino.h>
#include <TMC2209.h>
#include <QNEthernet.h>
#include <RoboClaw.h>
#include "Science.h"
#include "LinearActuator.h"
#include "StepDirAxis.h"
#include "urc.pb.h"
#include "Messages.hpp"

// variables
qindesign::network::EthernetUDP udp;
IPAddress remoteIP;
TMC2209 stepperTurntable;
RoboClaw roboclaw(&Serial6, 38400);
ScienceMotorRequest scienceMotorRequest;

// timer variables
elapsedMillis blinkTimer;
elapsedMillis commandTimer;
elapsedMillis lastPacketTimer;

// ---------------------------------------------------------------------------
// Lead screw (NEMA 23, TMC2209, STEP/DIR)
// ---------------------------------------------------------------------------
static StepDirAxis::Config makeLeadscrewConfig() {
    StepDirAxis::Config c;
    c.stepPin         = LEADSCREW_STEP_PIN;
    c.dirPin          = LEADSCREW_DIR_PIN;
    c.enablePin       = LEADSCREW_ENABLE_PIN;
    c.enableActiveLow = true;                   // TMC2209 EN is active LOW
    c.invertDirection = LEADSCREW_INVERT_DIRECTION;
    c.stepsPerUnit    = LEADSCREW_STEPS_PER_MM;
    c.maxSpeed        = LEADSCREW_MAX_SPEED_MM_S;
    c.acceleration    = LEADSCREW_ACCEL_MM_S2;
    c.minPosition     = LEADSCREW_MIN_POS_MM;
    c.maxPosition     = LEADSCREW_MAX_POS_MM;
    c.minPulseWidthUs = 2;                      // TMC2209 needs only ~100 ns
    return c;
}

StepDirAxis leadscrewAxis(makeLeadscrewConfig());

void run_leadscrew(int cmd) {
    if (abs(cmd) < LEADSCREW_CMD_DEADBAND) {
        leadscrewAxis.stop();
        return;
    }
    float velocity = (static_cast<float>(cmd) / LEADSCREW_CMD_FULL_SCALE) * LEADSCREW_MAX_SPEED_MM_S;
    leadscrewAxis.setVelocity(velocity);
}

// ---------------------------------------------------------------------------
// Linear actuator (12V, L298N, position by run time)
// ---------------------------------------------------------------------------
LinearActuator linearActuator(ACTUATOR_EXTEND_PIN, ACTUATOR_RETRACT_PIN,
                              ACTUATOR_ENABLE_PIN, ACTUATOR_STROKE_MM,
                              ACTUATOR_MAX_SPEED_MM_S, ACTUATOR_INVERT_DIRECTION);

// Last target sent to the actuator. A timed move must only be started when the
// target CHANGES; re-issuing the same target every command tick would restart it.
static float lastActuatorTargetMm = -1.0f;   // -1 = none (valid targets are 0..stroke)

void setup_actuator() {
    linearActuator.begin();
    if (ACTUATOR_SERIAL_TEST) {
        Serial.setTimeout(20);   // keep serial parsing from stalling step generation
    }
    if (ACTUATOR_HOME_ON_BOOT) {
        Serial.println("Homing actuator...");
        linearActuator.home();   // blocking, retracts fully and zeroes the position
        Serial.println("Actuator homed.");
    }
}

void run_actuator(float positionMm) {
    if (positionMm < 0.0f)               positionMm = 0.0f;
    if (positionMm > ACTUATOR_STROKE_MM) positionMm = ACTUATOR_STROKE_MM;
    if (positionMm != lastActuatorTargetMm) {
        lastActuatorTargetMm = positionMm;
        linearActuator.setPosition(positionMm);
    }
}

void stop_actuator() {
    linearActuator.stop();
    lastActuatorTargetMm = -1.0f;   // resume the move if the same target is sent again
}

// USB serial bench test: h home, e/r extend/retract, s stop, p <mm> go to position, ? status
void actuator_serial_test() {
    if (!ACTUATOR_SERIAL_TEST || !Serial.available()) return;
    char c = Serial.read();
    switch (c) {
        case 'h': Serial.println("Homing..."); linearActuator.home(); lastActuatorTargetMm = -1.0f;
                  Serial.println("Homed."); break;   // blocks ~17 s
        case 'e': lastActuatorTargetMm = -1.0f; linearActuator.setSpeed(ACTUATOR_MAX_SPEED_MM_S);  break;
        case 'r': lastActuatorTargetMm = -1.0f; linearActuator.setSpeed(-ACTUATOR_MAX_SPEED_MM_S); break;
        case 's': stop_actuator(); break;
        case 'p': run_actuator(Serial.parseFloat()); break;
        case '?': Serial.printf("actuator pos ~ %.1f mm\n", linearActuator.positionMm()); break;
    }
}

// ---------------------------------------------------------------------------
// Turntable (NEMA 17, TMC2209 over UART)
// ---------------------------------------------------------------------------
void setup_turntable() {
    // Hardware enable (TMC2209 EN is active LOW)
    pinMode(TURNTABLE_ENABLE_PIN, OUTPUT);
    digitalWrite(TURNTABLE_ENABLE_PIN, LOW);

    Serial2.begin(TURNTABLE_SERIAL_BAUD_RATE);
    stepperTurntable.setup(Serial2);
    stepperTurntable.setRunCurrent(TURNTABLE_RUN_CURRENT_PERCENT);
    stepperTurntable.setHoldCurrent(TURNTABLE_HOLD_CURRENT_PERCENT);
    stepperTurntable.setMicrostepsPerStep(TURNTABLE_MICROSTEPS);
    stepperTurntable.enable();
    stepperTurntable.moveAtVelocity(0);   // start stopped

    if (!stepperTurntable.isSetupAndCommunicating()) {
        Serial.println("WARNING: turntable TMC2209 not responding over UART (check PDN_UART wiring, 1k resistor, power)");
    }
}

void stop_turntable() {
    stepperTurntable.moveAtVelocity(0);
    stepperTurntable.disable();
}

void run_turntable(int speed) {
    int32_t velocity = TURNTABLE_DIRECTION_SIGN * speed * TURNTABLE_VELOCITY_PER_COMMAND_UNIT;
    int32_t magnitude = (velocity < 0) ? -velocity : velocity;

    if (magnitude >= TURNTABLE_MIN_RUN_VELOCITY) {
        stepperTurntable.moveAtVelocity(velocity);
        stepperTurntable.enable();
    } else {
        stop_turntable();
    }
}

// ---------------------------------------------------------------------------
// Drill (RoboClaw, motor 1) -- carried over from last year's main.cpp
// ---------------------------------------------------------------------------
void run_roboclaw_effort(int address, int effort) {
    uint8_t addr = static_cast<uint8_t>(address);
    int magnitude = (effort < 0) ? -effort : effort;
    if (magnitude > 127) magnitude = 127;   // RoboClaw packet-serial speed is 0..127
    uint8_t requestedSpeed = static_cast<uint8_t>(magnitude);

    if (effort < 0) {
        roboclaw.BackwardM1(addr, requestedSpeed);
    } else {
        roboclaw.ForwardM1(addr, requestedSpeed);
    }
}

int main() {
    // pin setup
    pinMode(LED_BUILTIN, OUTPUT);
    pinMode(DRILL_ENABLE_PIN, OUTPUT);
    pinMode(DRILL_SIGNAL_1_PIN, OUTPUT);
    pinMode(DRILL_SIGNAL_2_PIN, OUTPUT);

    constexpr char hostName[]{"Science_Teensy"};
    qindesign::network::Ethernet.setHostname(hostName);
    qindesign::network::Ethernet.begin();
    udp.begin(PORT);
    scienceMotorRequest = ScienceMotorRequest_init_zero;
    uint8_t requestBuffer[256];

    // Steppers
    leadscrewAxis.begin();
    setup_turntable();

    // Roboclaw setup
    roboclaw.begin(38400);

    // Linear actuator (homes first if ACTUATOR_HOME_ON_BOOT)
    setup_actuator();

    while (true) {
        // Step generation must run as often as possible
        leadscrewAxis.update();
        linearActuator.update();
        actuator_serial_test();

        // receive UDP packets
        int packetSize = udp.parsePacket();
        if (packetSize > 0) {
            size_t requestLength = (static_cast<size_t>(packetSize) < sizeof(requestBuffer))
                                       ? static_cast<size_t>(packetSize)
                                       : sizeof(requestBuffer);
            memset(requestBuffer, 0, sizeof(requestBuffer));
            udp.readBytes(requestBuffer, requestLength);
            remoteIP = udp.remoteIP();
            protobuf::Messages::decodeRequest(requestBuffer, requestLength, scienceMotorRequest);
            lastPacketTimer = 0;

            if (DEBUG_PRINT) {
                Serial.print("Packet received: drillEffort ");
                Serial.print(scienceMotorRequest.drillEffort);
                Serial.print(" leadscrewVel ");
                Serial.print(scienceMotorRequest.leadscrewVel);
                Serial.print(" turntableVel ");
                Serial.println(scienceMotorRequest.turntableVel);
            }
        }

        // apply commands
        if (commandTimer >= COMMAND_UPDATE_MS) {
            commandTimer -= COMMAND_UPDATE_MS;

            if (lastPacketTimer > COMMAND_TIMEOUT_MS) {
                // lost contact: stop both steppers
                leadscrewAxis.stop();
                stop_turntable();
                run_roboclaw_effort(ROBOCLAW_DRILL_ADDR, 0);   // stop the drill too
#if SCIENCE_HAS_ACTUATOR_FIELD
                stop_actuator();
#endif
            } else {
                run_leadscrew(scienceMotorRequest.leadscrewVel);
                run_turntable(scienceMotorRequest.turntableVel);
                run_roboclaw_effort(ROBOCLAW_DRILL_ADDR, scienceMotorRequest.drillEffort);
#if SCIENCE_HAS_ACTUATOR_FIELD
                if (scienceMotorRequest.has_actuatorPos) {
                    run_actuator(scienceMotorRequest.actuatorPos);
                }
#endif
            }
        }

        // blink
        if (blinkTimer >= BLINK_RATE_MS) {
            blinkTimer -= BLINK_RATE_MS;
            digitalToggle(LED_BUILTIN);
        }
    }
}
