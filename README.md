# xmas-neopixels
WS2811 neopixels driver using ESP32
- Wifi configurable (1st stage)
- Audio rective (2nd stage)

## Python workbench (`python/`)
Simulator of the wall (pygame) used to prototype animations before porting them to `components/neopixels`.

    python workbench.py config.json -a list                  # list animations and their parameters
    python workbench.py config.json -a demo                  # play all 2D animations
    python workbench.py config.json -a face -j 3             # -j : simulate misaligned lamps
    python workbench.py config.json -a "scroll,text=WESOLYCH SWIAT!,color=1,bg=2"
    python render_preview.py config.json -a face -o face.gif -t 20   # off-screen render to gif / png

2D animations live in `animations2d.py` (all parameters are optional integers, 100 = 1.0, except `speed` : 500 = normal speed):
`plasma`, `lava`, `aurora`, `scroll`, `face`, `snow`, `fireworks`, `ripples`, `spiral`, `tree`, `demo`.

`make_font.py` converts `data/font_5x7.png` to `data/font_5x7.bin` (6 byte header + 5 column bytes per glyph, bit 0 = top row).

## Field animations on the ESP32
`plasma`, `lava` and `aurora` are ported to `components/neopixels/FieldAnimations.cpp` (geometry in `Grid2D.cpp`).
They are started like every other animation: `cmd=1 (B) | animation id (H) | params size (H) | params`, little endian.
All parameters are optional (missing ones get the default), `speed` 500 = normal, `flip` 1 = upside down.

| id | animation | parameters |
|----|-----------|------------|
| 15 | plasma | `H speed=500, H scale=100, B palette=0 (rainbow, lava, ocean, xmas, purple), H color_speed=100, B brightness=100, B flip=0` |
| 16 | lava   | `H speed=500, B n_blobs=6, H size=100, B palette=0 (classic, blue, pink, xmas), B brightness=100, B flip=0` |
| 17 | aurora | `H speed=500, B brightness=100, B flip=0` |

Presets for `led-control.py` are in `python/animations.txt`.

## mobile-pilot
Tiles are defined in `AnimationDefs.cs` (animation id + list of parameters). Tap a tile to start the animation,
hold it for 3 seconds to open its settings; settings are remembered on the phone.

## Firmware update over WiFi (OTA)
The controller listens on TCP port 1235 for a new firmware (`main/ota_server.cpp`):

    idf.py build
    python python/ota-flash.py 192.168.1.10

The lamps go dark during the update, then the controller restarts into the new firmware. If the new
firmware does not come up (crash, no WiFi), the bootloader returns to the previous one. There is no
authentication - anyone in the WiFi network can send a firmware.

One-time setup (changes the partition table, so it has to be flashed over USB):

1. `idf.py menuconfig`
   - Serial flasher config -> Flash size -> **4 MB**
   - Partition Table -> **Custom partition table CSV**, file `partitions.csv`
   - Bootloader config -> **Enable app rollback support**
2. `idf.py build flash` over USB (bootloader, partition table and the application are all rewritten).

`sdkconfig.defaults` contains the same settings for a build without an existing `sdkconfig`.
