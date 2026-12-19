#!/usr/bin/env bash
set -eu

work=$(mktemp -d "${FS_TEST_DIR:-/tmp}/fs_smoke_XXXXXX")
cd "$work"
log=server-test.log
export DATABASE_URL=dbname=fileshare_test SERVER_PORT=18001
"$1" >"$log" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; rm -f "$log"; cd /; rmdir "$work"' EXIT

for ((i = 0; i < 40; ++i)); do
    if ! kill -0 "$pid" 2>/dev/null; then break; fi
    if { exec 3<>/dev/tcp/127.0.0.1/"$SERVER_PORT"; } 2>/dev/null; then
        printf 'LOGIN 1\r\n' >&3
        if IFS= read -r -t 3 reply <&3 && [[ $reply == $'211 Login Successful\r' ]]; then
            echo 'PASS: fs_smoke'
            exit 0
        fi
        break
    fi
    sleep 0.05
done
cat "$log" >&2
exit 1
