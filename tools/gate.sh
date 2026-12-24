#!/bin/sh
# Every check there is, the independent ones at once, each with its own log in build/gate/.
#   sh tools/gate.sh          scoped to what differs from origin/main: documents and samples alone need few checks
#   sh tools/gate.sh full     everything (make check)
# A check whose tool is missing fails: a check that did not run must not read as one that passed.
set -e
cd "$(dirname "$0")/.."
scope=${1:-full}
if [ $# -eq 0 ] && changed=$(git diff --name-only origin/main...HEAD 2>/dev/null) && [ -n "$changed" ]; then
    scope=docs
    for path in $changed; do
        case $path in *.md | samples/* | licenses/* | LICENSE) ;; *) scope=full ;; esac
    done
fi
case $scope in
    docs) checks="scripts secrets" ;;
    full) checks="test sanitize lint scripts secrets standards analyze qemu-check" ;;
    *) echo "gate: unknown scope $scope" >&2; exit 2 ;;
esac
echo "gate: $scope"
logs=build/gate
mkdir -p $logs
if [ "$scope" = full ]; then make -s all; fi      # first, because several checks use it
started=
for check in $checks; do
    make "$check" > "$logs/$check.log" 2>&1 &
    started="$started $check:$!"
done
failed=0
for one in $started; do
    if wait "${one#*:}"; then
        echo "  passed  ${one%%:*}"
    else
        echo "  FAILED  ${one%%:*}; its log:"
        cat "$logs/${one%%:*}.log"
        failed=1
    fi
done
[ $failed = 0 ] && echo "gate: passed"
exit $failed
