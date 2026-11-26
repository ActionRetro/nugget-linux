#!/bin/sh
# Router for the Mac Plus: the Mac is 10.0.2.15 on the far end of SLIP,
# we are 10.0.2.2 (gateway) and 10.0.2.3 (DNS), NAT'd out through eth0.
# Needs: --cap-add NET_ADMIN --device /dev/net/tun
set -e
ip tuntap add dev slmac mode tun
ip addr add 10.0.2.2 peer 10.0.2.15 dev slmac
ip addr add 10.0.2.3/32 dev slmac
ip link set slmac up mtu 296
echo 1 > /proc/sys/net/ipv4/ip_forward 2>/dev/null || true
iptables -t nat -A POSTROUTING -s 10.0.2.15 ! -o slmac -j MASQUERADE
# Clamp TCP to the link MTU for servers that ignore the MSS we send.
iptables -t mangle -A FORWARD -p tcp --tcp-flags SYN,RST SYN -j TCPMSS --clamp-mss-to-pmtu
dnsmasq --listen-address=10.0.2.3 --bind-interfaces --no-hosts --log-facility=- \
  --address=/macplus/10.0.2.15
exec python3 -u /usr/local/bin/slip-gateway.py --tun slmac "$@"
