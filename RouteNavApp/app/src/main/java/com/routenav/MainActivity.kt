package com.routenav

import android.Manifest
import androidx.activity.ComponentActivity
import android.content.Intent
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import java.util.Locale

class MainActivity : ComponentActivity() {

    private lateinit var tokenEt: EditText
    private lateinit var destEt: EditText
    private lateinit var stBle: TextView
    private lateinit var stGps: TextView
    private lateinit var stRoute: TextView
    private lateinit var stNext: TextView
    private lateinit var stOff: TextView
    private lateinit var logTv: TextView

    private lateinit var connectBtn: Button
    private lateinit var suggestBox: LinearLayout
    private lateinit var routeView: RouteMapView
    private var pendingName: String = ""
    private var previewPath: List<LatLon> = emptyList()      // route fetched by "Preview route"
    private var previewCong: IntArray = IntArray(0)
    private var previewFrom: LatLon? = null
    private var previewDest: LatLon? = null
    private var previewTitle: String = ""
    private val ui = Handler(Looper.getMainLooper())
    private var searchSeq = 0                 // drops answers that arrive after you typed something newer
    private var searchRunnable: Runnable? = null
    private var chosen: Place? = null         // the suggestion you tapped (its coordinates are used on Start)
    private var settingText = false           // true while the app itself fills the box
    private var pendingDest: LatLon? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val density = resources.displayMetrics.density
        fun dp(v: Int): Int = (v * density).toInt()
        val prefs = getSharedPreferences("routenav", MODE_PRIVATE)

        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(16), dp(16), dp(16))
        }
        fun label(text: String): TextView = TextView(this).apply {
            this.text = text
            textSize = 13f
            alpha = 0.7f
            setPadding(0, dp(12), 0, dp(2))
        }
        fun line(): TextView = TextView(this).apply {
            textSize = 15f
            setPadding(0, dp(3), 0, dp(3))
        }

        col.addView(TextView(this).apply {
            text = "RouteNav"
            textSize = 22f
        })

        col.addView(label("Mapbox access token (public, starts with pk.)"))
        tokenEt = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
            setText(prefs.getString("token", ""))
            hint = "pk...."
        }
        col.addView(tokenEt)

        col.addView(label("Destination: search a place, or paste coordinates / a Google Maps link"))
        destEt = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE
            setText(prefs.getString("dest", ""))
            hint = "Search, e.g. Shaniwar Wada Pune"
        }
        col.addView(destEt)
        suggestBox = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        col.addView(suggestBox)
        destEt.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, st: Int, c: Int, a: Int) {}
            override fun onTextChanged(s: CharSequence?, st: Int, b: Int, c: Int) {}
            override fun afterTextChanged(s: Editable?) {
                if (settingText) return
                chosen = null
                scheduleSearch(s?.toString() ?: "")
            }
        })
        col.addView(TextView(this).apply {
            text = "Tip: in Google Maps open a place, tap Share, and choose RouteNav."
            textSize = 12f
            alpha = 0.7f
        })

        val buttons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btnLp = { LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f) }
        buttons.addView(Button(this).apply {
            text = "Start"
            setOnClickListener { onStartClicked() }
        }, btnLp())
        buttons.addView(Button(this).apply {
            text = "Stop"
            setOnClickListener { stopNav() }
        }, btnLp())
        connectBtn = Button(this).apply {
            text = "Connect"
            setOnClickListener { onConnectClicked() }
        }
        buttons.addView(connectBtn, btnLp())
        col.addView(buttons)
        col.addView(Button(this).apply {
            text = "Preview route on map"
            setOnClickListener { onPreviewClicked() }
        })
        routeView = RouteMapView(this)
        col.addView(routeView, LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, (300 * resources.displayMetrics.density).toInt()
        ).apply { topMargin = (6 * resources.displayMetrics.density).toInt() })

        col.addView(label("Display"))
        fun option(title: String, key: String, def: Boolean = false): Switch = Switch(this).apply {
            text = title
            textSize = 15f
            isChecked = prefs.getBoolean(key, def)
            setPadding(0, dp(6), 0, dp(6))
            // The running service watches these settings and sends the change to the display straight away.
            setOnCheckedChangeListener { _, on -> prefs.edit().putBoolean(key, on).apply() }
        }
        val styleGroup = RadioGroup(this).apply { orientation = RadioGroup.HORIZONTAL }
        val styleNames = listOf("Dark", "Light", "GTA", "Radar")
        for ((i, name) in styleNames.withIndex()) {
            styleGroup.addView(RadioButton(this).apply {
                id = 100 + i
                text = name
            })
        }
        styleGroup.check(100 + prefs.getInt("style", 0).coerceIn(0, 3))
        styleGroup.setOnCheckedChangeListener { _, id -> prefs.edit().putInt("style", id - 100).apply() }
        col.addView(styleGroup)
        col.addView(option("Background tiles (parks, water, buildings)", "tiles"))
        col.addView(option("Traffic colours on the route", "traffic", true))
        col.addView(option("RPM ring on the map (RPM is read by the display itself)", "rpmRing"))
        col.addView(option("Full RPM dial (shows the next turn inside it)", "rpmFull"))
        val tiltLabel = TextView(this).apply { setPadding(0, dp(8), 0, 0) }
        val tiltBar = SeekBar(this).apply {
            max = 100
            progress = prefs.getInt("tiltLevel", 0).coerceIn(0, 100)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, value: Int, fromUser: Boolean) {
                    tiltLabel.text = if (value == 0) "Tilt: off (flat top-down view)" else "Tilt: $value%  (more road ahead)"
                    if (fromUser) prefs.edit().putInt("tiltLevel", value).apply()
                }

                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        }
        tiltLabel.text = if (tiltBar.progress == 0) "Tilt: off (flat top-down view)" else "Tilt: ${tiltBar.progress}%  (more road ahead)"
        col.addView(tiltLabel)
        col.addView(tiltBar)

        col.addView(label("Status"))
        stBle = line()
        stGps = line()
        stRoute = line()
        stNext = line()
        stOff = line()
        col.addView(stBle)
        col.addView(stGps)
        col.addView(stRoute)
        col.addView(stNext)
        col.addView(stOff)

        col.addView(label("Log"))
        logTv = TextView(this).apply {
            textSize = 11f
            typeface = android.graphics.Typeface.MONOSPACE
            setTextIsSelectable(true)
        }
        col.addView(logTv)

        setContentView(ScrollView(this).apply { addView(col) })
        handleIntent(intent)
        if (savedInstanceState == null && checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.ACCESS_FINE_LOCATION), 8)   // so the GPS can warm up before Start
        }
    }

    override fun onNewIntent(intent: Intent?) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleIntent(intent)
    }

    override fun onStart() {
        super.onStart()
        routeView.onHostStart()
    }

    override fun onStop() {
        routeView.onHostStop()
        super.onStop()
    }

    override fun onDestroy() {
        routeView.onHostDestroy()
        super.onDestroy()
    }

    override fun onResume() {
        super.onResume()
        Status.listener = { refresh() }
        refresh()
        startWarmup()
    }

    override fun onPause() {
        Status.listener = null
        stopWarmup()
        super.onPause()
    }

    // ---------------- GPS warm-up ----------------
    // A cold GPS can take a minute to find satellites. Listening while this screen is open means the
    // fix is usually ready by the time you tap Start. It stops when the screen closes.

    private var warmLm: LocationManager? = null
    private val warmListener = object : LocationListener {
        override fun onLocationChanged(loc: Location) {
            if (!NavService.running) {
                Status.gps = "ready: +-${Math.round(loc.accuracy)} m  (GPS warm-up)"
                Status.changed()
            }
        }

        override fun onProviderEnabled(provider: String) {}
        override fun onProviderDisabled(provider: String) {}

        @Deprecated("Deprecated in Java")
        override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}
    }

    @android.annotation.SuppressLint("MissingPermission")
    private fun startWarmup() {
        if (NavService.running || warmLm != null) return
        if (checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) return
        val m = getSystemService(LOCATION_SERVICE) as LocationManager
        try {
            if (!m.isProviderEnabled(LocationManager.GPS_PROVIDER)) return
            m.requestLocationUpdates(LocationManager.GPS_PROVIDER, 1000L, 0f, warmListener)
            warmLm = m
            Status.gps = "warming up GPS..."
            Status.changed()
        } catch (e: Exception) {
            // no GPS available; Start will report it
        }
    }

    private fun stopWarmup() {
        try {
            warmLm?.removeUpdates(warmListener)
        } catch (e: Exception) {
            // ignore
        }
        warmLm = null
    }

    private fun refresh() {
        connectBtn.text = if (DisplayConnection.active && !NavService.running) "Disconnect" else "Connect"
        stBle.text = "ESP32: ${Status.ble}"
        stGps.text = "GPS: ${Status.gps}"
        stRoute.text = "Route: ${Status.route}"
        stNext.text = "Next: ${Status.next}"
        stOff.text = "Off route by: ${Status.off}"
        logTv.text = Status.logText()
        routeView.setToken(tokenEt.text.toString().trim())
        val live = Status.mapPath
        if (NavService.running && live != null) {
            val km = live.zipWithNext { a, b -> Geo.haversine(a, b) }.sum() / 1000.0
            routeView.show(live, Status.mapCong, Status.mapPos, Status.mapDest,
                "${Status.destName.ifBlank { "Destination" }}  %.1f km".format(Locale.US, km))
        } else {
            routeView.show(previewPath, previewCong, previewFrom, previewDest, previewTitle)
        }
    }

    private fun toast(msg: String) {
        Toast.makeText(this, msg, Toast.LENGTH_LONG).show()
    }

    // ---------------- shared places ----------------

    private fun handleIntent(i: Intent?) {
        if (i == null) return
        val text: String? = when (i.action) {
            Intent.ACTION_SEND -> i.getStringExtra(Intent.EXTRA_TEXT)
            Intent.ACTION_VIEW -> i.dataString
            else -> null
        }
        if (text.isNullOrBlank()) return
        settingText = true                    // do not start a search for a pasted link
        destEt.setText(text.trim())
        settingText = false
        chosen = null
        clearSuggestions()
        toast("Destination filled in. Tap Start.")
    }

    // ---------------- destination search ----------------

    private fun lastKnownPosition(): LatLon? {
        if (checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) return null
        val m = getSystemService(LOCATION_SERVICE) as LocationManager
        var best: Location? = null
        for (p in listOf(LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER, LocationManager.PASSIVE_PROVIDER)) {
            try {
                val l = m.getLastKnownLocation(p) ?: continue
                if (best == null || l.time > best.time) best = l
            } catch (e: Exception) {
                // provider not available
            }
        }
        return best?.let { LatLon(it.latitude, it.longitude) }
    }

    private fun clearSuggestions() {
        suggestBox.removeAllViews()
    }

    private fun scheduleSearch(text: String) {
        searchRunnable?.let { ui.removeCallbacks(it) }
        val q = text.trim()
        searchSeq++
        val my = searchSeq
        // Coordinates, links and very short text are not searched.
        if (q.length < 3 || q.startsWith("http") || DestParser.parse(q) != null || tokenEt.text.isBlank()) {
            clearSuggestions()
            return
        }
        val r = Runnable {
            val token = tokenEt.text.toString().trim()
            val near = lastKnownPosition()
            Thread {
                val res: List<Place> = try {
                    Geocoder.search(q, token, near)
                } catch (e: Exception) {
                    emptyList()
                }
                runOnUiThread { if (my == searchSeq) showSuggestions(res) }
            }.start()
        }
        searchRunnable = r
        ui.postDelayed(r, 300)              // wait for a pause in typing
    }

    private fun showSuggestions(list: List<Place>) {
        suggestBox.removeAllViews()
        val density = resources.displayMetrics.density
        for (pl in list) {
            suggestBox.addView(TextView(this).apply {
                text = if (pl.detail.isBlank()) pl.name else "${pl.name}\n${pl.detail}"
                textSize = 14f
                setPadding((8 * density).toInt(), (8 * density).toInt(), (8 * density).toInt(), (8 * density).toInt())
                setBackgroundColor(0x1F808080)
                setOnClickListener {
                    chosen = pl
                    settingText = true
                    destEt.setText(pl.label)
                    destEt.setSelection(destEt.text.length)
                    settingText = false
                    searchSeq++                  // ignore any search still in flight
                    clearSuggestions()
                }
            }, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                topMargin = (2 * density).toInt()
            })
        }
    }

    // ---------------- start / stop ----------------

    private fun onStartClicked() {
        val token = tokenEt.text.toString().trim()
        val text = destEt.text.toString().trim()
        if (token.isEmpty()) {
            toast("Enter your Mapbox token first")
            return
        }
        getSharedPreferences("routenav", MODE_PRIVATE).edit()
            .putString("token", token)
            .putString("dest", text)
            .apply()
        toast("Reading destination...")
        val pick = chosen
        val near = lastKnownPosition()
        Thread {
            val r: Pair<LatLon, String?>? = try {
                resolveDestination(token, text, pick, near)
            } catch (e: Exception) {
                null
            }
            runOnUiThread {
                if (r == null) {
                    toast("Could not find that place. Try another search, or use: latitude, longitude")
                } else {
                    pendingDest = r.first
                    pendingName = r.second ?: ""
                    ensurePermissionsThenLaunch()
                }
            }
        }.start()
    }

    /** Blocking: coordinates plus a place name if known (a picked suggestion, a shared link, or a name search). */
    private fun resolveDestination(token: String, text: String, pick: Place?, near: LatLon?): Pair<LatLon, String?>? {
        if (pick != null && text == pick.label) return Pair(pick.loc, pick.label)
        val r = DestParser.resolveFull(text)                      // coordinates, or a shared / short Google Maps link
        if (r.loc != null) return Pair(r.loc, r.name)
        // No coordinates found: search for the place by name (typed text, or the name in the shared text), best match.
        val q = r.name ?: text.takeIf { !it.contains("http") } ?: return null
        val p = Geocoder.search(q, token, near, 1).firstOrNull() ?: return null
        return Pair(p.loc, p.label)
    }

    /** Fetches the route (one Directions request) and draws it in the app, without starting navigation. */
    private fun onPreviewClicked() {
        val token = tokenEt.text.toString().trim()
        val text = destEt.text.toString().trim()
        if (token.isEmpty()) { toast("Enter your Mapbox token first"); return }
        if (text.isEmpty()) { toast("Enter a destination first"); return }
        if (NavService.running) { toast("Navigation is running: the map above shows the live route"); return }
        val pick = chosen
        val near = lastKnownPosition()
        if (near == null) { toast("No position yet. Wait for a GPS fix (or open Maps once) and try again"); return }
        toast("Fetching the route...")
        Thread {
            try {
                val r = resolveDestination(token, text, pick, near)
                if (r == null) {
                    runOnUiThread { toast("Could not find that place") }
                    return@Thread
                }
                val rd = Router.fetch(near, r.first, token)
                val km = rd.full.zipWithNext { a, b -> Geo.haversine(a, b) }.sum() / 1000.0
                val lv = if (rd.cong.size == rd.full.size - 1) Geo.smoothLevels(rd.full, rd.cong) else IntArray(0)
                Status.log("preview: ${r.second ?: "(no name)"}  %.1f km".format(Locale.US, km))
                Status.log(rd.info)
                runOnUiThread {
                    previewPath = rd.full
                    previewCong = lv
                    previewFrom = near
                    previewDest = r.first
                    previewTitle = "${r.second ?: "Destination"}  %.1f km".format(Locale.US, km)
                    refresh()
                }
            } catch (e: Exception) {
                runOnUiThread { toast("Preview failed: ${e.message}") }
            }
        }.start()
    }

    private fun neededPermissions(): List<String> {
        val l = ArrayList<String>()
        l.add(Manifest.permission.ACCESS_FINE_LOCATION)
        if (Build.VERSION.SDK_INT >= 31) {
            l.add(Manifest.permission.BLUETOOTH_SCAN)
            l.add(Manifest.permission.BLUETOOTH_CONNECT)
        }
        if (Build.VERSION.SDK_INT >= 33) l.add(Manifest.permission.POST_NOTIFICATIONS)
        return l
    }

    private fun missingPermissions(): List<String> =
        neededPermissions().filter { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }

    private fun ensurePermissionsThenLaunch() {
        val missing = missingPermissions()
        if (missing.isNotEmpty()) {
            requestPermissions(missing.toTypedArray(), 7)
            return
        }
        launchService()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 9) {
            if (missingPermissions().none { it != Manifest.permission.POST_NOTIFICATIONS }) onConnectClicked()
            else toast("Bluetooth and Location permission are needed to connect")
            return
        }
        if (requestCode != 7) return
        // Notifications are optional; location and Bluetooth are not.
        val blocking = missingPermissions().filter { it != Manifest.permission.POST_NOTIFICATIONS }
        if (blocking.isEmpty()) {
            launchService()
        } else {
            toast("Location and Bluetooth permission are needed")
        }
    }

    // ---------------- connect without navigating ----------------

    private fun onConnectClicked() {
        if (NavService.running) {
            toast("Navigation is running and already holds the ESP32 connection. Tap Stop first.")
            return
        }
        if (DisplayConnection.active) {
            DisplayConnection.disconnect()
            refresh()
            return
        }
        val missing = missingPermissions().filter { it != Manifest.permission.POST_NOTIFICATIONS }
        if (missing.isNotEmpty()) {
            requestPermissions(missing.toTypedArray(), 9)
            return
        }
        DisplayConnection.connect(this)
        toast("Connecting to the ESP32. Switch RPM modes below.")
        refresh()
    }

    private fun launchService() {
        val d = pendingDest ?: return
        DisplayConnection.disconnect()      // the service opens its own connection; the display takes only one phone
        stopWarmup()                // the service takes over the GPS
        val lmgr = getSystemService(LOCATION_SERVICE) as LocationManager
        if (!lmgr.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
            toast("Turn on Location (GPS) in your phone settings")
        }
        val i = Intent(this, NavService::class.java)
            .setAction(NavService.ACTION_START)
            .putExtra(NavService.EX_LAT, d.lat)
            .putExtra(NavService.EX_LON, d.lon)
            .putExtra(NavService.EX_TOKEN, tokenEt.text.toString().trim())
            .putExtra(NavService.EX_NAME, pendingName)
        startForegroundService(i)
        toast("Started. You can leave this screen.")
    }

    private fun stopNav() {
        startService(Intent(this, NavService::class.java).setAction(NavService.ACTION_STOP))
    }
}