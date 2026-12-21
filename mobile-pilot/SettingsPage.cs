namespace Xmas_Led_Ctrl;

/// <summary>Settings of one animation tile. Opened by holding the tile for 3 seconds.</summary>
public class SettingsPage : ContentPage
{
    private readonly AnimationDef _animation;
    private readonly TcpClientService _tcpClient;
    private readonly VerticalStackLayout _paramsLayout = new() { Spacing = 14 };
    private readonly Label _statusLabel = new() { FontSize = 13, HorizontalTextAlignment = TextAlignment.Center };

    public SettingsPage(AnimationDef animation, TcpClientService tcpClient)
    {
        _animation = animation;
        _tcpClient = tcpClient;
        Title = animation.Title.Replace('\n', ' ');

        var applyButton = new Button { Text = "Apply", FontAttributes = FontAttributes.Bold };
        applyButton.Clicked += async (_, _) => await ApplyAsync();

        var resetButton = new Button { Text = "Defaults" };
        resetButton.Clicked += async (_, _) =>
        {
            _animation.ResetToDefaults();
            BuildParamControls();
            await ApplyAsync();
        };

        var buttons = new Grid
        {
            ColumnSpacing = 10,
            ColumnDefinitions = { new ColumnDefinition(GridLength.Star), new ColumnDefinition(GridLength.Star) }
        };
        buttons.Add(resetButton, 0, 0);
        buttons.Add(applyButton, 1, 0);

        BuildParamControls();

        Content = new ScrollView
        {
            Content = new VerticalStackLayout
            {
                Padding = 16,
                Spacing = 18,
                Children = { _paramsLayout, buttons, _statusLabel }
            }
        };
    }

    private void BuildParamControls()
    {
        _paramsLayout.Children.Clear();
        // text first : it is what one changes most often
        foreach (var p in _animation.Params.Where(p => p.IsText))
            _paramsLayout.Children.Add(MakeControl(p));
        foreach (var p in _animation.Params.Where(p => !p.IsText))
            _paramsLayout.Children.Add(MakeControl(p));
    }

    private View MakeControl(ParamDef p)
    {
        if (p.IsText)
        {
            var entry = new Entry { Text = p.Text, MaxLength = ParamDef.MaxTextLength, ReturnType = ReturnType.Send, FontSize = 18 };
            entry.TextChanged += (_, e) => p.Text = e.NewTextValue ?? "";
            entry.Completed += async (_, _) => await ApplyAsync();
            return new VerticalStackLayout
            {
                Spacing = 2,
                Children = { new Label { Text = p.Name, FontSize = 16 }, entry }
            };
        }

        if (p.IsToggle)
        {
            var sw = new Switch { IsToggled = p.Value != 0, HorizontalOptions = LayoutOptions.End, VerticalOptions = LayoutOptions.Center };
            sw.Toggled += async (_, e) =>
            {
                p.Value = e.Value ? 1 : 0;
                await ApplyAsync();
            };
            var row = new Grid { ColumnDefinitions = { new ColumnDefinition(GridLength.Star), new ColumnDefinition(GridLength.Auto) } };
            row.Add(new Label { Text = p.Name, FontSize = 16, VerticalOptions = LayoutOptions.Center }, 0, 0);
            row.Add(sw, 1, 0);
            return row;
        }

        if (p.Choices != null)
        {
            var picker = new Picker { Title = p.Name, ItemsSource = p.Choices.ToList() };
            picker.SelectedIndex = Math.Clamp(p.Value, 0, p.Choices.Length - 1);
            picker.SelectedIndexChanged += async (_, _) =>
            {
                if (picker.SelectedIndex < 0) return;
                p.Value = picker.SelectedIndex;
                await ApplyAsync();
            };
            return new VerticalStackLayout
            {
                Spacing = 2,
                Children = { new Label { Text = p.Name, FontSize = 16 }, picker }
            };
        }

        var label = new Label { Text = $"{p.Name}: {p.Value}", FontSize = 16 };
        // Maximum must be set before Minimum (the default range of a Slider is 0..1)
        var slider = new Slider { Maximum = p.Max, Minimum = p.Min, Value = p.Value };
        slider.ValueChanged += (_, e) =>
        {
            p.Value = (int)Math.Round(e.NewValue / p.Step) * p.Step;
            label.Text = $"{p.Name}: {p.Value}";
        };
        // the animation restarts when new parameters arrive, so send only when the finger is lifted
        slider.DragCompleted += async (_, _) => await ApplyAsync();
        return new VerticalStackLayout { Spacing = 2, Children = { label, slider } };
    }

    private async Task ApplyAsync()
    {
        _animation.SaveSettings();
        if (!_tcpClient.IsConnected)
        {
            _statusLabel.Text = "Saved (not connected - nothing sent)";
            return;
        }
        bool ok = await _tcpClient.SendDataAsync(_animation.BuildCommand());
        _statusLabel.Text = ok ? "Sent" : "Failed to send";
    }
}
