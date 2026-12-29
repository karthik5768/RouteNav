# RouteNav Android app

Does what the web page does, but keeps working with the screen off or another app open.
The ESP32 sketch (`routenav_esp32c3.ino`) does not change: the app sends the same packets.

## Build it

1. Install Android Studio and open this folder (`RouteNavApp`).
2. Let Gradle sync. If it offers to upgrade the Android Gradle plugin, Kotlin or Gradle, accept.
3. Phone: Settings > About phone > tap Build number 7 times, then Developer options > turn on USB debugging.
4. Plug the phone in, pick it at the top of Android Studio, and press Run.

## Use it

1. Power the ESP32. Open the app, allow Location, Nearby devices (Bluetooth) and Notifications.
2. Paste your Mapbox public token (once; it is remembered).
3. Destination: type `latitude, longitude`, or in Google Maps open a place, tap Share and choose RouteNav.
4. Tap Start, then leave the app. A notification shows while it runs; its Stop button ends the trip.

## Keep it alive

- Settings > Apps > RouteNav > Battery > Unrestricted (some phones kill background apps otherwise).
- Location must be on.

## Files

- `NavService.kt` GPS, route following, rerouting. Runs as a foreground service.
- `BleLink.kt` finds the ESP32, connects, reconnects, sends packets.
- `Router.kt` Mapbox Directions call. Replace this file to use another routing service.
- `Pack.kt` packet formats. `Geo.kt` distance, snapping, simplifying. `DestParser.kt` reads coordinates and shared links.

## Tuning (top of `NavService.kt`)

`OFF_ROUTE_M`, `OFF_ROUTE_FIXES`, `REROUTE_MIN_MS`, `MAX_SENT_POINTS`.

## APIs:
- Mapbox Directions API for routes
- Mapbox Vector Tiles API for background tiles
- Mapbox Temporary Geocoding API for destination input

## Auto disconnect
- Scans every 5 seconds for a connection to the ESP32. If no ping is recieved for 60 seconds, the service stops.
- If the ESP32 was never connected in the first place, wait till 3 minutes

## Arrived at destination
- Arrived when in a 25m radius of the destination
- Or, when in 80m radius of destination and stood still for 15 seconds
