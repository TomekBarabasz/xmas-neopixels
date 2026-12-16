using System.Net.Sockets;

namespace Xmas_Led_Ctrl
{
    public partial class MainPage : ContentPage
    {
        private readonly TcpClientService _tcpClient;
        private readonly List<AnimationDef> _animations = AnimationCatalog.Create();
        private readonly Dictionary<Button, AnimationDef> _tiles = new();

        // holding a tile this long opens its settings instead of starting the animation
        private const int LongPressMs = 3000;
        private const double TileHeight = 120;
        private CancellationTokenSource? _pressCts;
        private bool _longPressHandled;

        public MainPage(TcpClientService tcpClient)
        {
            InitializeComponent();
            _tcpClient = tcpClient;
            _tcpClient.ConnectionStateChanged += OnConnectionStateChanged;
            BuildTiles();
        }

        private void BuildTiles()
        {
            for (int i = 0; i < _animations.Count; i++)
            {
                var animation = _animations[i];
                animation.LoadSettings();

                if (i % 2 == 0)
                    TilesGrid.RowDefinitions.Add(new RowDefinition(new GridLength(TileHeight)));

                var tile = new Button
                {
                    Text = animation.Title,
                    BackgroundColor = animation.Background,
                    TextColor = animation.TextColor,
                    LineBreakMode = LineBreakMode.WordWrap,
                    FontSize = 20,
                    FontAttributes = FontAttributes.Bold
                };
                tile.Pressed += OnTilePressed;
                tile.Released += OnTileReleased;
                tile.Clicked += OnTileClicked;
                _tiles[tile] = animation;
                TilesGrid.Add(tile, i % 2, i / 2);
            }
        }

        private void OnConnectionStateChanged(object? sender, bool isConnected)
        {
            MainThread.BeginInvokeOnMainThread(() =>
            {
                ConnectionStatusCheckBox.IsChecked = isConnected;
            });
        }

        private async void OnConnectClicked(object sender, EventArgs e)
        {
            if (_tcpClient.IsConnected)
            {
                // Disconnect if already connected
                _tcpClient.Disconnect();
                ConnectButton.Text = "Connect";
            }
            else
            {
                // Parse IP address and port
                var input = IpAddressEntry.Text?.Trim();
                if (string.IsNullOrEmpty(input))
                {
                    await DisplayAlert("Error", "Please enter IP address and port", "OK");
                    return;
                }

                var parts = input.Split(':');
                if (parts.Length != 2)
                {
                    await DisplayAlert("Error", "Invalid format. Use IP:Port (e.g., 192.168.1.10:1234)", "OK");
                    return;
                }

                if (!int.TryParse(parts[1], out int port))
                {
                    await DisplayAlert("Error", "Invalid port number", "OK");
                    return;
                }

                // Disable button during connection attempt
                ConnectButton.IsEnabled = false;
                ConnectButton.Text = "Connecting...";

                bool connected = await _tcpClient.ConnectAsync(parts[0], port);

                ConnectButton.IsEnabled = true;

                if (!connected)
                {
                    ConnectButton.Text = "Connect";
                    await DisplayAlert("Error", "Failed to connect to server", "OK");
                }
                else
                {
                    ConnectButton.Text = "Disconnect";
                }
            }
        }

        private async void OnTilePressed(object? sender, EventArgs e)
        {
            if (sender is not Button tile || !_tiles.TryGetValue(tile, out var animation))
                return;

            _longPressHandled = false;
            _pressCts?.Cancel();
            var cts = new CancellationTokenSource();
            _pressCts = cts;
            try
            {
                await Task.Delay(LongPressMs, cts.Token);
            }
            catch (TaskCanceledException)
            {
                return;     // released earlier : a normal tap, handled in OnTileClicked
            }
            if (cts.IsCancellationRequested)
                return;

            _longPressHandled = true;
            try
            {
                HapticFeedback.Default.Perform(HapticFeedbackType.LongPress);
            }
            catch (Exception)
            {
                // no vibration (not supported or no permission) - not important
            }
            await Navigation.PushAsync(new SettingsPage(animation, _tcpClient));
        }

        private void OnTileReleased(object? sender, EventArgs e)
        {
            _pressCts?.Cancel();
        }

        private async void OnTileClicked(object? sender, EventArgs e)
        {
            if (_longPressHandled)
            {
                // this click ends a long press that has already opened the settings
                _longPressHandled = false;
                return;
            }
            if (sender is Button tile && _tiles.TryGetValue(tile, out var animation))
                await SendAnimation(animation);
        }

        private async Task SendAnimation(AnimationDef animation)
        {
            if (!_tcpClient.IsConnected)
            {
                await DisplayAlert("Error", "Not connected to server", "OK");
                return;
            }

            bool success = await _tcpClient.SendDataAsync(animation.BuildCommand());
            if (!success)
            {
                await DisplayAlert("Error", "Failed to send command", "OK");
            }
        }
    }
}
