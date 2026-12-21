#!/bin/sh
set -eu

if [ "$#" -gt 1 ] || [ "${1:-${PGDATABASE:-fileshare_hotfix_test}}" != fileshare_hotfix_test ]; then
    echo "Chỉ nạp schema vào fileshare_hotfix_test." >&2
    exit 1
fi
psql -Xw -v ON_ERROR_STOP=1 -d fileshare_hotfix_test -f "$(dirname "$0")/../src/server/db/schema.sql"
