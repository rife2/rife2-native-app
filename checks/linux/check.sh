#!/usr/bin/env bash
# Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
# Licensed under the Apache License, Version 2.0 (the "License")

# Starts a Linux app that app-linux put together on a display of its own and
# checks that the site answered its first page and what that page loads, with
# no status of 400 or above and no failure. It runs on Linux with xvfb-run and dbus-run-session,
# which a desktop's packages xvfb and dbus have.
#
#   checks/linux/check.sh path/to/linux-app [seconds]
set -euo pipefail

app=$(cd "$1" && pwd)
seconds=${2:-30}
program=$(basename "$(ls "$app"/*.ini)" .ini)
log=$(mktemp)
trap 'rm -f "$log"' EXIT

# WebKit's sandbox needs namespaces that a container or a CI machine doesn't always give
RIFE2_NATIVE_APP_LOG=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 GTK_A11Y=none \
    timeout "$seconds" xvfb-run -a dbus-run-session "$app/$program" > "$log" 2>&1 &
running=$!
# the app doesn't end by itself, it's ended once its page was answered, or failed to be
for ((waited = 0; waited < seconds; waited++)); do
    if [ "$(grep -c ': 200$' "$log" || true)" -ge 2 ] || grep -q 'failed to answer' "$log" || ! kill -0 "$running" 2> /dev/null; then
        break
    fi
    sleep 1
done
# a moment for what the page loads after its first files
sleep 2
kill "$running" 2> /dev/null || true
wait "$running" 2> /dev/null || true

answered=$(grep -c ': 200$' "$log" || true)
if [ "$answered" -lt 2 ] || grep -q -E 'failed to answer|: [45][0-9][0-9]$' "$log"; then
    echo "The Linux app in $app didn't show its first page:" >&2
    cat "$log" >&2
    exit 1
fi
echo "The Linux app in $app answered $answered requests of its first page"
