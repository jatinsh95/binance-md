#include "config.hpp"
#include <stdexcept>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <iostream>

namespace blc {

static void usage(const char* prog) {
    std::cerr <<
        "Usage: " << prog << " [OPTIONS]\n"
        "  --venue   spot|usdm          (default: spot)\n"
        "  --symbols SYM1,SYM2,...      e.g. BTCUSDT,ETHUSDT\n"
        "  --output-dir DIR             (default: ./output)\n"
        "  --duration SECONDS           0 = run until SIGINT (default)\n"
        "  --replay FILE                replay market_data CSV instead of live\n";
}

Config parse_args(int argc, char** argv) {
    Config cfg;
    for (int i = 1; i < argc; ++i) {
        auto eq = [&](const char* flag) { return std::strcmp(argv[i], flag) == 0; };
        auto next = [&]() -> const char* {
            if (i + 1 >= argc) throw std::runtime_error(std::string("Missing arg for ") + argv[i]);
            return argv[++i];
        };

        if (eq("--venue")) {
            std::string v = next();
            if (v == "spot")      cfg.venue = Venue::Spot;
            else if (v == "usdm") cfg.venue = Venue::UsdM;
            else throw std::runtime_error("Unknown venue: " + v);
        } else if (eq("--symbols")) {
            std::string s = next();
            std::istringstream ss(s);
            std::string tok;
            while (std::getline(ss, tok, ',')) {
                // Uppercase
                std::transform(tok.begin(), tok.end(), tok.begin(), ::toupper);
                if (!tok.empty()) cfg.symbols.push_back(tok);
            }
        } else if (eq("--output-dir")) {
            cfg.output_dir = next();
        } else if (eq("--duration")) {
            cfg.duration_s = std::stoi(next());
        } else if (eq("--replay")) {
            cfg.replay_mode = true;
            cfg.replay_file = next();
        } else if (eq("-h") || eq("--help")) {
            usage(argv[0]);
            std::exit(0);
        } else {
            throw std::runtime_error(std::string("Unknown flag: ") + argv[i]);
        }
    }

    if (!cfg.replay_mode && cfg.symbols.empty())
        throw std::runtime_error("--symbols is required");
    return cfg;
}

} // namespace blc
