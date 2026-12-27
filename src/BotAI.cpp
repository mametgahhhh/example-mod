#include "BotAI.hpp"
#include <algorithm>
#include <fstream>

// impronta di una sequenza di input, stabile anche dopo aver chiuso il gioco
static constexpr uint64_t SEED = 1469598103934665603ull;
static uint64_t step(uint64_t h, InputEvent const& e) {
    return (h ^ static_cast<uint64_t>(e.tick * 2 + e.down + 1)) * 1099511628211ull;
}

BotAI& BotAI::get() { static BotAI bot; return bot; }

int BotAI::rnd(int a, int b) { return std::uniform_int_distribution<int>(a, std::max(a, b))(m_rng); }

std::filesystem::path BotAI::file(char const* suffix) const {
    auto f = m_base;
    f += suffix;
    return f;
}

void BotAI::start(std::filesystem::path dir, int levelID, int jitter, int trials) {
    stop();
    auto base = dir / ("level_" + std::to_string(levelID));
    bool sameLevel = base == m_base;
    m_base = base;
    m_jitter = jitter;
    m_trials = trials;
    m_locked = MacroManager::load(file("_locked.macro"));   // riprende i progressi
    m_until = 0;
    for (auto const& p : m_locked) m_until = std::max(m_until, p.start + p.len + 1);
    if (!sameLevel || (!m_history.empty() && m_history.back().count >= m_locked.size())) {
        m_history.clear(); m_banned.clear(); m_bad.clear();
    }
    m_tried.clear(); m_fromAlts = false;
    m_modes.clear(); m_dead.clear();
    std::ifstream dead(file("_dead.macro"));
    uint64_t key; int at;
    while (dead >> key >> at) m_dead[key] = std::max(m_dead[key], at);
    m_phase = Phase::Probe; m_wall = -1; m_best = 0.f;
    running = true;
    m_since = std::chrono::steady_clock::now();
    m_from = -1.f;
}

bool BotAI::play(std::filesystem::path dir, int levelID) {
    stop();
    m_base = dir / ("level_" + std::to_string(levelID));
    auto macro = MacroManager::load(file("_final.macro"));
    if (macro.empty()) macro = MacroManager::load(file("_best.macro"));
    if (macro.empty()) return false;
    m_events = toEvents(macro);
    m_cursor = 0;
    playback = true;
    return true;
}

std::vector<InputEvent> BotAI::macro(std::filesystem::path dir, int levelID) const {
    auto base = (dir / ("level_" + std::to_string(levelID))).string();
    auto p = MacroManager::load(base + "_final.macro");
    if (p.empty()) p = MacroManager::load(base + "_best.macro");
    return toEvents(p);
}

void BotAI::stop() { running = playback = false; }

std::vector<Press> BotAI::full(std::vector<Press> const& tail) const {
    auto all = m_locked;
    all.insert(all.end(), tail.begin(), tail.end());
    return all;
}

std::vector<InputEvent> BotAI::toEvents(std::vector<Press> p) {
    std::sort(p.begin(), p.end(), [](auto& a, auto& b) { return a.start < b.start; });
    std::vector<InputEvent> out;
    int free = 0;
    for (auto const& press : p) {
        int down = std::max(press.start, free);
        int up = down + std::max(1, press.len);
        out.push_back({down, true});
        out.push_back({up, false});
        free = up + 1;
    }
    return out;
}

size_t BotAI::hash(std::vector<Press> const& p) {
    std::string s;
    for (auto const& e : toEvents(p)) s += std::to_string(e.tick) + ';';
    return std::hash<std::string>{}(s);
}

void BotAI::beginAttempt() {
    m_cursor = 0;
    if (playback) return;
    m_tail.clear();
    if (m_phase == Phase::Search) m_tail = m_pop[m_index].p;
    if (m_phase == Phase::Verify) {
        m_tail = m_cands[m_cand].p;
        for (auto& p : m_tail) {   // simula piccoli errori di timing
            p.start = std::max(m_until, p.start + rnd(-m_jitter, m_jitter));
            p.len = std::max(1, p.len + rnd(-m_jitter, m_jitter));
        }
    }
    m_events = toEvents(full(m_tail));
}

std::vector<InputEvent> BotAI::poll(int tick) {
    std::vector<InputEvent> out;
    while (m_cursor < m_events.size() && m_events[m_cursor].tick <= tick)
        out.push_back(m_events[m_cursor++]);
    return out;
}

bool BotAI::passed(int tick) const {
    return running && m_phase != Phase::Probe && tick >= m_wall + safe;
}

