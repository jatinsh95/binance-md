#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace blc {

enum class Venue : uint8_t {
    Spot = 0,
    UsdM = 1,
};

struct Config {
    Venue            venue        = Venue::Spot;
    std::vector<std::string> symbols;   // uppercase, e.g. "BTCUSDT"
    std::string      output_dir  = "./output";
    int              duration_s  = 0;    // 0 = run until SIGINT
    bool             replay_mode = false;
    std::string      replay_file;       // market_data CSV to replay

    // Derived
    std::string venue_str() const { return venue == Venue::Spot ? "spot" : "usdm"; }
};

Config parse_args(int argc, char** argv);

} // namespace blc
