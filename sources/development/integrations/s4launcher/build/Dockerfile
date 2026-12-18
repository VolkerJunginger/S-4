FROM debian@sha256:5f7804931eafcc35b5b18ed000c1858c88a5773ff78e1316e6bb6d10d0615fa0
# Fixed official Debian archive, authenticated by the base image's Debian keys.
# No floating apt mirror or target compiler is used.
RUN rm -f /etc/apt/sources.list /etc/apt/sources.list.d/* && \
    printf 'Types: deb deb-src\nURIs: http://snapshot.debian.org/archive/debian/20261124T000000Z/\nSuites: trixie\nComponents: main\nSigned-By: /usr/share/keyrings/debian-archive-keyring.gpg\nCheck-Valid-Until: no\n' > /etc/apt/sources.list.d/snapshot.sources && \
    apt-get -o Acquire::Retries=3 update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config git ca-certificates file zip \
      python3 nodejs libjack-jackd2-dev libasound2-dev libdrm-dev libfreetype-dev ksmbd-tools avahi-autoipd iproute2 fonts-dejavu-core busybox dnsmasq-base && \
    mkdir -p /opt/s4-link-runtime-sources && cd /opt/s4-link-runtime-sources && \
    apt-get --download-only source avahi libdaemon && \
    rm -rf /var/lib/apt/lists/*
WORKDIR /src
