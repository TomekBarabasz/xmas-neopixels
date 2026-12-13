"""Starts the text scroller on the controller (animation 18, see ScrollAnimation.hpp).

    python scroll-text.py 192.168.1.10 "WESOLYCH SWIAT *"
    python scroll-text.py 192.168.1.10:1234 "HEJ" wave=0 color=2 hue_min=180 hue_max=300
"""
import socket, struct, argparse, sys

# name, struct format, default - in the order the controller expects them
PARAMS = [('speed', 'H', 500), ('font', 'B', 1), ('spacing', 'B', 2), ('zoom', 'H', 0), ('width', 'H', 100),
          ('wave', 'B', 3), ('wave_len', 'B', 24), ('wave_speed', 'H', 100), ('color', 'B', 0),
          ('hue_min', 'H', 0), ('hue_max', 'H', 360), ('hue_inc', 'b', 20), ('hue_speed', 'h', 100),
          ('bg', 'B', 1), ('smooth', 'B', 1), ('fade_ms', 'H', 60), ('brightness', 'B', 100), ('flip', 'B', 0)]
ANIMATION_ID = 18
MAX_TEXT = 200
TRANSLIT = str.maketrans('ąćęłńóśźżĄĆĘŁŃÓŚŹŻ', 'acelnoszzACELNOSZZ')

def build_command(text, values):
    unknown = set(values) - {n for n, _, _ in PARAMS}
    if unknown:
        raise ValueError(f'unknown parameter(s) {", ".join(sorted(unknown))}; known: {", ".join(n for n, _, _ in PARAMS)}')
    body = b''.join(struct.pack('<' + fmt, values.get(name, default)) for name, fmt, default in PARAMS)
    txt = text.translate(TRANSLIT).encode('ascii', errors='replace')[:MAX_TEXT]
    body += bytes([len(txt)]) + txt
    return struct.pack('<BHH', 1, ANIMATION_ID, len(body)) + body

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='text scroller')
    parser.add_argument('addr', help='controller address, ip or ip:port (default port 1234)')
    parser.add_argument('text')
    parser.add_argument('params', nargs='*', help='name=value, e.g. wave=0 color=2')
    parser.add_argument('-n', '--dry-run', action='store_true', help='only print the command bytes')
    args = parser.parse_args()
    try:
        cmd = build_command(args.text, {k: int(v, 0) for k, v in (p.split('=', 1) for p in args.params)})
    except (ValueError, struct.error) as e:
        sys.exit(f'bad parameters: {e}')
    if args.dry_run:
        print(cmd.hex(' '))
        sys.exit(0)
    host, _, port = args.addr.partition(':')
    try:
        with socket.create_connection((host, int(port) if port else 1234), timeout=5) as sock:
            sock.sendall(cmd)
    except OSError as e:
        sys.exit(f'connection error: {e}')
    print(f'sent {len(cmd)} bytes')
