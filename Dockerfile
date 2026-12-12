# MiniDB server image (multi-stage build)
#
#   docker build -t minidb .
#   docker run -p 5433:5433 -v minidb-data:/data minidb

# ---------- Stage 1: compile ----------
# Has the compiler and CMake; none of this ends up in the final image.
FROM ubuntu:24.04 AS build

RUN apt-get update \
 && apt-get install -y --no-install-recommends g++ make cmake \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt main.cpp ./
COPY include include
COPY src src
COPY third_party third_party

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
 && cmake --build build -j"$(nproc)"

# ---------- Stage 2: run ----------
# Same base as the build stage, so the C++ runtime libraries match.
FROM ubuntu:24.04

# curl is only used by the health check
RUN apt-get update \
 && apt-get install -y --no-install-recommends curl \
 && rm -rf /var/lib/apt/lists/*

# Run as a normal user, not root
RUN useradd --system --uid 10001 minidb \
 && mkdir /data \
 && chown minidb /data

COPY --from=build /src/build/db_engine /usr/local/bin/db_engine

USER minidb

# The database file lives on a volume, so it survives container restarts
VOLUME /data
EXPOSE 5433

HEALTHCHECK --interval=10s --timeout=3s --start-period=5s --retries=3 \
  CMD curl -fsS http://localhost:5433/health || exit 1

# Listen on all interfaces inside the container (Docker controls outside access)
ENTRYPOINT ["db_engine", "--server", "--host", "0.0.0.0", "--port", "5433"]
CMD ["/data/minidb.db"]
