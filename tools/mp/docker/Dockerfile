# burnout-nx MP-B: the lobby server (Xerenge's ealobby, GPL-3.0-or-later, with burnout-nx's additions) in a container.
# The build context is the source copy that tools/mp/bnx_lobby.py writes (see docs/multiplayer-server.md):
#   python tools/mp/bnx_lobby.py <Xerenge checkout> out/ealobby/src
#   docker build -f tools/mp/docker/Dockerfile -t bnx-ealobby out/ealobby/src
# Building downloads the Debian base image and its compiler packages. Nothing else is fetched.
FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends g++ && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN g++ -std=c++20 -O2 -pthread -I . main.cpp ealobby/aries.cpp ealobby/locker.cpp ealobby/news.cpp \
    ealobby/server.cpp -o /ealobby

FROM debian:bookworm-slim
RUN useradd --system --no-create-home ealobby
COPY --from=build /ealobby /usr/local/bin/ealobby
# The licence and the exact source that was built travel with the binary (GPL-3.0-or-later).
COPY --from=build /src /usr/share/ealobby/src
USER ealobby
# directory (TCP) and rendezvous (UDP) on 31860, lobby (TCP) on 31861
EXPOSE 31860/tcp 31860/udp 31861/tcp
ENTRYPOINT ["/usr/local/bin/ealobby"]
# Locker and News are off: burnout-nx does not use them, and News would call out to the internet.
CMD ["--host", "0.0.0.0", "--locker-port", "0"]
