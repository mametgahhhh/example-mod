#pragma once
#include "MacroManager.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <random>
#include <unordered_map>
#include <string>
#include <unordered_set>

class BotAI {
public:
    static BotAI& get();

    bool running = false;    // sta imparando
    bool playback = false;   // sta riproducendo la macro
    int safe = 60;           // tick da sopravvivere oltre l'ostacolo
    int window = 360;        // quanto prima della morte cerca i click
    int maxGen = 5;          // generazioni fallite prima di rifare il click precedente

    int clicks = 3;          // click a caso per tentativo
    int hold = 120;          // tenuta massima in tick

    enum Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing };
    Mode mode = Cube;        // modalita nel punto in cui clicca
    void sawMode(int tick, Mode m);
    bool dual = false, autoMode = true, logDeaths = true;
    int pop = 50, elite = 10;
    bool human = true;                  // click da persona vera
    int checkpoint() const { return m_until; }   // fin qui i click sono sicuri
    float best() const { return m_best; }

    void start(std::filesystem::path dir, int levelID, int jitter, int trials);
    bool play(std::filesystem::path dir, int levelID);
    void stop();

    void beginAttempt();
    std::vector<InputEvent> poll(int tick);
    bool passed(int tick) const;          // ostacolo superato
    void endAttempt(int tick, float x, float y, float percent, bool safe);
    void complete();
    std::string status() const;
    std::vector<InputEvent> macro(std::filesystem::path dir, int levelID) const;  // per l'export

private:
    enum class Phase { Probe, Search, Verify };
    struct Genome { std::vector<Press> p; int fit = 0; };
    struct Candidate { std::vector<Press> p; int wins = 0; bool swag = false; };
    struct Lock { size_t count; int until; int wall; std::vector<Candidate> others; };

        static constexpr int MIN_TESTED = 20;

    Phase m_phase = Phase::Probe;
    std::filesystem::path m_base;
    std::vector<Press> m_locked, m_tail;
    std::vector<InputEvent> m_events;
    std::vector<Genome> m_pop;
    std::vector<Candidate> m_cands;
    std::vector<Lock> m_history;
    bool m_fromAlts = false;   // sta provando le vie tenute da parte
    std::vector<std::vector<Press>> m_bad;   // scelte gia fallite
    bool isBad(std::vector<Press> const& p) const;
    std::unordered_set<size_t> m_tried, m_banned;
    std::mt19937 m_rng{std::random_device{}()};
    size_t m_cursor = 0, m_index = 0, m_cand = 0;
    int m_until = 0, m_wall = -1, m_gen = 0, m_tested = 0, m_trial = 0, m_jitter = 1;
    float m_best = 0.f;
    int m_trials = 20;
    std::chrono::steady_clock::time_point m_since;   // per il tempo stimato
    float m_from = -1.f;                             // % di partenza
    std::string eta() const;

    int rnd(int a, int b);
    std::filesystem::path file(char const* suffix) const;
    std::vector<Press> full(std::vector<Press> const& tail) const;
    static size_t hash(std::vector<Press> const& p);
    static std::vector<InputEvent> toEvents(std::vector<Press> p);
    Press randomPress();
    std::map<int, Mode> m_modes;                  // tick dei cambi di modalita
    std::unordered_map<uint64_t, int> m_dead;     // click gia morti -> tick della morte
    Mode modeAt(int tick) const;
    bool knownDead(std::vector<Press> const& p) const;
    void remember(int tick);
    int clickCount() const;
    bool continuous() const;            // wave, ship, swing
    int minLen() const;                 // 0 se i click umani sono spenti
    void humanize(std::vector<Press>& p) const;
    std::vector<Press> train(int from, int down, int up) const;
    void mutate(std::vector<Press>& p);
    void newPopulation();
    void evolve();
    void finishVerify();
    void backtrack();
};