// ogni modalita vuole click di durata diversa
Press BotAI::randomPress() {
    int lo = std::max(m_until, m_wall - window);
    int start = rnd(lo, m_wall);
    mode = modeAt(start);              // modalita in cui cade il click
    int len = rnd(0, 3) == 0 ? rnd(25, hold) : rnd(2, 24);     // cube
    if (autoMode) switch (mode) {
        case Ship: case Swing: len = rnd(5, hold); break;       // tenute
        case Robot: len = rnd(2, std::min(hold, 90)); break;
        case Wave: len = rnd(3, 40); break;
        case Ufo: len = rnd(2, 6); break;                       // tocchi
        case Ball: case Spider: len = rnd(2, 4); break;
        default: break;
    }
    return {start, len};
}

int BotAI::clickCount() const {
    int n = clicks;
    if (autoMode) {
        if (mode == Wave) n *= 4;
        else if (mode == Ship || mode == Swing || mode == Ufo) n *= 3;
        if (dual) n += 2;
    }
    return n;
}

void BotAI::mutate(std::vector<Press>& p) {
    if (p.empty()) { p.push_back(randomPress()); return; }
    // di solito cambia il click piu vicino al punto di morte
    size_t i = rnd(0, static_cast<int>(p.size()) - 1);
    if (rnd(0, 2) > 0)
        for (size_t k = 0; k < p.size(); ++k)
            if (std::abs(p[k].start - m_wall) < std::abs(p[i].start - m_wall)) i = k;
    switch (rnd(0, 6)) {
        case 0: p[i].start -= rnd(1, 20); break;                      // prima
        case 1: p[i].start += rnd(1, 20); break;                      // dopo
        case 2: p[i].len += rnd(1, 30); break;                        // tieni di piu
        case 3: p[i].len -= rnd(1, 20); break;                        // tieni di meno
        case 4: p.push_back({p[i].start + p[i].len + rnd(2, 30), rnd(2, 15)}); break; // doppio
        case 5: p.erase(p.begin() + i); return;                       // nessun click
        default: p.push_back(randomPress()); return;
    }
    if (i < p.size()) {
        p[i].start = std::max(m_until, p[i].start);
        p[i].len = std::max(1, p[i].len);
    }
}

bool BotAI::continuous() const {
    return autoMode && (mode == Wave || mode == Ship || mode == Swing);
}

// durata minima di un click umano; si toglie se il bot fatica (frame perfect)
int BotAI::minLen() const {
    if (!human || m_gen >= 2) return 0;
    return continuous() ? 8 : 14;
}

void BotAI::humanize(std::vector<Press>& p) const {
    int len = minLen();
    if (!len) return;
    std::sort(p.begin(), p.end(), [](auto& a, auto& b) { return a.start < b.start; });
    std::vector<Press> out;
    int free = 0;
    for (auto press : p) {
        press.len = std::max(press.len, len);
        if (press.start < free) continue;       // troppo vicino: niente spam
        out.push_back(press);
        free = press.start + press.len + len;
    }
    p = std::move(out);
}

// ritmo premi/rilascia, per wave e ship
std::vector<Press> BotAI::train(int from, int down, int up) const {
    std::vector<Press> out;
    for (int t = from; t < m_wall + safe && out.size() < 40; t += down + up) out.push_back({t, down});
    return out;
}

BotAI::Mode BotAI::modeAt(int tick) const {
    auto it = m_modes.upper_bound(tick);
    return it == m_modes.begin() ? Cube : std::prev(it)->second;
}

void BotAI::sawMode(int tick, Mode m) {
    if (modeAt(tick) != m) m_modes[tick] = m;
}

// vero se questi click ripetono esattamente una morte gia vista
bool BotAI::knownDead(std::vector<Press> const& p) const {
    auto events = toEvents(p);
    uint64_t h = SEED;
    for (size_t k = 0; k <= events.size(); ++k) {
        auto it = m_dead.find(h);
        if (it != m_dead.end() && (k == events.size() || events[k].tick > it->second)) return true;
        if (k < events.size()) h = step(h, events[k]);
    }
    return false;
}

void BotAI::remember(int tick) {
    uint64_t h = SEED;
    for (size_t i = 0; i < m_cursor; ++i) h = step(h, m_events[i]);
    if (m_cursor < m_events.size()) tick = std::min(tick, m_events[m_cursor].tick - 1);
    auto& last = m_dead[h];
    if (tick <= last) return;
    last = tick;
    std::ofstream(file("_dead.macro"), std::ios::app) << h << ' ' << tick << '\n';
}

