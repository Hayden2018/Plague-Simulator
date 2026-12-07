#include "header.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

namespace {

inline void appendInt(std::string& out, int value) {
    char buf[16];
    auto res = std::to_chars(buf, buf + sizeof(buf), value);
    out.append(buf, res.ptr);
}

inline void appendCoords(std::string& out, const std::vector<int>& coords) {
    out.push_back('[');
    for (size_t i = 0; i < coords.size(); ++i) {
        if (i > 0) out.push_back(',');
        appendInt(out, coords[i]);
    }
    out.push_back(']');
}

} // namespace

void Person::infect() {
    infected = true;
    coughing = false;
    disease.severity = 0.0f;
    disease.locked = true;
}

void Person::cure() {
    antibody = true;
    infected = false;
    coughing = false;
    disease.severity = 0.0f;
    disease.locked = true;
}

void SpatialHashGrid::init(int populationSize, int cellSize) {
    cellSize_ = std::max(1, cellSize);
    uint32_t bucketCount = 1024;
    const uint32_t target = static_cast<uint32_t>(std::max(populationSize, 1)) * 2u;
    while (bucketCount < target && bucketCount < (1u << 22)) {
        bucketCount <<= 1;
    }
    bucketMask_ = bucketCount - 1u;
    head_.assign(bucketCount, -1);
    next_.assign(static_cast<size_t>(std::max(populationSize, 1)), -1);
    touchedBuckets_.reserve(static_cast<size_t>(std::max(populationSize, 1)));
}

void SpatialHashGrid::clear() {
    for (uint32_t b : touchedBuckets_) {
        head_[b] = -1;
    }
    touchedBuckets_.clear();
}

void SpatialHashGrid::insert(int personIdx, int x, int y) {
    const uint32_t b = hashCell(cellCoord(x), cellCoord(y));
    if (head_[b] == -1) {
        touchedBuckets_.push_back(b);
    }
    next_[personIdx] = head_[b];
    head_[b] = personIdx;
}

Simulation::Simulation(const SimConfig& config, uint32_t seed)
    : cfg_(config),
      jumpThreshold_(static_cast<int>(std::lround(std::clamp(config.jumpProb, 0.0f, 1.0f) * 10000.0f))),
      rng_(seed == 0 ? std::random_device{}() : seed),
      normalDist_(std::max(0.0f, config.progressRate), std::max(config.progressStdDev, 1e-6f)) {

    cfg_.progressRate = std::max(0.0f, cfg_.progressRate);
    cfg_.progressStdDev = std::max(0.0f, cfg_.progressStdDev);
    cfg_.transferProb = std::clamp(cfg_.transferProb, 0.0f, 1.0f);
    cfg_.maskedRatio = std::clamp(cfg_.maskedRatio, 0.0f, 1.0f);
    cfg_.maskEffectiveness = std::clamp(cfg_.maskEffectiveness, 0.0f, 1.0f);
    cfg_.mapSize = std::max(10, cfg_.mapSize);
    cfg_.populationSize = std::clamp(cfg_.populationSize, 1, 100000);
    cfg_.range = std::max(1, cfg_.range);

    const float pass = 1.0f - cfg_.maskEffectiveness;
    transferThresh_[0] = static_cast<int>(std::lround(cfg_.transferProb * 10000.0f));
    transferThresh_[1] = static_cast<int>(std::lround(cfg_.transferProb * pass * 10000.0f));
    transferThresh_[2] = static_cast<int>(std::lround(cfg_.transferProb * pass * pass * 10000.0f));

    const int maxRange = cfg_.airborne ? (cfg_.range * 2) : cfg_.range;
    vulnerableGrid_.init(cfg_.populationSize, maxRange);

    population_.resize(static_cast<size_t>(cfg_.populationSize));
    std::uniform_int_distribution<int> coordDist(0, cfg_.mapSize - 1);
    std::uniform_int_distribution<int> probDist(0, 9999);
    const int maskThreshold = static_cast<int>(cfg_.maskedRatio * 10000.0f);

    for (Person& p : population_) {
        p.hp = 100.0f;
        p.x = coordDist(rng_);
        p.y = coordDist(rng_);
        p.masked = probDist(rng_) < maskThreshold;
        p.infected = false;
        p.coughing = false;
        p.antibody = false;
    }

    std::uniform_int_distribution<int> sourceDist(0, cfg_.populationSize - 1);
    population_[static_cast<size_t>(sourceDist(rng_))].infect();
}

