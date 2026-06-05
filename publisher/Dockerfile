# ActiveMQ-CPP (CMS) is C++03-era code: it uses std::auto_ptr extensively, so
# it must be compiled in a pre-C++17 mode. debian:bullseye ships GCC 10 whose
# default dialect (gnu++14) still provides std::auto_ptr, and we additionally
# pin -std=gnu++98 to match how the library expects to be built.
FROM debian:bullseye-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        autoconf automake libtool pkg-config \
        libapr1-dev libaprutil1-dev libssl-dev uuid-dev \
        wget ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# ---- Build ActiveMQ-CPP from source (cached layer) ----
ARG AMQCPP_VER=3.9.5
RUN set -eux; \
    wget -q "https://archive.apache.org/dist/activemq/activemq-cpp/${AMQCPP_VER}/activemq-cpp-library-${AMQCPP_VER}-src.tar.gz"; \
    tar xzf "activemq-cpp-library-${AMQCPP_VER}-src.tar.gz"; \
    cd "activemq-cpp-library-${AMQCPP_VER}"; \
    ./configure CXXFLAGS="-g -O2 -std=gnu++98 -Wno-deprecated -fpermissive"; \
    make -j"$(nproc)"; \
    make install; \
    ldconfig; \
    cd /; \
    rm -rf "activemq-cpp-library-${AMQCPP_VER}" "activemq-cpp-library-${AMQCPP_VER}-src.tar.gz"

ENV PKG_CONFIG_PATH=/usr/local/lib/pkgconfig

# ---- Build the publisher ----
WORKDIR /app
COPY publisher.cpp /app/publisher.cpp
RUN g++ -O2 -std=gnu++98 -o /app/publisher /app/publisher.cpp \
        -I/usr/local/include/activemq-cpp-${AMQCPP_VER} \
        $(apr-1-config --includes 2>/dev/null) \
        $(apu-1-config --includes 2>/dev/null) \
        -L/usr/local/lib -lactivemq-cpp \
        $(apr-1-config --link-ld --libs 2>/dev/null) \
        $(apu-1-config --link-ld --libs 2>/dev/null) \
        -lssl -lcrypto -lpthread

CMD ["/app/publisher"]
