#!/bin/sh
set -eu

if [ "$#" -gt 1 ] || [ "${1:-${PGDATABASE:-fileshare_test}}" != fileshare_test ]; then
    echo "Chỉ nạp schema vào fileshare_test." >&2
    exit 1
fi
psql -Xw -v ON_ERROR_STOP=1 -d fileshare_test -f "$(dirname "$0")/../src/server/db/schema.sql"
