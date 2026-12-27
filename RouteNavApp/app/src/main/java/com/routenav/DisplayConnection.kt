package com.routenav

import android.content.Context
import android.content.SharedPreferences

/**
 * Connects to the ESP32 without starting navigation, so the display options (style, tilt, RPM ring,
 * full RPM dial) can be changed and the RPM gauge used on its own.
 * Only one of this and NavService may hold the connection: the display accepts a single phone.
 */
object DisplayConnection {
    private var link: BleLink? = null
    private var prefs: SharedPreferences? = null

    val active: Boolean get() = link != null

    // Must stay a field: SharedPreferences only keeps a weak reference to its listeners.
    private val prefListener = SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
        if (key == "style" || key == "tiltLevel" || key == "tiles" || key == "rpmRing" || key == "rpmFull") send()
    }

    fun connect(ctx: Context) {
        if (link != null) return
        val app = ctx.applicationContext
        prefs = app.getSharedPreferences("routenav", Context.MODE_PRIVATE).also {
            it.registerOnSharedPreferenceChangeListener(prefListener)
        }
        link = BleLink(
            app,
            { s ->
                Status.ble = s
                Status.changed()
            },
            { send() }                       // connected: push the current options
        )
        link?.start()
        Status.log("connecting to the display (no navigation)")
    }

    fun disconnect() {
        if (link == null) return
        prefs?.unregisterOnSharedPreferenceChangeListener(prefListener)
        prefs = null
        link?.stop()
        link = null
        Status.log("display disconnected")
    }

    private fun send() {
        val p = prefs ?: return
        link?.sendControl(
            Pack.settings(
                p.getInt("style", 0), p.getInt("tiltLevel", 0), p.getBoolean("tiles", false),
                p.getBoolean("rpmRing", false), p.getBoolean("rpmFull", false)
            )
        )
    }
}
