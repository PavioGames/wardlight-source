#!/bin/sh
# The load test: a server and many bots (tools/bot.c) that join it, walk,
# break and put back blocks. For each number of players it says what a
# step of the server took, what went to and from each player, the memory
# held and whether anyone was dropped.
#
#   game/tools/load.sh [players ...]      (default: 8 16 32 64)
#
# Up to 64 players each bot is a process of its own, a whole client; above
# that (or with LOAD_SWARM=1) they come as swarms, a hundred light ones to
# a process (bot.c, --swarm), ten a second.
#
# The server's lines say its step (receive, rules, send), the rules by
# part and the send by part: the chunks, gathering each place's state, the
# states for each player, and handing them to the network. With
# WARDLIGHT_SEND_CHECK=1 the server also makes each state the whole way and
# says whether any differed.
#
# Settings: LOAD_SECONDS (how long all of them play, 40), LOAD_SEATS (the
# seats this build has: the most players asked for, at least 128),
# LOAD_CHUNKS (the world's side, 16), LOAD_CREATURES (60), LOAD_TOGETHER=1
# (all start and stay near the middle: one crowd instead of a spread).
# Builds into game/out/load/.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
out="$here/out/load"
mkdir -p "$out"
counts=${*:-8 16 32 64}
most=128
for n in $counts; do [ "$n" -gt $most ] && most=$n; done
seats=${LOAD_SEATS:-$most}
seconds=${LOAD_SECONDS:-40}
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" >/dev/null
flags="-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -DMAX_PLAYERS=$seats"
# LOAD_SERVER=<binary> runs that server instead of one built here (it has
# the seats its build has: 128 for build-pc.sh's), through LOAD_SERVER_RUN
# if set: LOAD_SERVER=out/server-linux-arm64/wardlight-server
# LOAD_SERVER_RUN=qemu-aarch64-static tries the ARM server on a PC (an
# emulator: what a step costs there says nothing of a real ARM machine).
server_bin="$out/wardlight-server"
if [ -n "${LOAD_SERVER:-}" ]; then
    server_bin=$LOAD_SERVER
else
    gcc $flags -o "$out/wardlight-server" "$here/server.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
fi
gcc $flags -o "$out/wardlight-bot" "$here/tools/bot.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
port=${LOAD_PORT:-25300}
for n in $counts; do
    port=$((port + 1))
    w=$(mktemp -d)
    # Room for everyone, a report every 5 s, long enough for all to join and play.
    WARDLIGHT_SEED=7 WARDLIGHT_CHUNKS=${LOAD_CHUNKS:-16} WARDLIGHT_CREATURES=${LOAD_CREATURES:-60} WARDLIGHT_MAX_PLAYERS=$n \
        WARDLIGHT_SERVER_STATS=5 WARDLIGHT_BACKUPS=0 WARDLIGHT_SERVER_SECONDS=$((seconds + n / 2 + 40)) \
        ${LOAD_SERVER_RUN:-} "$server_bin" "$w/world.hpbw" $port < /dev/null > "$w/server.log" 2>&1 &
    server=$!
    sleep 1
    if [ "${LOAD_SWARM:-}" = 1 ] || [ $n -gt 64 ]; then
        procs=$(((n + 99) / 100)) k=0
        while [ $k -lt $procs ]; do # ten a second in all, each swarm its share
            share=$(((n - k * 100) > 100 ? 100 : n - k * 100))
            BOT_TOGETHER=${LOAD_TOGETHER:-} BOT_JOIN_MS=$((100 * procs)) "$out/wardlight-bot" --swarm $share 127.0.0.1:$port \
                $((seconds + share * procs / 10 + 2)) $((k * 100)) > "$w/swarm$k.log" 2>&1 &
            k=$((k + 1))
            sleep 0.1
        done
        wait_bots=0
        while [ $(grep -l "swarm of" "$w"/swarm*.log 2>/dev/null | wc -l) -lt $procs ] && [ $wait_bots -lt $((seconds + n + 60)) ]; do
            sleep 1; wait_bots=$((wait_bots + 1))
        done
        kill -INT $server 2>/dev/null || true
        wait $server 2>/dev/null || true
        echo "== $n players (swarms)"
        grep "blocks: load: $n players\|blocks: load: rules\|blocks: load: send" "$w/server.log" | tail -n 12 | sed 's/^blocks: load: /  /'
        grep "blocks: send check" "$w/server.log" | sed 's/^blocks: /  /'
        grep -h "swarm of" "$w"/swarm*.log | sed 's/^blocks: /  /'
        grep -h "was dropped" "$w"/swarm*.log | head -3 | sed 's/^blocks: /  /'
        [ -n "$LOAD_KEEP" ] && mkdir -p "$LOAD_KEEP/$n" && cp "$w"/*.log "$LOAD_KEEP/$n/"
        rm -rf "$w"
        continue
    fi
    i=0
    while [ $i -lt $n ]; do # two a second, as a crowd arriving
        BOT_TOGETHER=${LOAD_TOGETHER:-} "$out/wardlight-bot" 127.0.0.1:$port "bot$i" $((seconds + (n - i) / 2)) $i > "$w/bot$i.log" 2>&1 &
        i=$((i + 1))
        [ $((i % 2)) -eq 0 ] && sleep 1
    done
    wait_bots=0
    while [ $(ls "$w"/bot*.log | xargs grep -l "played to the end\|was dropped\|could not join" 2>/dev/null | wc -l) -lt $n ] && [ $wait_bots -lt $((seconds + n + 60)) ]; do
        sleep 1; wait_bots=$((wait_bots + 1))
    done
    kill -INT $server 2>/dev/null || true
    wait $server 2>/dev/null || true
    full=$(grep "blocks: load: $n players\|blocks: load: rules\|blocks: load: send" "$w/server.log" | tail -n 12)
    echo "== $n players"
    echo "$full" | sed 's/^blocks: load: /  /'
    grep "blocks: send check" "$w/server.log" | sed 's/^blocks: /  /'
    echo "  bots: $(grep -l 'played to the end' "$w"/bot*.log | wc -l) played to the end, $(grep -l 'was dropped' "$w"/bot*.log | wc -l) dropped, $(grep -l 'could not join' "$w"/bot*.log | wc -l) could not join"
    grep -h "KB/s in" "$w"/bot*.log | awk '{for (i = 1; i <= NF; i++) if ($(i+1) == "KB/s" && $(i+2) == "in,") { s += $i; k++ }} END { if (k) printf "  each bot took in %.1f KB/s on average\n", s / k }'
    [ -n "$LOAD_KEEP" ] && mkdir -p "$LOAD_KEEP/$n" && cp "$w"/*.log "$LOAD_KEEP/$n/"
    rm -rf "$w"
done
