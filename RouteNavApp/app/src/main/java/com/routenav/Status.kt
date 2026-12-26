package com.routenav

import android.os.Handler
import android.os.Looper
import android.util.Log

/** What the service tells the screen. The service writes, the activity reads. */
object Status {
    @Volatile var ble: String = "-"
    @Volatile var gps: String = "-"
    @Volatile var route: String = "-"
    @Volatile var next: String = "-"
    @Volatile var off: String = "-"

    // Structured UI fields for the dashboard
    @Volatile var speedKmh: Int? = null
    @Volatile var accuracyM: Int? = null
    @Volatile var coords: String = ""
    @Volatile var routeKm: Double? = null
    @Volatile var routeFullPts: Int? = null
    @Volatile var routeSentPts: Int? = null
    @Volatile var turnCode: Int? = null
    @Volatile var turnDistM: Double? = null
    @Volatile var turnRoad: String = ""
    @Volatile var offRouteM: Int? = null
    @Volatile var arrived: Boolean = false
    @Volatile var sessionCredits: Int = 0

    @Volatile var listener: (() -> Unit)? = null

    private val lines = ArrayList<String>()
    private val main = Handler(Looper.getMainLooper())
    private val creditLock = Any()

    fun recordRouteRequest() {
        synchronized(creditLock) { sessionCredits++ }
        changed()
    }

    fun log(msg: String) {
        Log.d("RouteNav", msg)
        synchronized(lines) {
            val t = java.text.SimpleDateFormat("HH:mm:ss", java.util.Locale.US).format(java.util.Date())
            lines.add("$t  $msg")
            while (lines.size > 60) lines.removeAt(0)
        }
        changed()
    }

    fun logText(): String = synchronized(lines) { lines.joinToString("\n") }

    fun logCount(): Int = synchronized(lines) { lines.size }

    fun latestLog(): String = synchronized(lines) { lines.lastOrNull() ?: "" }

    fun resetTelemetry() {
        speedKmh = null
        accuracyM = null
        coords = ""
        routeKm = null
        routeFullPts = null
        routeSentPts = null
        turnCode = null
        turnDistM = null
        turnRoad = ""
        offRouteM = null
        arrived = false
    }

    fun changed() {
        main.post { listener?.invoke() }
    }
}
