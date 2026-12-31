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

    // The live route for the map on the main screen (written by the service).
    @Volatile var destName: String = ""
    @Volatile var mapPath: List<LatLon>? = null
    @Volatile var mapCong: IntArray = IntArray(0)
    @Volatile var mapPos: LatLon? = null
    @Volatile var mapDest: LatLon? = null

    @Volatile var listener: (() -> Unit)? = null

    private val lines = ArrayList<String>()
    private val main = Handler(Looper.getMainLooper())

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

    fun changed() {
        main.post { listener?.invoke() }
    }
}