void BotAI::newPopulation() {
    m_pop.assign(pop, {});
    m_index = 0; m_gen = 0; m_tested = 0;
    for (int i = 1; i < pop; ++i) {   // la numero 0 e "nessun click"
        auto& g = m_pop[i].p;
        if (continuous() && i < pop * 2 / 3) {          // ritmi diversi
            g = train(std::max(m_until, m_wall - window + rnd(0, 60)), rnd(8, 40), rnd(8, 40));
        } else if (!continuous() && i <= 32) {          // un click, sempre piu indietro
            int start = std::max(m_until, m_wall - 6 * ((i + 1) / 2));
            g.push_back({start, i % 2 ? std::max(6, minLen()) : std::min(hold, 60)});
        } else {
            for (int n = rnd(1, clickCount()); n > 0; --n) g.push_back(randomPress());
        }
        humanize(g);
        for (int t = 0; t < 30 && knownDead(full(g)); ++t) { mutate(g); humanize(g); }
    }
    m_cands.clear(); m_tried.clear();
}

void BotAI::evolve() {
    std::stable_sort(m_pop.begin(), m_pop.end(), [](auto& a, auto& b) { return a.fit > b.fit; });
    for (int i = elite; i < pop; ++i) {
        std::vector<Press> child;
        for (int attempt = 0; attempt < 20; ++attempt) {
            auto const& a = m_pop[rnd(0, elite - 1)].p;
            auto const& b = m_pop[rnd(0, elite - 1)].p;
            int cut = rnd(std::max(m_until, m_wall - window), m_wall);
            child.clear();
            for (auto const& p : a) if (p.start < cut) child.push_back(p);
            for (auto const& p : b) if (p.start >= cut) child.push_back(p);
            for (int n = rnd(1, 3); n > 0; --n) mutate(child);
            humanize(child);
            if (!m_tried.count(hash(child)) && !knownDead(full(child))) break;   // non ripetere errori
        }
        m_pop[i] = {child, 0};
    }
    m_index = elite;   // le migliori sono gia state provate
    ++m_gen;
}

void BotAI::finishVerify() {
    Candidate const* best = nullptr;
    for (auto const& c : m_cands) {
        if (c.swag) m_banned.insert(hash(c.p));   // SWAG ROUTE
        else if (c.wins * 2 >= m_trials && (!best || c.wins > best->wins)) best = &c;
    }
    if (!best) {
        m_cands.clear();
        if (m_fromAlts) {          // nessuna alternativa valida: cerca da capo
            m_fromAlts = false;
            m_phase = Phase::Probe;
        } else {
            m_phase = Phase::Search;
            evolve();
            if (m_gen >= maxGen) backtrack();
        }
        return;
    }
    // blocca solo i click fino a ostacolo superato
    int limit = m_wall + safe, until = m_until;
    std::vector<Candidate> others;   // le altre vie trovate, per dopo
    for (auto const& cd : m_cands)
        if (&cd != best && !cd.swag) others.push_back({cd.p});
    m_history.push_back({m_locked.size(), m_until, m_wall, std::move(others)});
    m_fromAlts = false;
    for (auto const& p : best->p)
        if (p.start < limit) {
            m_locked.push_back(p);
            until = std::max(until, p.start + p.len + 1);
        }
    m_until = until;
    MacroManager::save(file("_locked.macro"), m_locked);
    m_phase = Phase::Probe;
}

// uguale (o quasi: entro 3 tick) a una scelta che portava in un vicolo cieco
bool BotAI::isBad(std::vector<Press> const& p) const {
    for (auto const& bad : m_bad) {
        size_t found = 0;
        for (auto const& b : bad)
            for (auto const& a : p)
                if (std::abs(a.start - b.start) <= 3 && std::abs(a.len - b.len) <= 3) { ++found; break; }
        if (!bad.empty() && found == bad.size()) return true;
    }
    return false;
}

void BotAI::backtrack() {
    m_gen = 0;
    m_fromAlts = false;
    std::vector<Candidate> others;
    int wall = -1;
    if (m_locked.empty()) { m_phase = Phase::Probe; return; }
    size_t count = m_locked.size() - 1;              // dopo un riavvio: toglie l'ultimo click
    int until = 0;
    if (!m_history.empty()) {
        count = m_history.back().count;
        until = m_history.back().until;
        wall = m_history.back().wall;
        others = std::move(m_history.back().others);
        m_history.pop_back();
    } else {
        for (size_t i = 0; i < count; ++i)
            until = std::max(until, m_locked[i].start + m_locked[i].len + 1);
    }
    if (count < m_locked.size())
        m_bad.emplace_back(m_locked.begin() + count, m_locked.end());
    m_locked.resize(count);
    m_until = until;
    MacroManager::save(file("_locked.macro"), m_locked);
    std::erase_if(others, [&](Candidate const& cd) { return isBad(cd.p); });
    if (others.empty()) { m_phase = Phase::Probe; return; }
    m_cands = std::move(others);      // riusa le vie gia trovate, senza ricercarle
    m_wall = wall;
    m_cand = 0; m_trial = 0;
    m_fromAlts = true;
    m_phase = Phase::Verify;
}

