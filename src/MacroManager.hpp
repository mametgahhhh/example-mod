#pragma once
#include <filesystem>
#include <vector>

struct Press { int start; int len; };            // in tick (240 = 1 secondo)
struct InputEvent { int tick; bool down; };

namespace MacroManager {
    bool save(std::filesystem::path const& file, std::vector<Press> const& presses);
    std::vector<Press> load(std::filesystem::path const& file);
    void logDeath(std::filesystem::path const& file, int tick, float x, float y,
                  float percent, std::vector<InputEvent> const& done);
}
