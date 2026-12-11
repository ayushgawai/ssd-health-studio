#include "core/simulator.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
constexpr char usage[] =
    "ssd-health-cli health [--device PATH | --inject read]\n"
    "ssd-health-cli simulate COUNT\n"
    "ssd-health-cli update IMAGE SHA256 [--inject download|corrupt|commit]\n";

std::string quotedField(const std::string& text) {
    // Identify fields have already been normalized to printable ASCII.
    std::ostringstream out;
    out << std::quoted(text);
    return out.str();
}

void health(ssd::Drive& drive, bool simulated) {
    const auto [id, h] = ssd::poll(drive);
    std::cout << "{\"backend\":\"" << (simulated ? "simulated" : "native")
              << "\",\"model\":" << quotedField(id.model)
              << ",\"serial\":" << quotedField(id.serial) << ",\"firmware\":" << quotedField(id.revision)
              << ",\"percentage_used\":" << h.percentageUsed << ",\"temperature_c\":";
    if (h.temperatureC) std::cout << std::fixed << std::setprecision(2) << *h.temperatureC;
    else std::cout << "null";
    std::cout << ",\"available_spare\":" << h.availableSpare << ",\"media_errors\":"
              << quotedField(h.mediaErrors) << ",\"power_on_hours\":" << quotedField(h.powerOnHours) << "}\n";
}

void simulate(ssd::Drive& drive, std::string_view input) {
    unsigned count = 0;
    const auto [end, ec] = std::from_chars(input.data(), input.data() + input.size(), count);
    if (ec != std::errc{} || end != input.data() + input.size() || !count || count > 1000000)
        throw std::invalid_argument("COUNT must be an integer from 1 to 1000000");
    double low = 1e6, high = -1e6;
    const auto begin = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < count; ++i) {
        double celsius = ssd::poll(drive).health.temperatureC.value();
        low = std::min(low, celsius);
        high = std::max(high, celsius);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::cout << "{\"samples\":" << count << ",\"payload_bytes\":" << count * std::uint64_t(ssd::smartSize + ssd::identifySize)
              << std::fixed << std::setprecision(2) << ",\"min_temperature_c\":" << low
              << ",\"max_temperature_c\":" << high << ",\"elapsed_ms\":" << seconds * 1000
              << std::setprecision(0) << ",\"polls_per_sec\":" << (seconds > 0 ? count / seconds : 0) << "}\n";
}
}

int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        if (args == std::vector<std::string>{"--help"}) {
            std::cout << usage;
            return 0;
        }
        ssd::SimulatedDrive sim;
        if (args == std::vector<std::string>{"health", "--inject", "read"}) {
            sim.inject(ssd::Fault::Read);
            health(sim, true);
        } else if (args == std::vector<std::string>{"health"}) {
            health(sim, true);
        } else if (args.size() == 3 && args[0] == "health" && args[1] == "--device" && !args[2].empty()) {
            health(*ssd::openNative(args[2]), false);
        } else if (args.size() == 2 && args[0] == "simulate") {
            simulate(sim, args[1]);
        } else if ((args.size() == 3 || args.size() == 5) && args[0] == "update") {
            if (args.size() == 5) {
                if (args[3] != "--inject") throw std::invalid_argument("Expected --inject");
                if (args[4] == "download") sim.inject(ssd::Fault::Download);
                else if (args[4] == "corrupt") sim.inject(ssd::Fault::Corrupt);
                else if (args[4] == "commit") sim.inject(ssd::Fault::Commit);
                else throw std::invalid_argument("Unknown update fault");
            }
            const auto result = ssd::update(sim, ssd::readImage(args[1]), args[2]);
            std::cout << "{\"backend\":\"simulated\",\"stages\":[";
            bool first = true;
            for (auto stage : result.stages) {
                if (!first) std::cout << ',';
                std::cout << '"' << ssd::stageName(stage) << '"';
                first = false;
            }
            std::cout << "],\"active_slot\":" << sim.activeSlot() << "}\n";
            if (!result.succeeded()) throw std::runtime_error(result.error);
        } else {
            throw std::invalid_argument("Invalid command");
        }
        return 0;
    } catch (const std::invalid_argument& e) {
        std::cerr << e.what() << '\n' << usage;
        return 2;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
