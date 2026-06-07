FROM ubuntu:22.04

RUN apt-get update && apt-get install -y \
    g++ \
    make \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /sandbox

# source files are mounted at runtime — nothing copied at build time
CMD ["bash"]
