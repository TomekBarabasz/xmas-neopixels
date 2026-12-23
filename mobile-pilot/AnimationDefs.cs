namespace Xmas_Led_Ctrl;

/// <summary>One parameter of an animation, in the order it is sent to the controller.</summary>
public class ParamDef
{
    /// <summary>Wire type: 'B' = uint8, 'b' = int8, 'H' = uint16, 'h' = int16 (little endian),
    /// 'S' = text: length (uint8) followed by ASCII characters.</summary>
    public char Type { get; }
    public string Name { get; }
    public int Default { get; }
    public int Min { get; }
    public int Max { get; }
    /// <summary>When set the parameter is a list of named options (value = index).</summary>
    public string[]? Choices { get; init; }
    /// <summary>When true the parameter is an on/off switch (0 / 1).</summary>
    public bool IsToggle { get; init; }
    /// <summary>The slider snaps to multiples of this value.</summary>
    public int Step { get; init; } = 1;
    public int Value { get; set; }
    /// <summary>Value of a text parameter (type 'S').</summary>
    public string Text { get; set; } = "";
    public string DefaultText { get; } = "";
    public bool IsText => Type == 'S';
    public const int MaxTextLength = 200;

    public ParamDef(char type, string name, int defaultValue, int min, int max)
    {
        Type = type;
        Name = name;
        Default = defaultValue;
        Min = min;
        Max = max;
        Value = defaultValue;
    }

    /// <summary>Text parameter.</summary>
    public ParamDef(string name, string defaultText)
    {
        Type = 'S';
        Name = name;
        DefaultText = defaultText;
        Text = defaultText;
    }

    /// <summary>The fonts of the controller are ASCII only: Polish letters lose their marks,
    /// anything else unknown becomes '?'.</summary>
    public static byte[] ToWireText(string text)
    {
        const string from = "ąćęłńóśźżĄĆĘŁŃÓŚŹŻ";
        const string to   = "acelnoszzACELNOSZZ";
        var bytes = new List<byte>();
        foreach (char ch in text)
        {
            if (bytes.Count >= MaxTextLength) break;
            int i = from.IndexOf(ch);
            char c = i >= 0 ? to[i] : ch;
            bytes.Add(c >= ' ' && c <= '~' ? (byte)c : (byte)'?');
        }
        return bytes.ToArray();
    }
}

/// <summary>A tile on the main page: an animation of the controller with its parameters.</summary>
public class AnimationDef
{
    private const byte CmdStartAnimation = 1;

    /// <summary>Unique key of the tile, used to remember its settings.</summary>
    public string Key { get; }
    public string Title { get; }
    public ushort AnimationId { get; }
    public Color Background { get; }
    public Color TextColor { get; }
    public List<ParamDef> Params { get; }
    /// <summary>When set the tile sends this command followed by the parameters only
    /// (a setting of the controller, not an animation).</summary>
    public byte? RawCommand { get; init; }

    public AnimationDef(string key, string title, ushort animationId, string background, string textColor, params ParamDef[] parameters)
    {
        Key = key;
        Title = title;
        AnimationId = animationId;
        Background = Color.FromArgb(background);
        TextColor = Color.FromArgb(textColor);
        Params = parameters.ToList();
    }

    /// <summary>cmd (1 byte) | animation id (uint16) | parameters size (uint16) | parameters</summary>
    public byte[] BuildCommand()
    {
        using var body = new MemoryStream();
        using (var w = new BinaryWriter(body, System.Text.Encoding.UTF8, leaveOpen: true))
        {
            foreach (var p in Params)
            {
                if (p.IsText)
                {
                    byte[] text = ParamDef.ToWireText(p.Text);
                    w.Write((byte)text.Length);
                    w.Write(text);
                    continue;
                }
                int v = Math.Clamp(p.Value, p.Min, p.Max);
                switch (p.Type)
                {
                    case 'B': w.Write((byte)v); break;
                    case 'b': w.Write((sbyte)v); break;
                    case 'H': w.Write((ushort)v); break;
                    case 'h': w.Write((short)v); break;
                    default: throw new InvalidOperationException($"unknown parameter type '{p.Type}'");
                }
            }
        }
        byte[] prms = body.ToArray();
        if (RawCommand is byte raw)
        {
            return new[] { raw }.Concat(prms).ToArray();
        }

        using var msg = new MemoryStream();
        using (var w = new BinaryWriter(msg, System.Text.Encoding.UTF8, leaveOpen: true))
        {
            w.Write(CmdStartAnimation);
            w.Write(AnimationId);
            w.Write((ushort)prms.Length);
            w.Write(prms);
        }
        return msg.ToArray();
    }

