FROM ubuntu:26.04 AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        cmake \
        git \
        libgmp-dev \
        liblua5.5-dev \
        default-libmysqlclient-dev \
        libpugixml-dev \
        lua5.5 \
        pkg-config \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN test -f sources/otx-linux-sdk/asio/include/asio.hpp

RUN cmake --preset linux \
    && cmake --build --preset linux-release --clean-first --parallel

WORKDIR /src
CMD ["/bin/true"]
