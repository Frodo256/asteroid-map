# Asteroid Map

A map app for AsteroidOS, built against the Qt 6 nightly SDK and tuned for
small, round displays and devices with limited connectivity.

Position data comes from **gpscore**, the root GNSS service that publishes on
the system D-Bus as `org.asteroidos.GpsCore`. The map uses the same gpscore
D-Bus client logic as `asteroidgps`, with its Geoclue Hybris fallback for
devices where gpscore is not running. GPS is only started when enabled in the
map settings or when the locate button is pressed, so it does not drain the
battery while the app is merely open.

## Usage

- Zoom with the on-screen buttons or with pinch-to-zoom.
- The map follows the GPS position until you drag or pinch it; press the
  'target' button at any time to resume following (and start GPS if needed).
- Multiple compass modes help you get your bearings. Tap to switch between
  compass indicator and map bearing, reset with a long press.
- Set waypoints to mark areas of interest with a selectable icon. Tap to edit
  or delete waypoints.

## Runtime requirements

The generated `asteroid-map-*.ipk` depends on:

- `libasteroidapp6-2`, `qtbase`, `qtdeclarative-qmlplugins`
- `nemo-qml-plugin-configuration` (persistent settings)
- `gpscore` (position source)
- `qtpositioning-qmlplugins`, `qtpositioning-plugins`, `libqt6location-qmlplugins`,
  `libqt6location-plugins` (map rendering and coordinates)
- `qtsensors-qmlplugins` (compass)

On the TicWatch Pro 2020 nightly, install the Qt Location packages first if
they are not present yet:

```sh
opkg update
opkg install libqt6location-qmlplugins libqt6location-plugins \
    qtpositioning-qmlplugins qtpositioning-plugins
```

`gpscore.service` must be enabled and running:

```sh
systemctl status gpscore --no-pager
```

## Build

Use the Qt 6 nightly SDK (the same one used for `gpscore` and `asteroidgps`):

```sh
source "$HOME/oecore-x86_64-qt6/environment-setup-armv7vehf-neon-oe-linux-gnueabi"
unset LD_LIBRARY_PATH

cmake -S . -B build-qt6 \
  -DCMAKE_INSTALL_PREFIX:PATH=/usr \
  -DCMAKE_PROGRAM_PATH="$SDKTARGETSYSROOT/usr/bin"
cmake --build build-qt6 --target package
```

The result is `build-qt6/asteroid-map-2.1.0.ipk`. Install it with:

```sh
scp build-qt6/asteroid-map-2.1.0.ipk ceres@WATCH_IP:
ssh -t ceres@WATCH_IP "sudo opkg install --force-reinstall /home/ceres/asteroid-map-2.1.0.ipk"
```

## Planned features and ideas

- Manual caching/downloading of map tiles - useful when offline. The plugin
  already caches tiles automatically, but it might be worth exposing this to
  the user.
- Importing navigation routes - perhaps from a paired device as GPX.
- Some sort of navigation system running directly on the watch.
