#!/bin/bash
# Usage: bash watch_socket.sh <PID>

PID=$1

CYAN="\033[36m"
YELLOW="\033[33m"
GREEN="\033[32m"
DIM="\033[2m"
BOLD="\033[1m"
RESET="\033[0m"

if [ -z "$PID" ]; then
    echo -e "${YELLOW}Usage: bash watch.sh <PID>${RESET}"
    exit 1
fi

echo -e "${BOLD}${CYAN}Watching PID $PID${RESET} — press ENTER each time you advance a stage"
echo ""

while true; do
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${RESET}"
    lsof -n -P -p "$PID" 2>/dev/null | grep -E "COMMAND|IPv4" | while IFS= read -r line; do
        if echo "$line" | grep -q "LISTEN"; then
            echo -e "${YELLOW}$line${RESET}"
        elif echo "$line" | grep -q "ESTABLISHED"; then
            echo -e "${GREEN}$line${RESET}"
        else
            echo -e "${DIM}$line${RESET}"
        fi
    done
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${RESET}"
    echo ""
    read -r
done
