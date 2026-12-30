package com.routenav

import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import org.json.JSONObject

class Step(val type: String, val modifier: String, val name: String, val loc: LatLon)

/** cong[i] = traffic level of the segment full[i] -> full[i+1]: 0 unknown, 1 low, 2 moderate, 3 heavy, 4 severe (empty if not available). */
class RouteData(val full: List<LatLon>, val steps: List<Step>, val cong: IntArray = IntArray(0), val info: String = "")

/** Talks to the Mapbox Directions API. Swap this file to use another routing provider. */
object Router {
    /** Blocking call: run it on a background thread. */
    fun fetch(from: LatLon, to: LatLon, token: String): RouteData {
        if (token.isBlank()) throw IllegalStateException("no Mapbox token")
        val url = "https://api.mapbox.com/directions/v5/mapbox/driving-traffic/" +
                "${from.lon},${from.lat};${to.lon},${to.lat}" +
                "?geometries=geojson&overview=full&steps=true&annotations=congestion&access_token=" +
                URLEncoder.encode(token, "UTF-8")
        val conn = URL(url).openConnection() as HttpURLConnection
        conn.connectTimeout = 10000
        conn.readTimeout = 20000
        val body: String = try {
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            stream.bufferedReader().use { it.readText() }
        } finally {
            conn.disconnect()
        }
        val j = JSONObject(body)
        val routes = j.optJSONArray("routes")
        if (routes == null || routes.length() == 0) {
            throw IllegalStateException(j.optString("message", j.optString("code", "no route found")))
        }
        val route = routes.getJSONObject(0)

        val coords = route.getJSONObject("geometry").getJSONArray("coordinates")
        val full = ArrayList<LatLon>(coords.length())
        for (i in 0 until coords.length()) {
            val c = coords.getJSONArray(i)
            full.add(LatLon(c.getDouble(1), c.getDouble(0)))
        }
        if (full.size < 2) throw IllegalStateException("route too short")

        val steps = ArrayList<Step>()
        val legs = route.getJSONArray("legs")
        for (l in 0 until legs.length()) {
            val st = legs.getJSONObject(l).getJSONArray("steps")
            for (i in 0 until st.length()) {
                val s = st.getJSONObject(i)
                val m = s.getJSONObject("maneuver")
                val loc = m.getJSONArray("location")
                steps.add(
                    Step(
                        m.optString("type"),
                        m.optString("modifier"),
                        s.optString("name"),
                        LatLon(loc.getDouble(1), loc.getDouble(0))
                    )
                )
            }
        }

        // Traffic: one word per segment of the route line ("low", "moderate", "heavy", "severe", "unknown").
        val cong = ArrayList<Int>()
        var hadAnnotation = false
        for (l in 0 until legs.length()) {
            val arr = legs.getJSONObject(l).optJSONObject("annotation")?.optJSONArray("congestion") ?: continue
            hadAnnotation = true
            for (i in 0 until arr.length()) {
                cong.add(
                    when (arr.optString(i)) {
                        "low" -> 1
                        "moderate" -> 2
                        "heavy" -> 3
                        "severe" -> 4
                        else -> 0
                    }
                )
            }
        }
        val counts = IntArray(5)
        for (c in cong) counts[c]++
        val info = if (!hadAnnotation) "traffic: the reply has no congestion data"
        else "traffic: ${cong.size} values for ${full.size - 1} segments; low ${counts[1]}, moderate ${counts[2]}, " +
                "heavy ${counts[3]}, severe ${counts[4]}, unknown ${counts[0]}"
        return RouteData(full, steps, if (cong.size == full.size - 1) cong.toIntArray() else IntArray(0), info)
    }
}