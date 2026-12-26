#!/bin/bash
# Usage:
#   bash docker_run.sh build          — build the image once
#   bash docker_run.sh run <file.cpp> — compile and run a file inside Linux container

IMAGE="socket-sandbox"
DIR="$(cd "$(dirname "$0")" && pwd)"  # absolute path to Socket/

BOLD="\033[1m"
GREEN="\033[32m"
CYAN="\033[36m"
YELLOW="\033[33m"
RESET="\033[0m"

if [ "$1" = "build" ]; then
    echo -e "${BOLD}${CYAN}Building Docker image '${IMAGE}'...${RESET}"
    docker build -t "$IMAGE" "$DIR"
    echo -e "${GREEN}Done. Run with: bash docker_run.sh run <file.cpp>${RESET}"

elif [ "$1" = "run" ] && [ -n "$2" ]; then
    FILE="$2"
    BINARY="${FILE%.cpp}"
    echo -e "${BOLD}${CYAN}Compiling ${FILE} inside Linux container...${RESET}"
    docker run --rm -it \
        -v "$DIR":/sandbox \
        -p 9090:9090 \
        "$IMAGE" \
        bash -c "g++ -o /sandbox/${BINARY} /sandbox/${FILE} && echo -e '${GREEN}Compiled OK — running...${RESET}' && /sandbox/${BINARY}"

elif [ "$1" = "shell" ]; then
    echo -e "${YELLOW}Opening shell inside Linux container...${RESET}"
    docker run --rm -it \
        -v "$DIR":/sandbox \
        -p 9090:9090 \
        "$IMAGE" \
        bash

else
    echo -e "Usage:"
    echo -e "  ${BOLD}bash docker_run.sh build${RESET}            — build image (once)"
    echo -e "  ${BOLD}bash docker_run.sh run <file.cpp>${RESET}   — compile + run in Linux"
    echo -e "  ${BOLD}bash docker_run.sh shell${RESET}            — open bash in container"
fi
