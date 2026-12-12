#include "car_engine_sound.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

// Input is the numerical output of the stock sound controller using stock
// engine and gearbox telemetry for each of these fixed ticks.
int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("car_engine_sound_checks retail-control.csv");
    std::ifstream csv(argv[1]);
    std::string line;
    if (!std::getline(csv, line)) throw std::runtime_error("Missing retail recording");
    unsigned rows = 0, mismatches = 0, shifts = 0;
    double maxError = 0., sumSquared = 0., crossfadeError = 0.;
    CarEngineSoundControl state;
    CarSoundRandom random;
    while (std::getline(csv, line)) {
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream stream(line);
        int which, tick, active, gear, owner, cue;
        std::uint32_t rng;
        float clock, rpm, clutch, speed, curve, unloaded, loaded, jitter;
        if (!(stream >> which >> tick >> clock >> rpm >> active >> clutch >> gear >> speed >> owner >>
              curve >> unloaded >> loaded >> cue >> jitter >> rng)) throw std::runtime_error("Corrupt reference row");
        if (!tick) { state = {}; random.state = 21477; }
        const auto out = state.advance({rpm, clutch, speed, clock, gear, owner, active != 0}, random);
        const double error = std::abs(double(out.envelope) - curve);
        if (error > maxError && error > .00001 && mismatches < 6)
            std::cerr << which << " " << tick << ": " << out.envelope << " original " << curve << "\n";
        maxError = std::max(maxError, error);
        sumSquared += error * error;
        crossfadeError = std::max({crossfadeError, std::abs(double(unloaded)-out.unloaded),
                                   std::abs(double(loaded)-out.loaded)});
        mismatches += (cue != int(out.playShift) || rng != random.state);
        shifts += out.playShift;
        ++rows;
    }
    std::cout << rows << " ticks, " << shifts << " shifts, " << mismatches << " cue/RNG mismatches, "
              << crossfadeError << " largest crossfade error, RPM envelope: max " << maxError
              << ", RMS " << std::sqrt(sumSquared / rows) << "\n";
    return rows && !mismatches && maxError < .00001 && crossfadeError < .000001 ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 2;
}
