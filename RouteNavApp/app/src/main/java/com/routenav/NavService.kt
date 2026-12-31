package com.routenav

import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.SharedPreferences
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import java.util.Locale
import java.util.concurrent.Executors
import kotlin.math.roundToInt

/**
 * Runs while the screen is off: reads GPS, keeps the ESP32 connected, follows the route,
 * and asks for a new route when you leave it.
 */
class NavService : Service(), LocationListener {

    companion object {
        const val ACTION_START = "com.routenav.START"
        const val ACTION_STOP = "com.routenav.STOP"
        const val EX_LAT = "lat"
        const val EX_LON = "lon"
        const val EX_TOKEN = "token"
        const val EX_NAME = "name"
        private const val CHANNEL = "nav"
        private const val NOTIF_ID = 1

        // Tuning
        private const val MAX_SENT_POINTS = 600     // the ESP32 holds up to 800
        private const val OFF_ROUTE_M = 40.0        // metres away from the route that count as off route
        private const val OFF_ROUTE_FIXES = 4       // in a row, at about one fix per second
        private const val REROUTE_MIN_MS = 15000L   // never ask for a new route more often than this
        private const val ARRIVE_M = 25.0
        private const val NEAR_DEST_M = 80.0            // close to the destination and standing still also counts as arrived
        private const val NEAR_STILL_MS = 15000L
        private const val LINK_LOST_STOP_MS = 60000L    // the ESP32 was connected, then vanished (switched off): stop after this long
        private const val LINK_NEVER_STOP_MS = 180000L  // the ESP32 never connected at all: give it longer
        private const val ROAD_REFRESH_M = 100.0    // re-download the background roads after moving this far

        @Volatile
        var running = false
    }

    private class ActiveRoute(
        val full: List<LatLon>,
        val cum: DoubleArray,
        val steps: List<Step>,
        val stepIdx: IntArray,
        val sent: List<LatLon>,
        val cong: ByteArray
    ) {
        var last = 0
    }

    private class Snap(val i: Int, val dist: Double, val t: Double)

    private val handler = Handler(Looper.getMainLooper())
    private val exec = Executors.newSingleThreadExecutor()
    private val roadExec = Executors.newSingleThreadExecutor()   // separate, so slow tile downloads never delay a reroute
    private var lm: LocationManager? = null
    private var ble: BleLink? = null
    private var wake: PowerManager.WakeLock? = null

