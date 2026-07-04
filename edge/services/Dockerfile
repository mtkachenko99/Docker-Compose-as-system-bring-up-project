# Builds edge_demo: the offline, deterministic full-pipeline integration binary.
# No MAVSDK needed - only a C++20 toolchain and the fetched nlohmann_json.
FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake ninja-build git ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

# Only the core library + demo (no c2_service/MAVSDK, no unit tests).
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DEDGE_BUILD_C2=OFF -DEDGE_BUILD_TESTS=OFF \
    && cmake --build build --target edge_demo

FROM ubuntu:24.04
WORKDIR /app
COPY --from=builder /src/build/services/edge_demo .
RUN mkdir -p /var/log/c2/recordings
CMD ["./edge_demo", "/var/log/c2/recordings/mission_recording.jsonl"]
