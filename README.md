# Asteroid Map
An asteroid map fork I build for personal use that implements a custom gps backend I call "gpscore", I made since asteroid os's Geoclue Hybris setup is broken on the nightlys. 
Like all my other asteroid os related projects it is build for and tested on a ticwatch pro 2020. It is a hobby project for personal use so its janky and most of the changes in this fork are vibe coded. 

Position data comes from **gpscore**, a root GNSS service that publishes on
the system D-Bus as `org.asteroidos.GpsCore`. Geoclue Hybris is still suported as a fallback for
devices where gpscore is not running. GPS is only started when enabled in the
map settings or when the locate button is pressed, so it does not drain the
battery while the app is merely open.

## Usage
->Same as on the normal Asteroid map app

- Zoom with the on-screen buttons or with pinch-to-zoom.
- The map follows the GPS position until you drag or pinch it; press the
  'target' button at any time to resume following (and start GPS if needed).
- Multiple compass modes help you get your bearings. Tap to switch between
  compass indicator and map bearing, reset with a long press.
- Set waypoints to mark areas of interest with a selectable icon. Tap to edit
  or delete waypoints.

## Runtime requirements

Asteroid map depends on:

- `libasteroidapp6-2`, `qtbase`, `qtdeclarative-qmlplugins`
- `nemo-qml-plugin-configuration` (persistent settings)
- `gpscore` (position source)
- `qtpositioning-qmlplugins`, `qtpositioning-plugins`, `libqt6location-qmlplugins`,
  `libqt6location-plugins` (map rendering and coordinates)
- `qtsensors-qmlplugins` (compass)

## Build

Cross-build with the Qt 6 nightly SDK, then install the generated .ipk on the watch with opkg.
