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
        Regex("[?&;]center=($NUM),\\s*($NUM)"),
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

    private const val UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36"

    /** What a shared text turned into: coordinates if found, and a place name to search for if not. */
    class Resolved(val loc: LatLon?, val name: String?)

    /** The place name in shared text: the first line before the link ("Shaniwar Wada"), or the name inside a Google Maps link. */
    fun guessName(text: String): String? {
        val noUrls = text.replace(Regex("https?://\\S+"), "\n")
        val line = noUrls.lines().map { it.trim() }.firstOrNull { it.length >= 3 }
        if (line != null) return line
        for (u in Regex("https?://\\S+").findAll(text).map { it.value }) {
            val dec = try { URLDecoder.decode(u, "UTF-8") } catch (e: Exception) { u }
            Regex("/maps/place/([^/@?]+)").find(dec)?.groupValues?.get(1)?.let {
                val n = it.replace('+', ' ').trim()
                if (n.length >= 3) return n
            }
            Regex("[?&]q=([^&]+)").find(dec)?.groupValues?.get(1)?.let {
                val n = it.replace('+', ' ').trim()
                if (n.length >= 3 && parse(n) == null) return n
            }
        }
        return null
    }

    /**
     * Like [parse], but also follows short links (for example from Google Maps' Share button)
     * and, if the final page shows no coordinates in its address, looks inside the page itself.
     * Blocking: run it on a background thread.
     */
    fun resolveFull(text: String): Resolved {
        val direct = parse(text)
        if (direct != null) return Resolved(direct, null)
        var name = guessName(text)
        var url = Regex("https?://\\S+").find(text)?.value?.trimEnd(')', '.', ',') ?: return Resolved(null, name)
        for (hop in 0 until 8) {
            val c = URL(url).openConnection() as HttpURLConnection
            c.instanceFollowRedirects = false
            c.connectTimeout = 8000
            c.readTimeout = 8000
            c.setRequestProperty("User-Agent", UA)
            c.setRequestProperty("Accept-Language", "en")
            var loc: String? = null
            var body = ""
            try {
                val code = c.responseCode
                if (code in 300..399) {
                    loc = c.getHeaderField("Location")
                } else if (code in 200..299) {
                    body = c.inputStream.bufferedReader().use { r ->
                        val sb = StringBuilder()
                        val buf = CharArray(8192)
                        while (sb.length < 600_000) {
                            val n = r.read(buf)
                            if (n < 0) break
                            sb.append(buf, 0, n)
                        }
                        sb.toString()
                    }
                }
            } finally {
                c.disconnect()
            }
            if (loc == null) {
                // Final page: look for the pin in its text (the address of the page may have none).
                parse(body)?.let { return Resolved(it, name) }
                return Resolved(null, name ?: guessName(url))
            }
            url = if (loc.startsWith("http")) loc else URL(URL(url), loc).toString()
            parse(url)?.let { return Resolved(it, name) }
            if (name == null) name = guessName(url)
        }
        return Resolved(null, name)
    }

    fun resolve(text: String): LatLon? = resolveFull(text).loc
}