#!/bin/sh
set -eu

BIN_DIR="$1"
MODE="${2:-all}"

if [ "$MODE" != "--unit-only" ] && [ -x "$BIN_DIR/server" ]; then
    "$BIN_DIR/server" --version | grep -qx "FileShare server"
    printf 'PASS: server --version\n'
fi

if [ -x "$BIN_DIR/client" ]; then
    "$BIN_DIR/client" --version | grep -qx "FileShare client"
    printf 'PASS: client --version\n'
fi

for t in test_net_io test_session test_logger test_server_e2e; do
    if [ -x "$BIN_DIR/$t" ]; then
        "$BIN_DIR/$t"
    fi
done
