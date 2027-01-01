#!/usr/bin/env bash
# Build every target and run every test (R2.8). Run before any flash.
#
#   scripts/check.sh          everything
#   scripts/check.sh --quick  skip the two ESP32 firmware builds
#
# Needs: PlatformIO (pio), Python 3.11+, SDL2 and zlib for the simulator.
# Optional: ngspice for the circuit simulations (skipped if missing).
set -uo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
PIO=${PIO:-pio}
QUICK=0
[ "${1:-}" = "--quick" ] && QUICK=1

pass=()
fail=()
step() {
  local name=$1
  shift
  echo
  echo "=== $name"
  if "$@"; then pass+=("$name"); else fail+=("$name"); fi
}

unit_tests() {
  (cd firmware && $PIO run -e native_test -s && .pio/build/native_test/program)
}

sim_build() {
  (cd firmware && $PIO run -e sim -s)
}

sim_scenarios() {
  local bin=$ROOT/firmware/.pio/build/sim/program ok=0 data
  for s in firmware/sim/scenarios/*.txt; do
    data=$(mktemp -d)
    if ! (cd "$data" && timeout 300 "$bin" --headless --fresh --data "$data" --out "$data" --script "$ROOT/$s" | tail -1); then
      echo "scenario $(basename "$s") FAILED"
      ok=1
    fi
    rm -rf "$data"
  done
  return $ok
}

step "Unit tests (native_test)" unit_tests
step "Simulator build (sim)" sim_build
step "Simulator scenarios (testing plan)" sim_scenarios
if [ $QUICK = 0 ]; then
  step "Hub firmware (hub)" bash -c "cd firmware && $PIO run -e hub -s"
  step "Fake meter firmware (fake_meter)" bash -c "cd firmware && $PIO run -e fake_meter -s"
fi
step "Log tool tests" python3 -m unittest discover -s tools -q
step "Wiring checks" bash -c "python3 hardware/check_design.py -q && python3 -m unittest discover -s hardware -q"
step "Wiring diagram matches the netlist" python3 hardware/diagram/make_diagram.py --check
step "Virtual bench (drivers against the wiring)" bash -c "python3 hardware/bench/run_bench.py | tail -1"
if command -v ngspice >/dev/null; then
  step "Circuit simulations (ngspice)" bash -c "python3 hardware/spice/sim.py | tail -1"
else
  echo; echo "=== ngspice not installed: circuit simulations skipped (pacman -S ngspice)"
fi

echo
echo "Passed: ${#pass[@]}"
for n in "${pass[@]}"; do echo "  ok    $n"; done
if [ ${#fail[@]} -gt 0 ]; then
  for n in "${fail[@]}"; do echo "  FAIL  $n"; done
  exit 1
fi
echo "All checks passed."
