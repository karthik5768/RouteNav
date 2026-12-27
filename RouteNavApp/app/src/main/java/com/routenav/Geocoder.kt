package com.routenav

import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import org.json.JSONObject

class Place(val name: String, val detail: String, val loc: LatLon) {
    /** Text shown in the destination box after picking. */
    val label: String get() = if (detail.isBlank() || detail.startsWith(name)) detail.ifBlank { name } else "$name, $detail"
}

/** Place search with suggestions, using the Mapbox Geocoding API (v6) and the same token as routing. */
object Geocoder {
    /** Blocking call: run it on a background thread. Returns up to [limit] places, nearest first if [near] is known. */
    fun search(query: String, token: String, near: LatLon?, limit: Int = 6): List<Place> {
        val q = query.trim()
        if (q.length < 2 || token.isBlank()) return emptyList()
        val sb = StringBuilder("https://api.mapbox.com/search/geocode/v6/forward?q=")
        sb.append(URLEncoder.encode(q, "UTF-8"))
        sb.append("&autocomplete=true&limit=").append(limit)
        if (near != null) sb.append("&proximity=").append(near.lon).append(',').append(near.lat)
        sb.append("&access_token=").append(URLEncoder.encode(token, "UTF-8"))
        val conn = URL(sb.toString()).openConnection() as HttpURLConnection
        conn.connectTimeout = 8000
        conn.readTimeout = 8000
        val body: String = try {
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            stream.bufferedReader().use { it.readText() }
        } finally {
            conn.disconnect()
        }
        return parse(body)
    }

    fun parse(body: String): List<Place> {
        val feats = JSONObject(body).optJSONArray("features") ?: return emptyList()
        val out = ArrayList<Place>()
        for (i in 0 until feats.length()) {
            val f = feats.getJSONObject(i)
            val p = f.optJSONObject("properties") ?: continue
            val name = p.optString("name_preferred", "").ifBlank { p.optString("name", "") }
            val detail = p.optString("place_formatted", "").ifBlank { p.optString("full_address", "") }
            var lat = Double.NaN
            var lon = Double.NaN
            val c = p.optJSONObject("coordinates")
            if (c != null) {
                lat = c.optDouble("latitude", Double.NaN)
                lon = c.optDouble("longitude", Double.NaN)
            }
            if (lat.isNaN() || lon.isNaN()) {
                val g = f.optJSONObject("geometry")?.optJSONArray("coordinates") ?: continue
                lon = g.optDouble(0, Double.NaN)
                lat = g.optDouble(1, Double.NaN)
            }
            if (lat.isNaN() || lon.isNaN() || name.isBlank()) continue
            out.add(Place(name, detail, LatLon(lat, lon)))
        }
        return out
    }
}
