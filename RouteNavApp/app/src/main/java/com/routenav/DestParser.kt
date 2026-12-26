package com.routenav

import java.net.HttpURLConnection
import java.net.URL
import java.net.URLDecoder

/** Turns what the user typed or shared into a coordinate. */
object DestParser {
    private const val NUM = "-?\\d+(?:\\.\\d+)?"

    // Tried in this order. Google's "!3d..!4d.." is the pin itself, "@lat,lon" is just the map view.
    private val patterns = listOf(
        Regex("!3d($NUM)!4d($NUM)"),
        Regex("[?&](?:q|ll|query|destination)=($NUM),\\s*($NUM)"),
        Regex("@($NUM),($NUM)"),
        Regex("geo:($NUM),($NUM)"),
        Regex("^\\s*($NUM)\\s*[,\\s]\\s*($NUM)\\s*$")
    )

    fun parse(raw: String): LatLon? {
        val text = try {
            URLDecoder.decode(raw, "UTF-8")
        } catch (e: Exception) {
            raw
        }
        for (p in patterns) {
            val m = p.find(text) ?: continue
            val lat = m.groupValues[1].toDoubleOrNull() ?: continue
            val lon = m.groupValues[2].toDoubleOrNull() ?: continue
            if (lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) continue
            if (lat == 0.0 && lon == 0.0) continue
            return LatLon(lat, lon)
        }
        return null
    }

    /**
     * Like [parse], but also follows short links (for example from Google Maps' Share button).
     * Blocking: run it on a background thread.
     */
    fun resolve(text: String): LatLon? {
        val direct = parse(text)
        if (direct != null) return direct
        var url = Regex("https?://\\S+").find(text)?.value ?: return null
        for (hop in 0 until 6) {
            val c = URL(url).openConnection() as HttpURLConnection
            c.instanceFollowRedirects = false
            c.connectTimeout = 8000
            c.readTimeout = 8000
            c.setRequestProperty("User-Agent", "Mozilla/5.0 (Linux; Android 13) RouteNav")
            val loc: String? = try {
                c.responseCode
                c.getHeaderField("Location")
            } finally {
                c.disconnect()
            }
            if (loc == null) return null
            url = if (loc.startsWith("http")) loc else URL(URL(url), loc).toString()
            val hit = parse(url)
            if (hit != null) return hit
        }
        return null
    }
}
