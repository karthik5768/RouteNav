package com.routenav

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.text.Normalizer
import kotlin.math.roundToInt

/** Builds the BLE packets the ESP32 sketch understands (little-endian). */
object Pack {
    private fun buf(n: Int): ByteBuffer = ByteBuffer.allocate(n).order(ByteOrder.LITTLE_ENDIAN)

    private fun micro(deg: Double): Int = (deg * 1e6).roundToInt()

    fun routeBegin(total: Int): ByteArray =
        buf(3).put(0x01.toByte()).putShort(total.toShort()).array()

    fun routeChunk(start: Int, pts: List<LatLon>): ByteArray {
        val b = buf(3 + 8 * pts.size)
        b.put(0x02.toByte()).putShort(start.toShort())
        for (p in pts) {
            b.putInt(micro(p.lat))
            b.putInt(micro(p.lon))
        }
        return b.array()
    }

    fun routeEnd(): ByteArray = byteArrayOf(0x03)

    /** Traffic levels for route segments start..start+n-1 (0 none, 1 low, 2 moderate, 3 heavy, 4 severe). */
    fun traffic(start: Int, lv: ByteArray, from: Int, n: Int): ByteArray {
        val b = buf(3 + n)
        b.put(0x04.toByte()).putShort(start.toShort())
        b.put(lv, from, n)
        return b.array()
    }

    fun clear(): ByteArray = byteArrayOf(0x20)

    /**
     * Display options: style 0 dark, 1 light, 2 GTA, 3 radar; tilt 0..100 (0 = flat view); background tiles on or off;
     * rpmRing = RPM bar around the map (bit0), rpmFull = full analogue RPM dial with the next turn (bit1).
     */
    fun settings(style: Int, tilt: Int, tiles: Boolean, rpmRing: Boolean, rpmFull: Boolean): ByteArray =
        byteArrayOf(
            0x40, style.coerceIn(0, 3).toByte(), tilt.coerceIn(0, 100).toByte(), (if (tiles) 1 else 0).toByte(),
            ((if (rpmRing) 1 else 0) or (if (rpmFull) 2 else 0)).toByte()
        )

    fun pose(p: LatLon, hdgDeg: Double, spdMps: Double): ByteArray {
        val h = ((((hdgDeg % 360.0) + 360.0) % 360.0) * 10.0).roundToInt() % 3600
        val s = (spdMps * 100.0).roundToInt().coerceIn(0, 65535)
        return buf(13)
            .put(0x10.toByte())
            .putInt(micro(p.lat))
            .putInt(micro(p.lon))
            .putShort(h.toShort())
            .putShort(s.toShort())
            .array()
    }

    private fun ascii(s: String): String =
        Normalizer.normalize(s, Normalizer.Form.NFD).filter { it.code in 0x20..0x7e }

    fun nav(code: Int, distM: Double, name: String): ByteArray {
        val text = ascii(name).take(15).toByteArray(Charsets.US_ASCII)
        val d = distM.roundToInt().coerceIn(0, 65535)
        val out = ByteArray(4 + text.size)
        out[0] = 0x11
        out[1] = code.toByte()
        out[2] = (d and 0xFF).toByte()
        out[3] = ((d shr 8) and 0xFF).toByte()
        System.arraycopy(text, 0, out, 4, text.size)
        return out
    }

    /** 0 straight, 1 left, 2 right, 3 slight left, 4 slight right, 5 sharp left, 6 sharp right, 7 u-turn, 8 arrive */
    fun maneuverCode(s: Step): Int {
        if (s.type == "arrive") return 8
        return when (s.modifier) {
            "left" -> 1
            "right" -> 2
            "slight left" -> 3
            "slight right" -> 4
            "sharp left" -> 5
            "sharp right" -> 6
            "uturn" -> 7
            else -> 0
        }
    }

    fun turnName(code: Int): String = when (code) {
        1 -> "left"
        2 -> "right"
        3 -> "slight left"
        4 -> "slight right"
        5 -> "sharp left"
        6 -> "sharp right"
        7 -> "u-turn"
        8 -> "arrive"
        else -> "straight"
    }
}