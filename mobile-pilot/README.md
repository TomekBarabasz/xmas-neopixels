# mobile-pilot
Phone remote for the neopixel wall (.NET MAUI, Android). Tiles are defined in `AnimationDefs.cs`
(animation id + list of parameters). Tap a tile to start the animation, hold it for 3 seconds to open
its settings; settings are remembered on the phone. The address of the controller (`ip:port`, port 1234)
is set in the app; the phone has to be in the same WiFi network as the ESP32.

Everything below is done from the command line, in this directory.

## One-time setup of the PC
1. Install the [.NET 9 SDK](https://dotnet.microsoft.com/download), then the Android workload:

       dotnet workload install maui-android

2. Android SDK and JDK - skip if Android Studio or Visual Studio already installed them. Otherwise let
   the build download them (pick any two empty directories):

       dotnet build -t:InstallAndroidDependencies -f net9.0-android -p:TargetFrameworks=net9.0-android -p:AndroidSdkDirectory=$HOME/android-sdk -p:JavaSdkDirectory=$HOME/android-jdk -p:AcceptAndroidSdkLicenses=True

   `adb` is then in `$HOME/android-sdk/platform-tools` - add it to `PATH`.

`-p:TargetFrameworks=net9.0-android` builds the Android app only; without it the project also wants
the Mac / Windows workloads.

## One-time setup of the phone
1. Settings -> About phone -> tap "Build number" 7 times.
2. Settings -> Developer options -> switch on "USB debugging".
3. Connect the cable and accept "Allow USB debugging?" on the phone. The phone must be listed as `device`:

       adb devices

## Build and install
Phone connected, one command builds the release and installs it:

    dotnet build -t:Install -c Release -f net9.0-android -p:TargetFrameworks=net9.0-android

Or build an APK file and install it separately (it can also be copied to the phone and opened there):

    dotnet publish -c Release -f net9.0-android -p:TargetFrameworks=net9.0-android -p:AndroidPackageFormat=apk
    adb install -r bin/Release/net9.0-android/publish/com.companyname.xmasledctrl-Signed.apk

Use the Release configuration: a Debug build installed by hand does not start, because it expects
the development tools to deliver a part of the code.

## Useful
    adb shell monkey -p com.companyname.xmasledctrl 1        # start the app
    adb logcat -s DOTNET:* AndroidRuntime:*                  # log of the app, crashes
    adb uninstall com.companyname.xmasledctrl                # remove it (settings of the tiles are lost)

Without a cable (Android 11+): Developer options -> "Wireless debugging" -> "Pair device with pairing code",
then

    adb pair <ip>:<pairing port>
    adb connect <ip>:<port shown on the Wireless debugging screen>

and install as above.

`adb install` fails with `INSTALL_FAILED_UPDATE_INCOMPATIBLE` when the phone has a copy built on
another PC (signed with a different key): uninstall it first.