void Simulation::movePerson(Person& p) {
    const uint32_t r = rng_();
    if (static_cast<int>(r % 10000u) < jumpThreshold_) {
        p.x = static_cast<int>(rng_() % static_cast<uint32_t>(cfg_.mapSize));
        p.y = static_cast<int>(rng_() % static_cast<uint32_t>(cfg_.mapSize));
    } else {
        const int dx = ((r >> 16) & 1u) ? 2 : -2;
        const int dy = ((r >> 17) & 1u) ? 2 : -2;
        p.x += dx;
        p.y += dy;
    }
    if (p.infected) {
        p.disease.locked = false;
    }
}

void Simulation::actPathogen(Person& host) {
    if (host.disease.locked) {
        return;
    }

    if (cfg_.randomProgress && cfg_.progressStdDev > 0.0f) {
        host.disease.severity += normalDist_(rng_);
    } else {
        host.disease.severity += cfg_.progressRate;
    }

    if (host.disease.severity > cfg_.coughMargin) {
        host.coughing = true;
    }

    if (host.disease.severity < 0.0f) {
        host.cure();
        return;
    }

    host.hp -= host.disease.severity;

    const int effRange = (host.disease.severity > cfg_.coughMargin && cfg_.airborne)
                             ? (cfg_.range * 2)
                             : cfg_.range;
    const int effRangeSq = effRange * effRange;

    const int cx = vulnerableGrid_.cellCoord(host.x);
    const int cy = vulnerableGrid_.cellCoord(host.y);

    for (int ox = -1; ox <= 1; ++ox) {
        for (int oy = -1; oy <= 1; ++oy) {
            const uint32_t bucket = vulnerableGrid_.hashCell(cx + ox, cy + oy);
            for (int idx = vulnerableGrid_.headOf(bucket); idx != -1; idx = vulnerableGrid_.nextOf(idx)) {
                Person& target = population_[static_cast<size_t>(idx)];
                if (target.infected || target.antibody) {
                    continue;
                }
                const int dx = host.x - target.x;
                const int dy = host.y - target.y;
                if ((dx * dx + dy * dy) > effRangeSq) {
                    continue;
                }
                const int maskedCount = (host.masked ? 1 : 0) + (target.masked ? 1 : 0);
                const int thresh = transferThresh_[maskedCount];
                if (thresh > 0 && static_cast<int>(rng_() % 10000u) < thresh) {
                    target.infect();
                }
            }
        }
    }
}

void Simulation::step() {
    // 1. Move living people and unlock existing infections for this tick.
    for (Person& p : population_) {
        if (p.hp > 0.0f) {
            movePerson(p);
        }
    }

    // 2. Index currently vulnerable individuals into the O(1) spatial hash grid.
    vulnerableGrid_.clear();
    const int n = static_cast<int>(population_.size());
    for (int i = 0; i < n; ++i) {
        const Person& p = population_[static_cast<size_t>(i)];
        if (!p.infected && !p.antibody) {
            vulnerableGrid_.insert(i, p.x, p.y);
        }
    }

    // 3. Advance pathogen progression and neighborhood transmission.
    for (Person& p : population_) {
        if (p.infected && (!cfg_.corpseHandle || p.hp > 0.0f)) {
            actPathogen(p);
        }
    }

    ++iteration_;
}

