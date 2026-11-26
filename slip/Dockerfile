# SLIP gateway for the Mac Plus: SLIP frames from a TCP socket (MAME's
# bitbanger) or a serial port go to a TUN interface, NAT'd to the internet.
# The Plus is 10.0.2.15; 10.0.2.2 is the gateway and 10.0.2.3 answers DNS.
#   docker run --rm --cap-add NET_ADMIN --device /dev/net/tun \
#     --sysctl net.ipv4.ip_forward=1 -p 5555:5555 macplus-slip --listen 5555
FROM debian:bookworm
RUN apt-get update && apt-get install -y --no-install-recommends \
      python3 iproute2 iptables dnsmasq-base && rm -rf /var/lib/apt/lists/*
COPY slip-gateway.py entrypoint.sh /usr/local/bin/
EXPOSE 5555
ENTRYPOINT ["/usr/local/bin/entrypoint.sh"]
CMD ["--listen", "5555"]
