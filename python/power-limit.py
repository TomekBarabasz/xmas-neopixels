"""Sets the capacity of the power supply for the lamps; the controller dims frames that would need more.

    python power-limit.py 192.168.1.10 6000      # mA, 0 = no limit
"""
import socket, struct, argparse

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='max current of the lamps')
    parser.add_argument('addr', help='controller address, ip or ip:port (default port 1234)')
    parser.add_argument('max_ma', type=int, help='max current in mA, 0 = no limit')
    args = parser.parse_args()
    if not 0 <= args.max_ma <= 65535:
        parser.error('max_ma must be 0..65535')
    host, _, port = args.addr.partition(':')
    with socket.create_connection((host, int(port or 1234)), timeout=5) as s:
        s.sendall(struct.pack('<BH', 4, args.max_ma))
    print(f'max current set to {args.max_ma} mA' if args.max_ma else 'current limit switched off')
