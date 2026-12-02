legacy_containers="amnezia-awg amnezia-wireguard amnezia-openvpn amnezia-openvpn-cloak amnezia-shadowsocks amnezia-ipsec amnezia-ssxray"

for name in $legacy_containers; do
    if sudo docker ps -a --format '{{.Names}}' | grep -Fxq "$name"; then
        sudo docker stop "$name" >/dev/null 2>&1 || true
        sudo docker rm -fv "$name" >/dev/null 2>&1 || true
    fi
    if sudo docker image inspect "$name" >/dev/null 2>&1; then
        sudo docker rmi "$name" >/dev/null 2>&1 || true
    fi
    if sudo docker volume inspect "$name-data" >/dev/null 2>&1; then
        sudo docker volume rm -f "$name-data" >/dev/null 2>&1 || true
    fi
done

left=""
for name in $legacy_containers; do
    if sudo docker ps -a --format '{{.Names}}' | grep -Fxq "$name"; then
        left="$left $name"
    fi
done

if [ -n "$left" ]; then
    echo "TRACELESS_LEGACY_VPN_LEFT:$left"
    exit 1
fi

echo "TRACELESS_LEGACY_VPN_REMOVED"
