#!/usr/bin/env bash
# mayhem/test.sh — run the known-answer selftest that mayhem/build.sh built (upstream has no test
# suite). Each check asserts a concrete simulation result (floor heights, landing height, walking
# distance, jump height, damage, mesh size); a missing PASS line counts as a failure.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
cd "$SRC"
EXPECTED=14

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

runner=build/mayhem-test/sm64_selftest
if [ ! -x "$runner" ]; then
  echo "missing $runner — mayhem/build.sh should have built it" >&2
  emit_ctrf sm64-selftest 0 "$EXPECTED"
  exit 1
fi
out=$("$runner" 2>&1)
echo "$out"
passed=$(grep -c '^PASS ' <<<"$out")
failed=$(( EXPECTED - passed ))
[ "$failed" -ge 0 ] || failed=0
grep -q '^DONE failures=0$' <<<"$out" || [ "$failed" -gt 0 ] || failed=1
emit_ctrf sm64-selftest "$passed" "$failed"
