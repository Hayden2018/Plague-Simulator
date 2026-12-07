# Plague Simulator

An interactive 2D agent-based epidemic simulator inspired by **COVID-19**, combining an optimized **C++17** simulation engine with a single-file **HTML5 Canvas** dashboard and a one-click Windows launcher.

## Highlights

- **COVID-19–inspired transmission mechanics:** Models 2D random-walk movement, long-distance random jumps, multiplicative mask filtration (`raw_prob × (1 - me)^k` for `k ∈ {0, 1, 2}` masked parties), coughing onset doubling airborne transmission range, independent mean/std-dev stochastic progression (`Normal(μ, σ)`) with antibody recovery, and corpse handling.
- **Optimized C++17 backend (`main.cpp`, `header.hpp`):**
  - **O(N) spatial hash grid** replaces the original `O(N²)` full-population neighbor scan per tick, with zero per-tick heap allocations.
  - Inline `Pathogen` state inside a contiguous `std::vector<Person>` (no per-infection `new`/`delete` churn or memory leaks).
  - `std::mt19937` PRNG and `std::to_chars` compact JSON frame streaming over stdin/stdout.
- **Single-file HTML5 frontend (`index.html`):**
  - Live high-DPI `<canvas>` population map (Healthy, Immune/Recovered, Infected, Coughing, Deceased) with auto-fit bounds and pan/zoom.
  - Real-time epidemic curve chart and live KPI metrics (including C++ backend step latency in ms).
  - **Light and Dark themes** (auto-detected with manual toggle persisted in `localStorage`).
  - Scenario presets, live state-transition logic guide, and interactive controls for all 13 simulation parameters.
- **One-click desktop experience (`Start Plague Simulator.vbs` + `app-server.ps1`):**
  - Auto-compiles `backend.exe` with `g++ -O3 -std=c++17` if missing or outdated.
  - Serves `index.html` on `127.0.0.1` in a chromeless browser app window and automatically terminates both the local server and `backend.exe` when the window is closed.

## Project Structure

```text
Plague Simulator/
├── main.cpp                     # C++17 simulation engine & spatial hash grid
├── header.hpp                   # Simulation data structures & interfaces
├── index.html                   # Single-file interactive web app (Light/Dark theme)
├── app-server.ps1               # Local PowerShell HTTP server & backend process bridge
├── Start Plague Simulator.vbs   # Windowless one-click Windows launcher
└── README.md
```

## Quick Start (Windows)

### Prerequisites
- **MinGW-w64 `g++`** (C++17) on `PATH` (or at `D:\Mingw64\bin\g++.exe`)
- Windows PowerShell (built-in) and Edge / Chrome / any modern browser

### One-Click Launch
Double-click **`Start Plague Simulator.vbs`**.
It will compile `backend.exe` automatically if needed, start the local HTTP bridge, and open the simulator window.

### Manual Launch via Terminal
```powershell
# Optional: compile backend manually
g++ -O3 -std=c++17 main.cpp -o backend.exe

# Start the local web app server
powershell -ExecutionPolicy Bypass -File .\app-server.ps1
```

## Simulation Parameters

### Disease Dynamics (Float)
- **`COUGHT_MARGIN`** (`0.1`): Severity threshold at which coughing begins. For airborne pathogens, coughing doubles the transmission radius.
- **`PROGRESS_RATE`** (`0.02`, range `≥ 0`): Mean rate (`μ`) at which severity advances each tick. Every agent starts with `100 HP`, and infected hosts lose `severity` HP per tick (dying at `HP ≤ 0`). Setting `0` produces an unbiased random walk when `RANDOM_PROGRESS` is enabled (or permanent asymptomatic carriers when deterministic).
- **`PROGRESS_STD_DEV`** (`0.02`, range `≥ 0`): Standard deviation (`σ`) of per-tick severity deltas when `RANDOM_PROGRESS` is enabled (`Normal(μ, σ)`).
- **`TRANSFER_PROB`** (`0.3`): Raw per-tick probability of infecting a nearby susceptible person when neither party is masked.
- **`MASKED_RATIO`** (`0.4`): Fraction of the population wearing masks.
- **`MASK_EFFECTIVENESS`** (`0.5`, range `0–1`): Mask filtration efficiency (`me`). Effective transfer probability scales as `TRANSFER_PROB × (1 − me)^k`, where `k ∈ {0, 1, 2}` is the number of masked parties in contact.
- **`JUMP_PROB`** (`0.002`): Per-tick probability of an individual jumping to a random location within the initial map square (modeling long-distance travel).

### Population & Space (Integer)
- **`MAP_SIZE`** (`600`): Side length of the square where the initial population spawns (agents may drift outside once running).
- **`POPULATION_SIZE`** (`3000`): Number of simulated individuals.
- **`RANGE`** (`4`): Base transmission radius in map units.

### Policy & Behavior (Boolean)
- **`CORPSE_HANDLE`** (`true`): When enabled, deceased individuals stop transmitting; when disabled, corpses remain infectious.
- **`AIRBRONE`** (`true`): When enabled, coughing individuals transmit at `2 × RANGE`.
- **`RANDOM_PROGRESS`** (`true`): When enabled, severity deltas are drawn from `Normal(PROGRESS_RATE, PROGRESS_STD_DEV)` (allowing recovery with antibodies if severity drops below `0`); otherwise severity increases linearly by `PROGRESS_RATE`.

## TODO / Future Ideas

- **Vaccination Rate:** Add a per-tick vaccination rollout parameter where `rate%` of susceptible healthy individuals are vaccinated each turn and gain immunity (optionally with configurable rollout start iteration and vaccine efficacy).
