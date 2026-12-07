#ifndef PLAGUE_SIMULATOR_HEADER_HPP
#define PLAGUE_SIMULATOR_HEADER_HPP

#include <cstdint>
#include <random>
#include <vector>

struct SimConfig {
    float coughMargin = 0.1f;
    float progressRate = 0.02f;
    float transferProb = 0.3f;
    float maskedRatio = 0.4f;
    float jumpProb = 0.002f;

    int mapSize = 600;
    int populationSize = 3000;
    int range = 4;

    bool corpseHandle = true;
    bool airborne = true;
    bool randomProgress = true;

    float maskEffectiveness = 0.5f;
    float progressStdDev = 0.02f;
};

struct Pathogen {
    float severity = 0.0f;
    bool locked = true;
};

struct Person {
    float hp = 100.0f;
    int x = 0;
    int y = 0;
    Pathogen disease{};
    bool infected = false;
    bool coughing = false;
    bool masked = false;
    bool antibody = false;

    void infect();
    void cure();
};

class SpatialHashGrid {
public:
    void init(int populationSize, int cellSize);
    void clear();
    void insert(int personIdx, int x, int y);

    inline int cellCoord(int v) const {
        return v >= 0 ? (v / cellSize_) : ((v - cellSize_ + 1) / cellSize_);
    }

    inline uint32_t hashCell(int cx, int cy) const {
        return (static_cast<uint32_t>(cx) * 73856093u ^
                static_cast<uint32_t>(cy) * 19349663u) & bucketMask_;
    }

    int headOf(uint32_t bucket) const { return head_[bucket]; }
    int nextOf(int idx) const { return next_[idx]; }

private:
    int cellSize_ = 1;
    uint32_t bucketMask_ = 0;
    std::vector<int> head_;
    std::vector<int> next_;
    std::vector<uint32_t> touchedBuckets_;
};

class Simulation {
public:
    explicit Simulation(const SimConfig& config, uint32_t seed = 0);
    void step();
    void serializeFrameJson(std::string& out, double stepMs) const;

    int iteration() const { return iteration_; }

private:
    void movePerson(Person& p);
    void actPathogen(Person& host);

    SimConfig cfg_;
    int iteration_ = 0;
    int jumpThreshold_ = 0;
    int transferThresh_[3] = {0, 0, 0};

    std::mt19937 rng_;
    std::normal_distribution<float> normalDist_;
    std::vector<Person> population_;
    SpatialHashGrid vulnerableGrid_;
};

#endif // PLAGUE_SIMULATOR_HEADER_HPP