void BotAI::endAttempt(int tick, float x, float y, float percent, bool safe) {
    if (!running) return;
    if (m_from < 0) m_from = percent;
    if (percent > m_best) {
        m_best = percent;
        MacroManager::save(file("_best.macro"), full(m_tail));
    }
    if (!safe) remember(tick);
    if (!safe && logDeaths) {
        std::vector<InputEvent> done(m_events.begin(), m_events.begin() + m_cursor);
        MacroManager::logDeath(file("_deaths.csv"), tick, x, y, percent, done);
    }
    // i click bloccati non funzionano piu: li corregge da solo
    if (m_phase == Phase::Probe && !m_history.empty() && tick < m_history.back().wall) {
        backtrack();
    } else if (m_phase == Phase::Probe) {
        m_wall = tick;
        mode = modeAt(std::max(0, tick - 60));
        m_phase = Phase::Search;
        newPopulation();
    } else if (m_phase == Phase::Search) {
        auto const& g = m_pop[m_index];
        size_t h = hash(g.p);
        m_pop[m_index].fit = safe ? m_wall + safe : tick;
        m_tried.insert(h);
        ++m_tested;
        bool known = std::any_of(m_cands.begin(), m_cands.end(),
                                 [&](auto& c) { return hash(c.p) == h; });
        if (safe && !known && !m_banned.count(h) && !isBad(g.p)) m_cands.push_back({g.p, 0});
        ++m_index;
        bool full_ = m_index >= m_pop.size();
        if (!m_cands.empty() && m_tested >= MIN_TESTED && (m_cands.size() >= 3 || full_)) {
            m_phase = Phase::Verify;
            m_cand = 0; m_trial = 0;
        } else if (full_) {
            evolve();
            if (m_gen >= maxGen && m_cands.empty()) backtrack();
        }
    } else {
        auto& cand = m_cands[m_cand];
        cand.wins += safe;
        ++m_trial;
        if (m_jitter == 0) { cand.wins = safe ? m_trials : 0; m_trial = m_trials; }  // identici: basta 1
        int need = (m_trials + 1) / 2, bestWins = 0;
        for (size_t i = 0; i < m_cand; ++i) bestWins = std::max(bestWins, m_cands[i].wins);
        cand.swag = m_trial - cand.wins > m_trials - need;   // non puo piu arrivare al 50%
        bool useless = bestWins >= need && cand.wins + (m_trials - m_trial) <= bestWins;
        if (m_trial >= m_trials || cand.swag || useless) {
            bool perfect = cand.wins == m_trials;            // imbattibile
            m_trial = 0;
            if (++m_cand >= m_cands.size() || perfect) finishVerify();
        }
    }
}

void BotAI::complete() {
    if (running) {
        auto all = full(m_tail);
        MacroManager::save(file("_final.macro"), all);
    }
    stop();
}

// stima grezza: suppone di avanzare allo stesso ritmo avuto finora
std::string BotAI::eta() const {
    using namespace std::chrono;
    float done = m_best - m_from;
    auto sec = duration_cast<seconds>(steady_clock::now() - m_since).count();
    if (m_from < 0 || done < 1.f || sec < 30) return "stima --";
    int min = static_cast<int>(sec * (100.f - m_best) / done / 60.f) + 1;
    if (min < 60) return "stima " + std::to_string(min) + " min";
    return "stima " + std::to_string(min / 60) + " h " + std::to_string(min % 60) + " min";
}

std::string BotAI::status() const {
    std::string s = eta() + " | Best " + std::to_string(static_cast<int>(m_best)) + "% | ";
    if (m_phase == Phase::Probe) return s + "cerco ostacolo";
    if (m_phase == Phase::Search) return s + "gen " + std::to_string(m_gen) + " #" + std::to_string(m_index + 1);
    return s + "test " + std::to_string(m_trial + 1) + "/" + std::to_string(m_trials) + " via " + std::to_string(m_cand + 1);
}
