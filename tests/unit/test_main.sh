#!/bin/sh
set -eu
for test in "$@"; do
    "$test"
done