    public void LoadSettings()
    {
        foreach (var p in Params)
        {
            if (p.IsText) p.Text = Preferences.Default.Get(PrefKey(p), p.DefaultText);
            else p.Value = Math.Clamp(Preferences.Default.Get(PrefKey(p), p.Default), p.Min, p.Max);
        }
    }

    public void SaveSettings()
    {
        foreach (var p in Params)
        {
            if (p.IsText) Preferences.Default.Set(PrefKey(p), p.Text);
            else Preferences.Default.Set(PrefKey(p), p.Value);
        }
    }

    public void ResetToDefaults()
    {
        foreach (var p in Params)
        {
            p.Value = p.Default;
            p.Text = p.DefaultText;
        }
    }

    private string PrefKey(ParamDef p) => $"anim.{Key}.{p.Name}";
}

public static class AnimationCatalog
{
    // animation ids, see Animation::create in components/neopixels/animations.cpp
    private const byte CmdSetMaxCurrent = 4;
    private const ushort Random = 3, RandomWalk = 12, DigitalRain = 13, Plasma = 15, Lava = 16, Aurora = 17, Scroll = 18, Blobs = 19, Life = 20;

    private static AnimationDef MakeRandom(string key, string title, string bg, string fg, int delayNew, int delayFade, int fade) =>
        new(key, title, Random, bg, fg,
            new ParamDef('H', "delay new [ms]", delayNew, 5, 2000),
            new ParamDef('H', "delay fade [ms]", delayFade, 5, 500),
            new ParamDef('B', "fade", fade, 0, 255));

    private static AnimationDef MakeRandomWalk(string key, string title, string bg, string fg,
                                               int delay, int fadeDelay, int hueMin, int hueMax, int hueInc, int hueWrap, int fade) =>
        new(key, title, RandomWalk, bg, fg,
            new ParamDef('H', "delay [ms]", delay, 5, 500),
            new ParamDef('H', "fade delay [ms]", fadeDelay, 5, 1000),
            new ParamDef('H', "hue min", hueMin, 0, 360),
            new ParamDef('H', "hue max", hueMax, 0, 360),
            new ParamDef('b', "hue inc", hueInc, -20, 20),
            new ParamDef('B', "hue wrap", hueWrap, 0, 1) { IsToggle = true },
            new ParamDef('B', "fade", fade, 0, 255));

    private static AnimationDef MakeDigitalRain(string key, string title, string bg, string fg,
                                                int delay, int hueMin, int hueMax, int hueInc, int hueMode, int tailMax) =>
        new(key, title, DigitalRain, bg, fg,
            new ParamDef('H', "delay [ms]", delay, 10, 1000),
            new ParamDef('H', "hue min", hueMin, 0, 360),
            new ParamDef('H', "hue max", hueMax, 0, 360),
            new ParamDef('B', "hue inc", hueInc, 0, 30),
            new ParamDef('B', "hue mode", hueMode, 0, 2) { Choices = new[] { "bounce", "wrap", "random" } },
            new ParamDef('H', "color value", 100, 0, 255),
            new ParamDef('B', "head length", 1, 0, 10),
            new ParamDef('B', "tail length min", 10, 1, 28),
            new ParamDef('B', "tail length max", tailMax, 1, 28));

    private static ParamDef Speed() => new('H', "speed (500 = normal)", 500, 0, 3000);
    private static ParamDef Brightness() => new('B', "brightness [%]", 100, 5, 100);
    private static ParamDef Flip() => new('B', "upside down", 0, 0, 1) { IsToggle = true };

