#include "MacroManager.hpp"
#include <fstream>

namespace MacroManager {
bool save(std::filesystem::path const& file, std::vector<Press> const& presses) {
    std::ofstream out(file, std::ios::trunc);
    for (auto const& p : presses) out << p.start << ' ' << p.len << '\n';
    return out.good();
}

std::vector<Press> load(std::filesystem::path const& file) {
    std::ifstream in(file);
    std::vector<Press> out;
    Press p;
    while (in >> p.start >> p.len) out.push_back(p);
    return out;
}

// frame, X, Y, percentuale, tutti gli input (D = premuto, U = rilasciato)
void logDeath(std::filesystem::path const& file, int tick, float x, float y,
              float percent, std::vector<InputEvent> const& done) {
    std::ofstream out(file, std::ios::app);
    out << tick << ',' << x << ',' << y << ',' << percent << ',';
    for (size_t i = 0; i < done.size(); ++i)
        out << (done[i].down ? 'D' : 'U') << done[i].tick << ' ';
    out << '\n';
}
}
