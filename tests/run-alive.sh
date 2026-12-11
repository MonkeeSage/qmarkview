#!/bin/sh
# Smoke-test helper: run a command briefly and pass if it is still alive when
# the timeout expires. The GUI has no "quit when done" mode, so surviving the
# window is the success criterion; a crash or an unexpected early exit fails.
#
# Usage: run-alive.sh SECONDS [--stdin FILE] [-- CMD [ARGS...]]

set -u

seconds=$1
shift

input=""
if [ "$1" = "--stdin" ]; then
    input=$2
    shift 2
fi
[ "${1-}" = "--" ] && shift

if [ -n "$input" ]; then
    timeout "$seconds" "$@" < "$input"
else
    timeout "$seconds" "$@"
fi
status=$?

if [ "$status" -eq 124 ]; then
    exit 0
fi
echo "command ended with status $status instead of staying alive" >&2
exit 1