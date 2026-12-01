#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 YamRail
#
# Runs bench/utf8_geom_bench.c on GCP Spot VMs and deletes them afterwards.
# THIS CREATES BILLABLE RESOURCES in your current gcloud project.
#
#   CONFIRM_BILLABLE=yes bash scripts/run_gcp_bench_auto.sh
#
# Optional: ZONE (default us-central1-a)
set -euo pipefail

if [[ "${CONFIRM_BILLABLE:-}" != "yes" ]]; then
  echo "This script creates billable Compute Engine VMs." >&2
  echo "Re-run with CONFIRM_BILLABLE=yes to proceed." >&2
  exit 1
fi

REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
ZONE="${ZONE:-us-central1-a}"
MACHINES=("c4-standard-16" "c4d-standard-16")
OUT_DIR="utf8_gcp_auto_results_$(date +%Y%m%d_%H%M%S)"
CREATED_VMS=()

cleanup() {
  for vm in "${CREATED_VMS[@]:-}"; do
    [[ -n "$vm" ]] || continue
    echo "[cleanup] Deleting VM: $vm ..."
    gcloud compute instances delete "$vm" --zone="$ZONE" --quiet >/dev/null 2>&1 \
      || echo "[cleanup] WARNING: could not delete $vm - check the console." >&2
  done
}
trap cleanup EXIT

mkdir -p "$OUT_DIR"

# local_only/orlp_utf8.h, when present, adds the "orlp" comparison column.
UPLOAD=("$REPO_DIR/include" "$REPO_DIR/bench" "$REPO_DIR/tests")
if [[ -f "$REPO_DIR/local_only/orlp_utf8.h" ]]; then
  UPLOAD+=("$REPO_DIR/local_only")
fi

run_on_machine() {
  local mtype="$1"
  local vm="bench-auto-${mtype}-$(date +%H%M%S)"
  local log="$OUT_DIR/result_${mtype}.txt"

  echo "[1/4] Creating Spot VM ($mtype in $ZONE)"
  # --max-run-duration deletes the VM even if this shell disappears.
  if ! gcloud compute instances create "$vm" \
      --zone="$ZONE" \
      --machine-type="$mtype" \
      --boot-disk-type=hyperdisk-balanced \
      --provisioning-model=SPOT \
      --instance-termination-action=DELETE \
      --max-run-duration=3600s \
      --image-family=debian-12 \
      --image-project=debian-cloud; then
    echo "[WARN] Failed to create $mtype (quota/stock). Skipping." | tee "$log"
    return 0
  fi
  CREATED_VMS+=("$vm")

  echo "[2/4] Waiting for SSH ..."
  local ready=0
  for _ in $(seq 1 30); do
    if gcloud compute ssh "$vm" --zone="$ZONE" --command="true" --quiet >/dev/null 2>&1; then
      ready=1
      break
    fi
    sleep 5
  done

  if [[ "$ready" -eq 1 ]]; then
    echo "[3/4] Uploading, compiling and running ..."
    gcloud compute scp --recurse "${UPLOAD[@]}" "${vm}:~/" --zone="$ZONE" --quiet
    gcloud compute ssh "$vm" --zone="$ZONE" --quiet --command="bash -s" << 'EOF_REMOTE' | tee "$log"
set -euo pipefail
echo "=== HOST INFO ==="
uname -srm
lscpu | grep -E "Model name|Architecture|CPU\(s\)|Thread|Core|Socket|NUMA|cache" || true
echo "=== INSTALL & COMPILE ==="
sudo apt-get update -qq
sudo apt-get install -y -qq gcc >/dev/null
gcc --version | head -n 1
FLAGS="-std=gnu11 -O3 -march=native -fopenmp -Iinclude -Ibench"
gcc $FLAGS tests/fuzz_diff_test.c -o fuzz_diff_test
ORLP=""
if [[ -f local_only/orlp_utf8.h ]]; then ORLP="-DENABLE_ORLP_BENCH -Ilocal_only"; fi
gcc $FLAGS $ORLP bench/utf8_geom_bench.c -o utf8_geom_bench
echo "=== TEST ==="
./fuzz_diff_test
echo "=== BENCHMARK (OMP_PROC_BIND=true OMP_PLACES=cores) ==="
OMP_PROC_BIND=true OMP_PLACES=cores ./utf8_geom_bench mixed
OMP_PROC_BIND=true OMP_PLACES=cores ./utf8_geom_bench ascii
EOF_REMOTE
  else
    echo "[WARN] SSH timeout. Skipping." | tee "$log"
  fi

  echo "[4/4] Deleting VM ..."
  gcloud compute instances delete "$vm" --zone="$ZONE" --quiet
  CREATED_VMS=("${CREATED_VMS[@]/$vm/}")
}

for m in "${MACHINES[@]}"; do
  run_on_machine "$m"
done

echo "DONE. Logs are in $OUT_DIR/"
