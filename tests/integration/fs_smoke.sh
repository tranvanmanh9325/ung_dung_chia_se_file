#!/usr/bin/env bash
set -eu

work=$(mktemp -d "${FS_TEST_DIR:-/tmp}/fs_smoke_XXXXXX")
cd "$work"
log=server-test.log
export DATABASE_URL=dbname=fileshare_hotfix_test SERVER_PORT=18001
export LOG_FILE=logs/server.log
"$1" >"$log" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; rm -f "$log" "$LOG_FILE"; if [[ -d logs ]]; then rmdir logs; fi; cd /; rmdir "$work"' EXIT

reply_is() {
    local reply
    IFS= read -r -t 5 reply <&3 && [[ $reply == "$1"$'\r' ]] &&
        IFS= read -r -t 5 reply <&3 && [[ $reply == $'\r' ]]
}

for ((i = 0; i < 40; ++i)); do
    if ! kill -0 "$pid" 2>/dev/null; then break; fi
    if { exec 3<>/dev/tcp/127.0.0.1/"$SERVER_PORT"; } 2>/dev/null; then
        exec 3>&-
        exec 3<>/dev/tcp/127.0.0.1/"$SERVER_PORT"
        user=fs_smoke_${work##*_}
        printf 'REGISTER %s smoke-pass\r\n' "$user" >&3
        if reply_is '210 Register Successful'; then
            printf 'LOGIN %s smoke-pass\r\n' "$user" >&3
            if reply_is '211 Login Successful'; then
                echo 'PASS: fs_smoke'
                exit 0
            fi
        fi
        break
    fi
    sleep 0.05
done
cat "$log" >&2
exit 1
