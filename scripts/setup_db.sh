#!/bin/sh
set -eu

if [ "$(id -u)" -ne 0 ] || [ "$#" -ne 1 ] || ! id -u -- "$1" >/dev/null 2>&1; then
    echo "Cách dùng (quyền root): sh scripts/setup_db.sh TEN_USER_WSL" >&2
    exit 1
fi

role=$1
schema=$(dirname "$0")/../db/migrations/001_init.sql
installed=$(dpkg-query -W -f='${Status}\n' postgresql postgresql-contrib 2>/dev/null |
    grep -c '^install ok installed$' || :)
if [ "$installed" -ne 2 ]; then
    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y postgresql postgresql-contrib
fi
service postgresql start

unset PGHOSTADDR PGSERVICE
runuser -u postgres -- psql -Xw -h /var/run/postgresql -p 5432 -U postgres -d postgres \
    -v ON_ERROR_STOP=1 -v role="$role" <<'SQL'
SELECT format('CREATE ROLE %I WITH LOGIN SUPERUSER', :'role')
WHERE NOT EXISTS (SELECT FROM pg_roles WHERE rolname = :'role')
\gexec
SELECT format('CREATE DATABASE fileshare_test OWNER %I', :'role')
WHERE NOT EXISTS (SELECT FROM pg_database WHERE datname = 'fileshare_test')
\gexec
SQL

runuser -u "$role" -- psql -Xw -h /var/run/postgresql -p 5432 -U "$role" -d fileshare_test \
    -v ON_ERROR_STOP=1 < "$schema"
