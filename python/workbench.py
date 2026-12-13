import pygame,sys,argparse,unittest,re
from pathlib import Path
from datetime import datetime
from time import sleep,perf_counter
from animations import (
    HorizontalWave,
    RandomWalk,
    #RandomWalk_TestCase,
    DigitalRain, 
    #DigitalRain_TestCase, 
    GameOfLife, 
    WorleyNoise,
    Metaballs,
    Fire,
    Lissajous,
    Lissajous_TestCase
)
from animations2d import ANIMATIONS_2D
from utils import loadConfigFile
from random import Random

def got_quit_event(events):
    for event in events:
        if event.type == pygame.QUIT:
            return True
        elif event.type == pygame.KEYDOWN:
            if event.key == pygame.K_ESCAPE or event.unicode == 'q':
                return True
    return False

def drawNeopixels(screen,height,colors,config,args):
    psize = config.pixel_size
    psx,psy = config.pixel_spacing_h, config.pixel_spacing_v
    ox = psx
    # optional random misalignment of the lamps, like on the real wall
    rnd = Random(1)
    jitter = args.jitter or 0
    
    for ist,np,step in config.strips:
        start,end,step = (ist,ist+np,1) if step==1 else (ist+np-1,ist-1,-1)
        dy = psy if Args.uniform_spacing else int( (height - np * config.pixel_size) / (np + 1) + 0.5)
        oy = dy
        for ci in range(start,end,step):            
            try:
                pygame.draw.rect(screen,colors[ci],(ox+rnd.randint(-jitter,jitter),oy+rnd.randint(-jitter,jitter),psize,psize),0)
            except:
                print(f' strip ( {ist},{np},{step} )')
                print(f'idx {ci} ox={ox} oy={oy} color {colors[ci]}')
                raise
            oy = oy + psize + dy
        ox = ox + psize + psx
    
def parseAnimationParameters(name_and_params):
    class Params:
        pass
    #format :name,param=val[.BHI][,param=val[.BHI]]
    #val is a number (dec or 0x..) or any text; a text value may contain commas
    parts = name_and_params.split(',')
    name = parts[0]
    if len(parts)==1:
        return name,None
    params = Params()
    last = None
    for prm in parts[1:]:
        if '=' not in prm:
            if last is not None and isinstance(getattr(params,last),str):
                setattr(params,last, getattr(params,last) + ',' + prm)
            else:
                print('invalid parameter',prm)
            continue
        pn,v = prm.split('=',1)
        m = re.fullmatch(r'(-?(?:0x[\da-fA-F]+|\d+))(?:\.[BHI])?', v)
        setattr(params,pn, int(m.group(1),0) if m else v)
        last = pn
    return name,params

Animations = {  'hwave' : HorizontalWave,
                'rwalk' : RandomWalk,
                'drain' : DigitalRain,
                'gol'   : GameOfLife,
                'worley': WorleyNoise,
                'mballs': Metaballs,
                'fire'  : Fire,
                'lissajous' : Lissajous
}

def createAnimation(name_and_params,config):
    name,params = parseAnimationParameters(name_and_params or 'list')
    if name in ANIMATIONS_2D:
        #new style animations : all parameters have defaults
        return ANIMATIONS_2D[name](params,config)
    if name not in Animations:
        print('available animations:')
        for n,a in {**Animations, **ANIMATIONS_2D}.items():
            print(f'  {n:10} {a.getParams() if hasattr(a,"getParams") else ""}')
        return None
    if params is None:
        print("please provide animation parametrers :", Animations[name].getParams())
        return None
    return Animations[name](params,config)

def main(Args):
    Config = loadConfigFile(Args.config)
    animation = createAnimation(Args.animation, Config)
    if animation is None:
        return
    longest_strip = max( [s[1] for s in Config.strips] ) + 1
    if Args.display is not None:
        width,height = tuple(map(int, Args.display.split(',')))
    else:
        width  = len(Config.strips) * Config.pixel_size + (len(Config.strips) +1) * Config.pixel_spacing_h
        height = longest_strip * Config.pixel_size + (longest_strip +1) * Config.pixel_spacing_v
    screen_size = width,height
    print('screen size is',screen_size)
    pygame.init()
    screen = pygame.display.set_mode(screen_size)
    background=0,0,0
    
    clock = pygame.time.Clock()
    tm = perf_counter()
    while True:
        events = pygame.event.get()
        if got_quit_event(events):
            break
        screen.fill(background)
        # dt = real time since the previous step (including drawing), so animations run
        # at the same speed as on the controller
        now = perf_counter()
        dt,tm = now-tm,now
        colors = animation.step(dt)
        drawNeopixels(screen,height,colors,Config,Args)
        pygame.display.flip()
        clock.tick(Args.fps)
    
#-a=hwave,delay_ms=50,hue_step=20,hue_inc=20
if __name__ == '__main__':
    parser = argparse.ArgumentParser(description="neopixels animation workbench")
    parser.add_argument("config", type=Path, help='workbench config file')
    parser.add_argument("-test", action='store_true', help='execute unittests')
    parser.add_argument("-display","-d",type=str, help="screen size width,height")
    parser.add_argument("-animation","-a",type=str, help="animation name and params, ex.: a=hwave,delay_ms=50,hue_step=20,hue_inc=20")
    parser.add_argument("-fps",type=int, default=120, help='frame rate limit')
    parser.add_argument("-jitter","-j",type=int, default=0, help='random misalignment of lamps in screen pixels (like on the real wall)')
    parser.add_argument("-uniform_spacing", "-u", action='store_true', help='uniform pixel spacing')
    Args = parser.parse_args()
    if Args.test:
        unittest.main(argv=[__file__])
    else:
        main(Args)

