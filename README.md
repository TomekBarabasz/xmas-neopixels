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

2D animations live in `animations2d.py` (all parameters are optional integers, 100 = 1.0):
`plasma`, `lava`, `aurora`, `scroll`, `face`, `snow`, `fireworks`, `ripples`, `spiral`, `tree`, `demo`.

`make_font.py` converts `data/font_5x7.png` to `data/font_5x7.bin` (6 byte header + 5 column bytes per glyph, bit 0 = top row).
