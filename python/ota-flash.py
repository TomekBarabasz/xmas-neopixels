"""Sends a new firmware to the controller over WiFi (see main/ota_server.cpp).

    python ota-flash.py 192.168.1.10                      # sends ../build/xmas-neopixels.bin
    python ota-flash.py 192.168.1.10:1235 path/to/app.bin

The controller verifies the image, restarts into it and - if the new firmware does not
come up (no WiFi, crash at start) - the bootloader goes back to the previous one.
"""
import socket, struct, argparse, sys, time
from pathlib import Path

DEFAULT_PORT = 1235
DEFAULT_IMAGE = Path(__file__).resolve().parent.parent / 'build' / 'xmas-neopixels.bin'
ESP_IMAGE_MAGIC = 0xE9
CHUNK = 4096

def read_line(sock):
    line = b''
    while not line.endswith(b'\n'):
        c = sock.recv(1)
        if not c: break
        line += c
    return line.decode(errors='replace').strip()

def flash(host, port, image, timeout=60):
    data = image.read_bytes()
    if not data or data[0] != ESP_IMAGE_MAGIC:
        print(f'{image} is not an esp32 application image')
        return False
    print(f'sending {image} ({len(data)} bytes) to {host}:{port}')
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.sendall(b'XOTA' + struct.pack('<I', len(data)))
        answer = read_line(sock)
        if answer != 'READY':
            print('controller refused the update:', answer or 'connection closed')
            return False
        start = time.time()
        for pos in range(0, len(data), CHUNK):
            sock.sendall(data[pos:pos + CHUNK])
            done = min(pos + CHUNK, len(data))
            print(f'\r{done * 100 // len(data):3d}%  {done} / {len(data)}', end='', flush=True)
        print()
        answer = read_line(sock)
    if answer == 'OK':
        print(f'done in {time.time() - start:.1f} s, the controller is restarting')
        return True
    print('update failed:', answer or 'connection closed')
    return False

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='firmware update over WiFi')
    parser.add_argument('addr', help=f'controller address, ip or ip:port (default port {DEFAULT_PORT})')
    parser.add_argument('image', nargs='?', type=Path, default=DEFAULT_IMAGE, help='application image (default: build/xmas-neopixels.bin)')
    args = parser.parse_args()
    host, _, port = args.addr.partition(':')
    if not args.image.exists():
        sys.exit(f'{args.image} not found - build the project first (idf.py build)')
    try:
        ok = flash(host, int(port) if port else DEFAULT_PORT, args.image)
    except OSError as e:
        sys.exit(f'connection error: {e}')
    sys.exit(0 if ok else 1)
