package com.routenav

import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.pow
import kotlin.math.sin
import kotlin.math.sqrt

data class LatLon(val lat: Double, val lon: Double)

object Geo {
    private const val R = 6371000.0
    private const val M_PER_DEG = 111320.0

    fun haversine(a: LatLon, b: LatLon): Double {
        val dLat = Math.toRadians(b.lat - a.lat)
        val dLon = Math.toRadians(b.lon - a.lon)
        val h = sin(dLat / 2).pow(2) +
            cos(Math.toRadians(a.lat)) * cos(Math.toRadians(b.lat)) * sin(dLon / 2).pow(2)
        return 2 * R * asin(sqrt(h))
    }

    fun bearing(a: LatLon, b: LatLon): Double {
        val y = sin(Math.toRadians(b.lon - a.lon)) * cos(Math.toRadians(b.lat))
        val x = cos(Math.toRadians(a.lat)) * sin(Math.toRadians(b.lat)) -
            sin(Math.toRadians(a.lat)) * cos(Math.toRadians(b.lat)) * cos(Math.toRadians(b.lon - a.lon))
        return (Math.toDegrees(atan2(y, x)) + 360.0) % 360.0
    }

    /** Result of projecting a point onto a segment: distance in metres and position along it (0..1). */
    class SegHit(val dist: Double, val t: Double)

    fun toSegment(p: LatLon, a: LatLon, b: LatLon): SegHit {
        val kx = M_PER_DEG * cos(Math.toRadians(p.lat))
        val ax = (a.lon - p.lon) * kx
        val ay = (a.lat - p.lat) * M_PER_DEG
        val bx = (b.lon - p.lon) * kx
        val by = (b.lat - p.lat) * M_PER_DEG
        val dx = bx - ax
        val dy = by - ay
        val l2 = dx * dx + dy * dy
        var t = if (l2 > 0.0) (-ax * dx - ay * dy) / l2 else 0.0
        t = t.coerceIn(0.0, 1.0)
        return SegHit(hypot(ax + t * dx, ay + t * dy), t)
    }

    private fun perp(px: Double, py: Double, ax: Double, ay: Double, bx: Double, by: Double): Double {
        val dx = bx - ax
        val dy = by - ay
        val l2 = dx * dx + dy * dy
        if (l2 == 0.0) return hypot(px - ax, py - ay)
        val t = (((px - ax) * dx + (py - ay) * dy) / l2).coerceIn(0.0, 1.0)
        return hypot(px - (ax + t * dx), py - (ay + t * dy))
    }

    /** Ramer-Douglas-Peucker line simplification (no recursion, so long routes are safe). */
    fun simplify(points: List<LatLon>, tol: Double): List<LatLon> {
        val n = points.size
        if (n < 3) return points
        val ref = points[0]
        val kx = M_PER_DEG * cos(Math.toRadians(ref.lat))
        val xs = DoubleArray(n) { (points[it].lon - ref.lon) * kx }
        val ys = DoubleArray(n) { (points[it].lat - ref.lat) * M_PER_DEG }
        val keep = BooleanArray(n)
        keep[0] = true
        keep[n - 1] = true
        val stack = ArrayList<IntArray>()
        stack.add(intArrayOf(0, n - 1))
        while (stack.isNotEmpty()) {
            val seg = stack.removeAt(stack.size - 1)
            val a = seg[0]
            val b = seg[1]
            var maxD = 0.0
            var idx = -1
            for (i in a + 1 until b) {
                val d = perp(xs[i], ys[i], xs[a], ys[a], xs[b], ys[b])
                if (d > maxD) {
                    maxD = d
                    idx = i
                }
            }
            if (idx > 0 && maxD > tol) {
                keep[idx] = true
                stack.add(intArrayOf(a, idx))
                stack.add(intArrayOf(idx, b))
            }
        }
        val out = ArrayList<LatLon>()
        for (i in 0 until n) if (keep[i]) out.add(points[i])
        return out
    }

    /** Simplify with a growing tolerance until the route has at most [max] points. */
    fun simplifyToMax(points: List<LatLon>, max: Int): List<LatLon> {
        var tol = 2.0
        var out = simplify(points, tol)
        while (out.size > max && tol < 1000.0) {
            tol *= 1.5
            out = simplify(points, tol)
        }
        return out
    }
}