    public static List<AnimationDef> Create() => new()
    {
        MakeRandom("rand-slow", "random\nslow", "#FF6B6B", "#FFFFFF", 400, 20, 220),
        MakeRandom("rand-fast", "random\nfast", "#4ECDC4", "#FFFFFF", 40, 20, 200),
        MakeRandomWalk("rwalk-fast", "random\nwalk\nfast", "#45B7D1", "#FFFFFF", 25, 150, 0, 360, 1, 0, 230),
        MakeRandomWalk("rwalk-slow", "random\nwalk\nslow", "#96CEB4", "#FFFFFF", 25, 100, 0, 360, 1, 0, 200),
        MakeRandomWalk("rwalk-blue-slow", "random\nwalk\nblue\nslow", "#FFEAA7", "#2D3436", 50, 150, 240, 360, 1, 0, 235),
        MakeDigitalRain("drain", "digital\nrain", "#DFE6E9", "#2D3436", 80, 120, 120, 0, 0, 25),
        MakeDigitalRain("drain-rnd", "digital\nrain\nrandom", "#A29BFE", "#FFFFFF", 150, 0, 360, 0, 2, 25),
        MakeDigitalRain("drain-blue", "digital\nrain\nblue", "#FD79A8", "#FFFFFF", 150, 240, 360, 1, 0, 20),

        new("plasma", "plasma", Plasma, "#8E44AD", "#FFFFFF",
            Speed(),
            new ParamDef('H', "scale (100 = normal)", 100, 30, 300),
            new ParamDef('B', "palette", 0, 0, 4) { Choices = new[] { "rainbow", "lava", "ocean", "xmas", "purple" } },
            new ParamDef('H', "color speed", 100, 0, 500),
            Brightness(),
            Flip()),
        new("lava", "lava", Lava, "#E67E22", "#FFFFFF",
            Speed(),
            new ParamDef('B', "blobs", 6, 1, 12),
            new ParamDef('H', "blob size (100 = normal)", 100, 40, 200),
            new ParamDef('B', "palette", 0, 0, 3) { Choices = new[] { "classic", "blue", "pink", "xmas" } },
            Brightness(),
            Flip(),
            new ParamDef('H', "merging of blobs (0 = only overlap)", 400, 0, 800) { Step = 10 }),
        new("blobs", "colour\nblobs", Blobs, "#D35400", "#FFFFFF",
            Speed(),
            new ParamDef('B', "balls", 4, 1, 8),
            new ParamDef('H', "ball radius (100 = 1 lamp row)", 300, 100, 800) { Step = 10 },
            new ParamDef('H', "merging of balls (0 = never)", 200, 0, 600) { Step = 10 },
            new ParamDef('H', "hue min", 0, 0, 360),
            new ParamDef('H', "hue max", 360, 0, 360),
            new ParamDef('h', "hue drift [deg/s]", 0, -90, 90),
            new ParamDef('B', "attraction (0 = free flight)", 10, 0, 100),
            Brightness(),
            Flip()),
        new("life", "game\nof life", Life, "#27AE60", "#FFFFFF",
            Speed(),
            new ParamDef('B', "rule", 0, 0, 2) { Choices = new[] { "never ending", "calm maze", "classic" } },
            new ParamDef('B', "life span [generations]", 30, 4, 120),
            new ParamDef('H', "hue of a newborn cell", 60, 0, 360),
            new ParamDef('H', "hue of an old cell", 260, 0, 360),
            new ParamDef('B', "sow new cells below [% alive]", 25, 0, 50),
            new ParamDef('B', "fewer births above [% alive]", 33, 10, 60),
            new ParamDef('H', "fade [ms]", 150, 0, 500) { Step = 10 },
            new ParamDef('B', "wrap around the edges", 1, 0, 1) { IsToggle = true },
            Brightness(),
            Flip()),
        new("aurora", "aurora", Aurora, "#16A085", "#FFFFFF",
            Speed(),
            Brightness(),
            Flip()),
        // the order of parameters must match ScrollAnimation.cpp; the text goes last
        new("scroll", "text\nscroll", Scroll, "#2C3E50", "#FFFFFF",
            Speed(),
            new ParamDef('B', "font", 1, 0, 1) { Choices = new[] { "thin", "bold" } },
            new ParamDef('B', "letter spacing", 2, 0, 6),
            new ParamDef('H', "letter height (0 = auto, 200 = 2 lamps per row)", 0, 0, 400),
            new ParamDef('H', "letter width [%]", 100, 30, 150),
            new ParamDef('B', "wave height", 3, 0, 10),
            new ParamDef('B', "wave length", 24, 4, 60),
            new ParamDef('H', "wave speed", 100, 0, 400),
            new ParamDef('B', "colors", 0, 0, 4) { Choices = new[] { "hue per row", "chrome", "hue along the text", "fire", "xmas" } },
            new ParamDef('H', "hue min", 0, 0, 360),
            new ParamDef('H', "hue max", 360, 0, 360),
            new ParamDef('b', "hue step", 20, -60, 60),
            new ParamDef('h', "hue speed", 100, -400, 400),
            new ParamDef('B', "background", 1, 0, 2) { Choices = new[] { "black", "raster bars", "stars" } },
            new ParamDef('B', "smooth scrolling", 1, 0, 1) { IsToggle = true },
            new ParamDef('H', "fade [ms]", 60, 0, 300),
            Brightness(),
            Flip(),
            new ParamDef("text", "WESOLYCH SWIAT!  ")),
        // not an animation : capacity of the power supply, the controller dims brighter frames
        new("max-current", "power\nlimit", 0, "#636E72", "#FFFFFF",
            new ParamDef('H', "max current of the lamps [mA] (0 = no limit)", 6000, 0, 30000) { Step = 100 }) { RawCommand = CmdSetMaxCurrent },
    };
}