    private var dest = LatLon(0.0, 0.0)
    private var token = ""
    private var gen = 0                  // changes whenever the destination changes, so stale answers are ignored
    private var route: ActiveRoute? = null
    private var fetching = false
    private var lastRouteAttempt = 0L
    private var offCount = 0
    private var anchor: LatLon? = null
    private var lastHdg = 0.0
    private var arrived = false
    private var stillSince = 0L              // since when we have been standing near the destination (elapsed ms)
    private var everConnected = false        // has the ESP32 been connected during this run
    private var linkLostAt = 0L              // since when the ESP32 has not been connected (elapsed ms, 0 = connected)
    private var lastGpsFix = 0L              // when the last real GPS fix arrived (elapsed ms)
    private var routeFromCoarse = false      // the current route was planned from an approximate position
    private var roadMap: RoadMap? = null
    private var prefs: SharedPreferences? = null
    // Must stay a field: SharedPreferences only keeps a weak reference to its listeners.
    private val prefListener = SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
        when (key) {
            "style", "tiltLevel", "rpmRing", "rpmFull" -> sendSettings()
            "traffic" -> sendActiveRoute()                  // colours on or off: send the route again
            "tiles" -> {
                sendSettings()
                roadCenter = null                 // send (or stop sending) the parks, water and buildings
                roadNextTry = 0L
            }
        }
    }
    private var roadsBusy = false
    private var roadCenter: LatLon? = null
    private var roadNextTry = 0L

    /**
     * Stops navigation when the ESP32 has been gone for a while (for example you arrived and switched it off),
     * so the app does not keep rerouting and using GPS and data for nothing.
     */
    private val linkWatchdog = object : Runnable {
        override fun run() {
            val b = ble ?: return
            val now = SystemClock.elapsedRealtime()
            if (b.ready) {
                everConnected = true
                linkLostAt = 0L
            } else {
                if (linkLostAt == 0L) linkLostAt = now
                val limit = if (everConnected) LINK_LOST_STOP_MS else LINK_NEVER_STOP_MS
                if (now - linkLostAt >= limit) {
                    Status.log("ESP32 not connected for ${limit / 1000} s, stopping navigation")
                    stopSelf()
                    return
                }
            }
            handler.postDelayed(this, 5000)
        }
    }

    private fun markArrived(why: String) {
        if (arrived) return
        arrived = true
        Status.log("arrived ($why)")
        handler.postDelayed({ stopSelf() }, 20000)
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent == null || intent.action == ACTION_STOP) {
            stopSelf()
            return START_NOT_STICKY
        }
        val lat = intent.getDoubleExtra(EX_LAT, Double.NaN)
        val lon = intent.getDoubleExtra(EX_LON, Double.NaN)
        if (lat.isNaN() || lon.isNaN()) {
            stopSelf()
            return START_NOT_STICKY
        }
        dest = LatLon(lat, lon)
        token = intent.getStringExtra(EX_TOKEN) ?: ""
        Status.destName = intent.getStringExtra(EX_NAME) ?: ""
        Status.mapDest = dest
        Status.mapPath = null
        Status.mapPos = null
        roadMap = RoadMap(token)
        roadCenter = null
        roadsBusy = false
        gen++
        route = null
        fetching = false
        arrived = false
        stillSince = 0L
        offCount = 0
        lastRouteAttempt = 0L

        if (!running) {
            running = true
            startAsForeground()
            val pm = getSystemService(POWER_SERVICE) as PowerManager
            wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "routenav:nav").apply {
                acquire(6 * 60 * 60 * 1000L)
            }
            ble = BleLink(
                this,
                { s ->
                    Status.ble = s
                    Status.changed()
                },
                {
                    roadCenter = null            // the display may have restarted, so send the roads again
                    sendSettings()
                    sendActiveRoute()
                }
            )
            prefs = getSharedPreferences("routenav", MODE_PRIVATE).also {
                it.registerOnSharedPreferenceChangeListener(prefListener)
            }
            ble?.start()
            startLocation()
            everConnected = false
            linkLostAt = 0L
            handler.postDelayed(linkWatchdog, 5000)
        } else {
            // New destination while already running: send the display a blank route until the new one arrives.
            ble?.sendLive(Pack.clear())
        }
        Status.route = "waiting for GPS"
        Status.log("destination: ${Status.destName.ifBlank { "(no name, coordinates only)" }}  (${"%.5f".format(Locale.US, dest.lat)}, ${"%.5f".format(Locale.US, dest.lon)})")
        return START_NOT_STICKY
    }

    private fun startAsForeground() {
        val nm = getSystemService(NOTIFICATION_SERVICE) as NotificationManager
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, "Navigation", NotificationManager.IMPORTANCE_LOW)
        )
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE
        )
        val stop = PendingIntent.getService(
            this, 1, Intent(this, NavService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE
        )
        val n = Notification.Builder(this, CHANNEL)
            .setContentTitle("RouteNav")
            .setContentText("Sending the route to your display")
            .setSmallIcon(android.R.drawable.ic_menu_directions)
            .setContentIntent(open)
            .setOngoing(true)
            .addAction(
                Notification.Action.Builder(
                    Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel), "Stop", stop
                ).build()
            )
            .build()
        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(
                NOTIF_ID, n,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION or ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
            )
        } else {
            startForeground(NOTIF_ID, n)
        }
    }

    @SuppressLint("MissingPermission")
    private fun startLocation() {
        val m = getSystemService(LOCATION_SERVICE) as LocationManager
        lm = m
        lastGpsFix = 0L

        // Ask every source at once. GPS can take a minute (or never, indoors); the network and fused
        // sources answer in a second or two and are used only until GPS has a fix.
        fun ask(provider: String, ms: Long) {
            try {
                if (m.allProviders.contains(provider)) {
                    m.requestLocationUpdates(provider, ms, 0f, this, Looper.getMainLooper())
                }
            } catch (e: Exception) {
                Status.log("$provider failed: ${e.message}")
            }
        }
        ask(LocationManager.GPS_PROVIDER, 1000L)
        ask(LocationManager.NETWORK_PROVIDER, 2000L)
        if (Build.VERSION.SDK_INT >= 31) ask(LocationManager.FUSED_PROVIDER, 1000L)

        // Best effort: ask the GPS chip to download satellite data and time now (ignored on many phones).
        try {
            m.sendExtraCommand(LocationManager.GPS_PROVIDER, "force_time_injection", null)
            m.sendExtraCommand(LocationManager.GPS_PROVIDER, "force_xtra_injection", null)
        } catch (e: Exception) {
            // not supported on this phone
        }

        // Start from the newest recent location the phone already has, so the route request doesn't wait.
        var best: Location? = null
        val names = ArrayList<String>()
        names.add(LocationManager.GPS_PROVIDER)
        names.add(LocationManager.NETWORK_PROVIDER)
        names.add(LocationManager.PASSIVE_PROVIDER)
        if (Build.VERSION.SDK_INT >= 31) names.add(LocationManager.FUSED_PROVIDER)
        for (name in names) {
            val l = try {
                m.getLastKnownLocation(name)
            } catch (e: Exception) {
                null
            }
            val ageMs = if (l == null) Long.MAX_VALUE else (SystemClock.elapsedRealtimeNanos() - l.elapsedRealtimeNanos) / 1_000_000L
            if (l != null && ageMs < 120_000L && (best == null || l.elapsedRealtimeNanos > best.elapsedRealtimeNanos)) best = l
        }
        if (best != null) {
            Status.log("starting from the phone's last known location")
            onLocationChanged(best)
        }
    }

    // ---------------- GPS fixes ----------------

    override fun onLocationChanged(loc: Location) {
        val cur = LatLon(loc.latitude, loc.longitude)
        val spd = if (loc.hasSpeed()) loc.speed.toDouble() else 0.0

        // A recent real GPS fix beats a network guess, so guesses are ignored while GPS is working.
        val nowMs = SystemClock.elapsedRealtime()
        if (loc.provider == LocationManager.GPS_PROVIDER) lastGpsFix = nowMs
        else if (lastGpsFix != 0L && nowMs - lastGpsFix < 8000L) return

        // Approximate position (network, or GPS still settling): enough to plan the route and fetch roads,
        // not enough to draw your position or judge turns.
        val coarse = !loc.hasAccuracy() || loc.accuracy > 100f
        if (coarse) {
            Status.gps = "approx %.5f, %.5f  +-%d m  (waiting for a GPS fix)".format(
                Locale.US, cur.lat, cur.lon, loc.accuracy.roundToInt()
            )
            maybeRefreshRoads(cur)
            if (route == null) maybeRequestRoute(cur, true)
            Status.changed()
            return
        }

        // Heading: the GPS bearing when moving, else the direction we last moved in.
        var hdg: Double? = if (loc.hasBearing() && spd > 1.0) loc.bearing.toDouble() else null
        val a = anchor
        if (a == null) {
            anchor = cur
        } else if (Geo.haversine(a, cur) > 5.0) {
            if (hdg == null) hdg = Geo.bearing(a, cur)
            anchor = cur
        }
        val h = hdg ?: lastHdg
        lastHdg = h

        Status.gps = "%.5f, %.5f  +-%d m  %d km/h".format(
            Locale.US, cur.lat, cur.lon, loc.accuracy.roundToInt(), (spd * 3.6).roundToInt()
        )
        ble?.sendLive(Pack.pose(cur, h, spd))
        Status.mapPos = cur
        maybeRefreshRoads(cur)

        // Arrival by position, even when the route does not end exactly where you stopped (parked beside the pin,
        // on a side road, or the pin is inside a building): near the destination and standing still.
        if (!arrived) {
            val toDest = Geo.haversine(cur, dest)
            if (toDest < ARRIVE_M) {
                markArrived("at the destination")
            } else if (toDest < NEAR_DEST_M && spd < 1.0) {
                if (stillSince == 0L) stillSince = nowMs
                else if (nowMs - stillSince >= NEAR_STILL_MS) markArrived("stopped near the destination")
            } else {
                stillSince = 0L
            }
            if (arrived) {
                Status.changed()
                return
            }
        }

        // The route was planned from an approximate start: plan it again now that the position is accurate.
        if (routeFromCoarse && !fetching && !arrived) {
            Status.log("accurate position found, refreshing the route")
            requestRoute(cur, false)
        }

        val r = route
        if (r == null) {
            maybeRequestRoute(cur, false)
            Status.changed()
            return
        }

        val s = snap(r, cur)
        val along = r.cum[s.i] + s.t * (r.cum[s.i + 1] - r.cum[s.i])
        Status.off = "${s.dist.roundToInt()} m"

        offCount = if (s.dist > OFF_ROUTE_M) offCount + 1 else 0
        if (offCount >= OFF_ROUTE_FIXES) maybeRequestRoute(cur, false)

        // The next turn is the first maneuver whose spot on the route is still ahead of us.
        if (r.steps.size >= 2) {
            var si = 1
            while (si < r.steps.size - 1 && r.stepIdx[si] <= s.i) si++
            val st = r.steps[si]
            val code = Pack.maneuverCode(st)
            val dist = (r.cum[r.stepIdx[si]] - along).coerceAtLeast(0.0)
            Status.next = "${Pack.turnName(code)} in ${dist.roundToInt()} m  ${st.name}"
            ble?.sendLive(Pack.nav(code, dist, st.name))
        }

        val remaining = r.cum[r.cum.size - 1] - along
        if (remaining < ARRIVE_M) markArrived("end of route")
        Status.changed()
    }

    // Older Android versions call these, so they must exist.
    override fun onProviderEnabled(provider: String) {
        Status.log("GPS on")
    }

    override fun onProviderDisabled(provider: String) {
        Status.log("GPS is off - turn on location")
    }

    @Deprecated("Deprecated in Java")
    override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {
    }

    private fun snap(r: ActiveRoute, cur: LatLon): Snap {
        val n = r.full.size
        var best = Snap(r.last.coerceIn(0, n - 2), Double.MAX_VALUE, 0.0)
        var lo = (r.last - 10).coerceAtLeast(0)
        var hi = (r.last + 200).coerceAtMost(n - 2)
        for (pass in 0..1) {
            for (i in lo..hi) {
                val hit = Geo.toSegment(cur, r.full[i], r.full[i + 1])
                if (hit.dist < best.dist) best = Snap(i, hit.dist, hit.t)
            }
            if (best.dist < 60.0 || pass == 1) break
            lo = 0
            hi = n - 2          // nothing close nearby: look at the whole route
        }
        r.last = best.i
        return best
    }

    /** Uploads the route, with traffic colours if the option is on. */
    private fun sendActiveRoute() {
        val r = route ?: return
        val on = prefs?.getBoolean("traffic", true) ?: true
        ble?.sendRoute(r.sent, if (on) r.cong else null)
    }

    private fun sendSettings() {
        val p = prefs ?: return
        ble?.sendControl(Pack.settings(
            p.getInt("style", 0), p.getInt("tiltLevel", 0), p.getBoolean("tiles", false),
            p.getBoolean("rpmRing", false), p.getBoolean("rpmFull", false)
        ))
    }

    // ---------------- background roads ----------------

    private fun maybeRefreshRoads(cur: LatLon) {
        val link = ble ?: return
        val rm = roadMap ?: return
        if (roadsBusy || !link.ready || token.isEmpty()) return
        val now = SystemClock.elapsedRealtime()
        if (now < roadNextTry) return
        val c = roadCenter
        if (c != null && Geo.haversine(c, cur) < ROAD_REFRESH_M) return
        roadsBusy = true
        val g = gen
        val payload = link.maxPayload
        val withTiles = prefs?.getBoolean("tiles", false) ?: false
        roadExec.execute {
            try {
                val res = rm.build(cur, payload, withTiles)
                handler.post {
                    roadsBusy = false
                    if (g != gen) return@post
                    ble?.sendBackground(res.packets)
                    roadCenter = cur
                    roadNextTry = SystemClock.elapsedRealtime() + 3000L
                    Status.log("roads: ${res.lines} lines, ${res.points} points")
                    if (withTiles) Status.log(res.info)
                    Status.changed()
                }
            } catch (e: Exception) {
                handler.post {
                    roadsBusy = false
                    roadNextTry = SystemClock.elapsedRealtime() + 30000L
                    Status.log("roads failed: ${e.message}")
                    Status.changed()
                }
            }
        }
    }

    // ---------------- routing ----------------

    private fun maybeRequestRoute(cur: LatLon, coarse: Boolean) {
        if (fetching || arrived) return
        val now = SystemClock.elapsedRealtime()
        if (now - lastRouteAttempt < REROUTE_MIN_MS) return
        requestRoute(cur, coarse)
    }

    private fun requestRoute(from: LatLon, coarse: Boolean) {
        fetching = true
        routeFromCoarse = coarse
        lastRouteAttempt = SystemClock.elapsedRealtime()
        val g = gen
        val d = dest
        val tk = token
        val isReroute = route != null
        Status.route = if (isReroute) "rerouting..." else "requesting..."
        if (isReroute) Status.log("off route, rerouting")
        Status.changed()
        exec.execute {
            try {
                val rd = Router.fetch(from, d, tk)
                handler.post { if (g == gen) applyRoute(rd) }
            } catch (e: Exception) {
                handler.post {
                    if (g == gen) {
                        fetching = false
                        Status.route = "route failed"
                        Status.log("route failed: ${e.message}")
                        Status.changed()
                    }
                }
            }
        }
    }

    private fun applyRoute(rd: RouteData) {
        fetching = false
        val full = rd.full

        val cum = DoubleArray(full.size)
        for (i in 1 until full.size) cum[i] = cum[i - 1] + Geo.haversine(full[i - 1], full[i])

        // For every maneuver, find where it sits along the route (searching forward only).
        val stepIdx = IntArray(rd.steps.size)
        var from = 0
        for (si in rd.steps.indices) {
            var best = Double.MAX_VALUE
            var bi = from
            for (i in from until full.size) {
                val d = Geo.haversine(full[i], rd.steps[si].loc)
                if (d < best) {
                    best = d
                    bi = i
                }
            }
            stepIdx[si] = bi
            from = bi
        }

        // Keep every point where the traffic level changes, so a jam is drawn only where it really is.
        val lv = if (rd.cong.size == full.size - 1) Geo.smoothLevels(full, rd.cong) else IntArray(0)
        var sent = Geo.simplifyToMax(full, MAX_SENT_POINTS, if (lv.isEmpty()) null else Geo.changePoints(lv, full.size))
        if (sent.size > MAX_SENT_POINTS) sent = Geo.simplifyToMax(full, MAX_SENT_POINTS)   // too many changes: drop the traffic detail
        val cong = if (lv.isEmpty()) ByteArray(0) else Geo.segmentLevels(full, sent, lv)
        route = ActiveRoute(full, cum, rd.steps, stepIdx, sent, cong)
        Status.mapCong = lv
        Status.mapPath = full
        offCount = 0
        Status.route = "${full.size} points (${sent.size} sent), ${(cum[cum.size - 1] / 1000.0).let { "%.1f".format(Locale.US, it) }} km"
        Status.log("route ready: ${rd.steps.size} steps")
        Status.log(rd.info)
        Status.log("traffic sent to the display: ${cong.count { it.toInt() >= 2 }} jam segments (${if (prefs?.getBoolean("traffic", true) ?: true) "switch on" else "switch OFF"})")
        sendActiveRoute()
        Status.changed()
    }

    override fun onDestroy() {
        running = false
        try {
            lm?.removeUpdates(this)
        } catch (e: Exception) {
            // ignore
        }
        prefs?.unregisterOnSharedPreferenceChangeListener(prefListener)
        prefs = null
        ble?.stop()
        ble = null
        handler.removeCallbacksAndMessages(null)
        exec.shutdownNow()
        roadExec.shutdownNow()
        try {
            wake?.let { if (it.isHeld) it.release() }
        } catch (e: Exception) {
            // ignore
        }
        Status.mapPath = null
        Status.mapPos = null
        Status.mapDest = null
        Status.route = "-"
        Status.next = "-"
        Status.off = "-"
        Status.gps = "-"
        Status.log("stopped")
        super.onDestroy()
    }
}