void Simulation::serializeFrameJson(std::string& out, double stepMs) const {
    std::vector<int> healthy;
    std::vector<int> immune;
    std::vector<int> infected;
    std::vector<int> coughing;
    std::vector<int> dead;

    const size_t n = population_.size();
    healthy.reserve(n * 2);
    immune.reserve(n / 2);
    infected.reserve(n / 2);
    coughing.reserve(n / 2);
    dead.reserve(n / 2);

    int minX = 0, maxX = cfg_.mapSize;
    int minY = 0, maxY = cfg_.mapSize;

    for (const Person& p : population_) {
        if (p.x < minX) minX = p.x;
        if (p.x > maxX) maxX = p.x;
        if (p.y < minY) minY = p.y;
        if (p.y > maxY) maxY = p.y;

        if (p.hp <= 0.0f) {
            dead.push_back(p.x);
            dead.push_back(p.y);
        } else if (p.infected) {
            if (p.coughing) {
                coughing.push_back(p.x);
                coughing.push_back(p.y);
            } else {
                infected.push_back(p.x);
                infected.push_back(p.y);
            }
        } else if (p.antibody) {
            immune.push_back(p.x);
            immune.push_back(p.y);
        } else {
            healthy.push_back(p.x);
            healthy.push_back(p.y);
        }
    }

    out.clear();
    out.reserve(n * 10 + 256);

    const int hCount = static_cast<int>(healthy.size() / 2);
    const int rCount = static_cast<int>(immune.size() / 2);
    const int iCount = static_cast<int>(infected.size() / 2);
    const int cCount = static_cast<int>(coughing.size() / 2);
    const int dCount = static_cast<int>(dead.size() / 2);

    out.append("{\"iter\":");
    appendInt(out, iteration_);
    out.append(",\"mapSize\":");
    appendInt(out, cfg_.mapSize);
    out.append(",\"stepMs\":");
    char msBuf[32];
    std::snprintf(msBuf, sizeof(msBuf), "%.3f", stepMs);
    out.append(msBuf);
    out.append(",\"bounds\":[");
    appendInt(out, minX); out.push_back(',');
    appendInt(out, maxX); out.push_back(',');
    appendInt(out, minY); out.push_back(',');
    appendInt(out, maxY);
    out.append("],\"counts\":{\"healthy\":");
    appendInt(out, hCount);
    out.append(",\"immune\":");
    appendInt(out, rCount);
    out.append(",\"infected\":");
    appendInt(out, iCount + cCount);
    out.append(",\"coughing\":");
    appendInt(out, cCount);
    out.append(",\"dead\":");
    appendInt(out, dCount);
    out.append(",\"total\":");
    appendInt(out, static_cast<int>(n));
    out.append("},\"h\":");
    appendCoords(out, healthy);
    out.append(",\"r\":");
    appendCoords(out, immune);
    out.append(",\"i\":");
    appendCoords(out, infected);
    out.append(",\"c\":");
    appendCoords(out, coughing);
    out.append(",\"d\":");
    appendCoords(out, dead);
    out.push_back('}');
}

int main(int argc, char* argv[]) {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    SimConfig cfg;
    if (argc >= 12) {
        cfg.coughMargin = std::stof(argv[1]);
        cfg.progressRate = std::stof(argv[2]);
        cfg.transferProb = std::stof(argv[3]);
        cfg.maskedRatio = std::stof(argv[4]);
        cfg.jumpProb = std::stof(argv[5]);

        cfg.mapSize = std::stoi(argv[6]);
        cfg.populationSize = std::stoi(argv[7]);
        cfg.range = std::stoi(argv[8]);

        cfg.corpseHandle = std::stoi(argv[9]) != 0;
        cfg.airborne = std::stoi(argv[10]) != 0;
        cfg.randomProgress = std::stoi(argv[11]) != 0;
        cfg.maskEffectiveness = (argc >= 13) ? std::stof(argv[12]) : 0.5f;
        cfg.progressStdDev = (argc >= 14) ? std::stof(argv[13]) : cfg.progressRate;
    }

    Simulation sim(cfg);
    std::string outBuf;
    std::string line;

    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        if (line == "QUIT" || line == "quit") {
            break;
        }

        int steps = 1;
        if (line.rfind("STEP", 0) == 0) {
            std::istringstream iss(line);
            std::string cmd;
            iss >> cmd >> steps;
            steps = std::clamp(steps, 1, 200);
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (int s = 0; s < steps; ++s) {
            sim.step();
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double stepMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

        sim.serializeFrameJson(outBuf, stepMs);
        std::cout << outBuf << '\n' << std::flush;
    }

    return 0;
}
