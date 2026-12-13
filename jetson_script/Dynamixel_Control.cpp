// Position-control test for two daisy-chained Dynamixel X-series servos.
//
// Type two goal positions in degrees (one per servo, 0..360) and both servos
// move together. While they move, the program prints position, current and
// whether each servo thinks it is grabbing something. Ctrl+C or 'q' turns
// torque off before exiting.
//
// Before the first run: give the two servos different IDs (1 and 2) with the
// same baud rate in Dynamixel Wizard 2.0.
//
// Build: g++ -std=c++17 -Wall -Wextra -I../include Dynamixel.cpp Dynamixel_Control.cpp ../include/dynamixel_sdk/*.cpp -o dynamixel_control
// Run:   ./dynamixel_control [device] [id1] [id2] [baud] [grab_threshold_mA]
//        defaults: /dev/ttyUSB0 1 2 57600 300
#include "Dynamixel.h"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

namespace {

volatile std::sig_atomic_t g_quit = 0;
void onSigint(int) { g_quit = 1; }

constexpr auto POLL_PERIOD = std::chrono::milliseconds(20);   // 50 Hz
constexpr int  POLL_CYCLES = 100;                             // watch each move for 2 s
constexpr int  PRINT_EVERY = 5;                               // print at 10 Hz

void printState(const DynamixelServo& s) {
    if (!s.state().valid) {
        std::printf("  ID %d: no reply", s.id());
        return;
    }
    std::printf("  ID %d: %7.2f deg %8.1f mA %s", s.id(), s.positionDeg(), s.currentMa(),
                s.isGrabbing() ? "GRABBING" : "        ");
    if (s.hardwareError()) std::printf(" HW error 0x%02X", s.hardwareError());
}

}  // namespace

int main(int argc, char** argv) {
    const std::string device  = argc > 1 ? argv[1] : "/dev/ttyUSB0";
    const auto        id1     = static_cast<uint8_t>(argc > 2 ? std::atoi(argv[2]) : 1);
    const auto        id2     = static_cast<uint8_t>(argc > 3 ? std::atoi(argv[3]) : 2);
    const int         baud    = argc > 4 ? std::atoi(argv[4]) : dxl::DEFAULT_BAUDRATE;
    const float       grab_ma = argc > 5 ? std::strtof(argv[5], nullptr) : 300.0f;

    if (id1 == id2) {
        std::cerr << "The two servos need different IDs.\n";
        return 1;
    }

    // No SA_RESTART: Ctrl+C interrupts the blocking read of stdin.
    struct sigaction sa {};
    sa.sa_handler = onSigint;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    try {
        DynamixelBus bus(device, baud);
        DynamixelServo a(bus, id1);
        DynamixelServo b(bus, id2);
        std::vector<DynamixelServo*> servos{&a, &b};

        for (auto* s : servos) {
            // 30 rpm top speed keeps the first test gentle.
            s->init(dxl::OperatingMode::Position, 30.0f);
            s->setGrabThreshold(grab_ma, 3);
        }
        std::cout << "Connected to IDs " << int(id1) << " and " << int(id2) << " on " << device
                  << " at " << baud << " bps. Grab threshold " << grab_ma << " mA.\n";

        std::string line;
        while (!g_quit) {
            std::cout << "\nGoal positions in degrees '<id" << int(id1) << "> <id" << int(id2)
                      << ">' (0-360), or 'q' to quit: " << std::flush;
            if (!std::getline(std::cin, line) || line == "q") break;

            std::istringstream in(line);
            float d1 = 0, d2 = 0;
            if (!(in >> d1 >> d2)) {
                std::cout << "Enter two numbers, e.g. 90 180\n";
                continue;
            }
            if (!syncSetPositions(bus, servos, {d1, d2})) {
                std::cout << "Send failed: " << bus.lastError() << "\n";
                continue;
            }

            for (int i = 0; i < POLL_CYCLES && !g_quit; ++i) {
                if (!syncUpdate(bus, servos) && i % PRINT_EVERY == 0)
                    std::cout << bus.lastError() << "\n";
                if (i % PRINT_EVERY == 0) {
                    printState(a);
                    printState(b);
                    std::printf("\n");
                }
                std::this_thread::sleep_for(POLL_PERIOD);
            }
        }

        for (auto* s : servos) s->release();
        std::cout << "\nTorque off. Exiting.\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
