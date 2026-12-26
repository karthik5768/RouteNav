package com.routenav

import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.GZIPInputStream
import kotlin.math.PI
import kotlin.math.atan
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sinh
import kotlin.math.tan

/** One road piece. cls: 0 = side street, 1 = main road, 2 = motorway / trunk road. */
class RoadLine(val cls: Int, val pts: List<LatLon>)

/** The packets to send to the ESP32, plus what is in them (for the log). */
class RoadPackets(val packets: List<ByteArray>, val lines: Int, val points: Int, val tris: Int = 0, val info: String = "")

/** Filled triangles of one polygon (park, water, building) in tile coordinates: 6 ints per triangle. */
class TileFill(val cls: Int, val tx: Int, val ty: Int, val extent: Int, val tris: IntArray)

/** Everything kept from one vector tile. */
class TileData(val roads: List<RoadLine>, val fills: List<TileFill>)

class TileAuthException(msg: String) : Exception(msg)

/**
 * Background roads for the display, from Mapbox Streets vector tiles (the "road" layer).
 *
 * Roads are vector lines, not pictures: they are fetched as tiles, decoded here, cut down to a
 * circle around you, and sent to the ESP32 as short point lists in decimetres from an origin.
 * Tiles are kept in memory, so a new request is only needed when you drive into a new tile.
 *
 * Packets (little-endian), understood by the sketch:
 *   0x30 originLat:i32 originLon:i32        start of a road set (micro-degrees)
 *   0x31 { cls:u8 n:u8 { dx:i16 dy:i16 }*n }*   one or more lines; dx = east and dy = north of the origin, in decimetres
 *   0x34 { cls:u8 k:u8 { 6 x i16 }*k }*     (optional) k filled triangles per record, x0 y0 x1 y1 x2 y2 in decimetres;
 *                                           cls 0 = park / green, 1 = water, 2 = building
 *   0x32                                    end of the set: the ESP32 swaps it in
 *
 * Blocking calls: run [build] on a background thread.
 */
class RoadMap(private val token: String) {

    companion object {
        const val ZOOM = 14                    // a tile is about 2.3 km wide at 18 degrees latitude
        const val RADIUS_M = 500.0             // roads are sent for this radius around you
        const val MAX_LINES = 380              // ESP32 holds 500 lines and 1700 points; the rest is spare
        const val MAX_POINTS = 1500
        const val FILL_RADIUS_M = 450.0        // parks, water and buildings are sent for this radius
        const val MAX_TRIS = 600               // ESP32 holds 700 triangles
        const val MAX_AREA_TRIS = 250          // of those, at most this many for parks and water (buildings get the rest)
        private const val TILESET = "mapbox.mapbox-streets-v8"
        private const val CACHE_TILES = 40
        private const val M_PER_DEG = 111320.0
    }

    private val cache = object : LinkedHashMap<String, TileData>(64, 0.75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, TileData>?): Boolean =
            size > CACHE_TILES
    }

    // ---------------- public ----------------

    fun build(center: LatLon, maxPayload: Int, withFills: Boolean): RoadPackets {
        val roads = ArrayList<RoadLine>()
        val fills = ArrayList<TileFill>()
        for (t in tilesAround(center)) {
            roads.addAll(t.roads)
            if (withFills) fills.addAll(t.fills)
        }
        val r = pack(prioritise(roads, center), chooseFills(fills, center), center, maxPayload)
        if (!withFills) return r
        // For the app log: what the tiles contained, so a missing background can be traced to a step.
        fun polys(c: Int) = fills.filter { it.cls == c }.size
        val info = "tiles read: ${polys(0)} green, ${polys(1)} water, ${polys(2)} building shapes; sent ${r.tris} triangles"
        return RoadPackets(r.packets, r.lines, r.points, r.tris, info)
    }

    // ---------------- tiles ----------------

    private fun tileX(lon: Double): Int {
        val n = (1 shl ZOOM).toDouble()
        return floor((lon + 180.0) / 360.0 * n).toInt().coerceIn(0, (1 shl ZOOM) - 1)
    }

    private fun tileY(lat: Double): Int {
        val n = (1 shl ZOOM).toDouble()
        val r = Math.toRadians(lat.coerceIn(-85.0, 85.0))
        return floor((1.0 - ln(tan(r) + 1.0 / cos(r)) / PI) / 2.0 * n).toInt().coerceIn(0, (1 shl ZOOM) - 1)
    }

    private fun tilesAround(c: LatLon): List<TileData> {
        val dLat = RADIUS_M / M_PER_DEG
        val dLon = RADIUS_M / (M_PER_DEG * cos(Math.toRadians(c.lat)))
        val x0 = tileX(c.lon - dLon)
        val x1 = tileX(c.lon + dLon)
        val y0 = tileY(c.lat + dLat)      // tile rows count downwards (north is smaller)
        val y1 = tileY(c.lat - dLat)
        val all = ArrayList<TileData>()
        var total = 0
        var failed = 0
        var lastError: Exception? = null
        for (x in x0..x1) {
            for (y in y0..y1) {
                total++
                try {
                    all.add(tile(x, y))
                } catch (e: TileAuthException) {
                    throw e
                } catch (e: Exception) {
                    failed++
                    lastError = e
                }
            }
        }
        if (total > 0 && failed == total) throw lastError ?: IllegalStateException("no tiles")
        return all
    }

    private fun tile(x: Int, y: Int): TileData {
        val key = "$ZOOM/$x/$y"
        val hit = cache[key]
        if (hit != null) return hit
        val bytes = fetchTile(x, y)
        val data = if (bytes == null) TileData(emptyList(), emptyList()) else decodeTile(bytes, ZOOM, x, y)
        cache[key] = data
        return data
    }

    private fun fetchTile(x: Int, y: Int): ByteArray? {
        val url = "https://api.mapbox.com/v4/$TILESET/$ZOOM/$x/$y.mvt?access_token=" +
                URLEncoder.encode(token, "UTF-8")
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 8000
        c.readTimeout = 15000
        try {
            val code = c.responseCode
            if (code == 404) return null
            if (code == 401 || code == 403) throw TileAuthException("Mapbox refused the token for tiles ($code)")
            if (code !in 200..299) throw IllegalStateException("tile request failed ($code)")
            val raw = c.inputStream.use { it.readBytes() }
            val gz = raw.size > 2 && raw[0] == 0x1f.toByte() && raw[1] == 0x8b.toByte()
            return if (gz) GZIPInputStream(raw.inputStream()).use { it.readBytes() } else raw
        } finally {
            c.disconnect()
        }
    }

    // ---------------- vector tile decoding (Mapbox Vector Tile = protobuf) ----------------

    private class Pb(val b: ByteArray, var p: Int, val end: Int) {
        fun more(): Boolean = p < end

        fun varint(): Long {
            var r = 0L
            var shift = 0
            while (true) {
                val x = b[p++].toInt()
                r = r or ((x and 0x7F).toLong() shl shift)
                if ((x and 0x80) == 0) break
                shift += 7
            }
            return r
        }

        fun len(): Int = varint().toInt()

        fun sub(): Pb {
            val l = len()
            val s = Pb(b, p, p + l)
            p += l
            return s
        }

        fun str(): String {
            val l = len()
            val s = String(b, p, l, Charsets.UTF_8)
            p += l
            return s
        }

        fun skip(wire: Int) {
            when (wire) {
                0 -> varint()
                1 -> p += 8
                2 -> p += len()
                5 -> p += 4
                else -> throw IllegalStateException("bad vector tile")
            }
        }
    }

    private class RawFeature(val tags: IntArray, val type: Int, val geom: IntArray)

    private fun decodeTile(data: ByteArray, z: Int, tx: Int, ty: Int): TileData {
        val roads = ArrayList<RoadLine>()
        val fills = ArrayList<TileFill>()
        val top = Pb(data, 0, data.size)
        while (top.more()) {
            val tag = top.varint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            if (field == 3 && wire == 2) readLayer(top.sub(), z, tx, ty, roads, fills) else top.skip(wire)
        }
        return TileData(roads, fills)
    }

    private fun readLayer(r: Pb, z: Int, tx: Int, ty: Int, roads: MutableList<RoadLine>, fills: MutableList<TileFill>) {
        var name = ""
        var extent = 4096
        val keys = ArrayList<String>()
        val values = ArrayList<String>()
        val feats = ArrayList<RawFeature>()
        while (r.more()) {
            val tag = r.varint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            if (field == 1 && wire == 2) {
                name = r.str()
                if (name != "road" && name != "landuse" && name != "water" && name != "building") return   // other layers are not used
            } else if (field == 2 && wire == 2) {
                feats.add(readFeature(r.sub()))
            } else if (field == 3 && wire == 2) {
                keys.add(r.str())
            } else if (field == 4 && wire == 2) {
                values.add(readValueString(r.sub()))
            } else if (field == 5 && wire == 0) {
                extent = r.varint().toInt()
            } else {
                r.skip(wire)
            }
        }
        val classKey = keys.indexOf("class")
        val n = (1 shl z).toDouble()
        for (f in feats) {
            if (name == "road") {
                if (f.type != 2) continue                // lines only
                val cls = classCode(tagValue(f, classKey, values) ?: continue)
                if (cls < 0) continue
                for (xy in decodeLines(f.geom)) {
                    val pts = ArrayList<LatLon>(xy.size / 2)
                    var k = 0
                    while (k + 1 < xy.size) {
                        val wx = (tx + xy[k].toDouble() / extent) / n
                        val wy = (ty + xy[k + 1].toDouble() / extent) / n
                        val lon = wx * 360.0 - 180.0
                        val lat = Math.toDegrees(atan(sinh(PI * (1.0 - 2.0 * wy))))
                        pts.add(LatLon(lat, lon))
                        k += 2
                    }
                    if (pts.size >= 2) roads.add(RoadLine(cls, pts))
                }
            } else {
                if (f.type != 3) continue                // polygons only
                val fc = when (name) {
                    "water" -> 1
                    "building" -> 2
                    else -> landuseCode(tagValue(f, classKey, values) ?: continue)
                }
                if (fc < 0) continue
                val tris = polygonTriangles(decodeLines(f.geom), if (fc == 2) 1.5 else 3.0)
                if (tris.isNotEmpty()) fills.add(TileFill(fc, tx, ty, extent, tris))
            }
        }
    }

    /** The text value of a feature's tag (property) with the given key index, or null. */
    private fun tagValue(f: RawFeature, key: Int, values: List<String>): String? {
        if (key < 0) return null
        var i = 0
        while (i + 1 < f.tags.size) {
            if (f.tags[i] == key) {
                val vi = f.tags[i + 1]
                if (vi >= 0 && vi < values.size) return values[vi]
            }
            i += 2
        }
        return null
    }

    /** Green areas only. Other land use (industrial, residential and so on) is left as plain ground. */
    private fun landuseCode(c: String): Int = when (c) {
        "park", "grass", "pitch", "cemetery", "wood", "scrub" -> 0
        else -> -1
    }

    // ---------------- polygons: simplify, then cut into triangles ----------------

    private fun ringArea2(r: IntArray): Long {
        var a = 0L
        val n = r.size / 2
        for (i in 0 until n) {
            val j = (i + 1) % n
            a += r[2 * i].toLong() * r[2 * j + 1] - r[2 * j].toLong() * r[2 * i + 1]
        }
        return a
    }

    /**
     * Rings are given as in the tile: the first ring is an outer edge, later rings of the same direction are
     * more outer edges, and rings in the opposite direction are holes (left out, so a courtyard gets filled).
     * Returns triangles as 6 ints each.
     */
    private fun polygonTriangles(rings: List<IntArray>, tol: Double): IntArray {
        val out = ArrayList<Int>()
        var outerSign = 0
        for (r in rings) {
            if (r.size < 6) continue
            val area = ringArea2(r)
            if (area == 0L) continue
            val sign = if (area > 0) 1 else -1
            if (outerSign == 0) outerSign = sign
            if (sign != outerSign) continue
            var s = simplifyRing(r, tol)
            if (s.size / 2 > 60) s = simplifyRing(r, tol * 3)
            if (s.size < 6 || s.size / 2 > 60) continue
            triangulate(s, out)
        }
        return out.toIntArray()
    }

    private fun distToChord2(px: Int, py: Int, ax: Int, ay: Int, bx: Int, by: Int): Double {
        val dx = (bx - ax).toDouble()
        val dy = (by - ay).toDouble()
        val l2 = dx * dx + dy * dy
        if (l2 == 0.0) {
            val ex = (px - ax).toDouble()
            val ey = (py - ay).toDouble()
            return ex * ex + ey * ey
        }
        var t = ((px - ax) * dx + (py - ay) * dy) / l2
        t = t.coerceIn(0.0, 1.0)
        val qx = ax + t * dx - px
        val qy = ay + t * dy - py
        return qx * qx + qy * qy
    }

    /** Douglas-Peucker on a closed ring (x,y pairs): split at the point farthest from the first, simplify both halves. */
    private fun simplifyRing(r: IntArray, tol: Double): IntArray {
        val n = r.size / 2
        if (n <= 3) return r
        var far = 1
        var best = -1L
        for (i in 1 until n) {
            val dx = (r[2 * i] - r[0]).toLong()
            val dy = (r[2 * i + 1] - r[1]).toLong()
            val d = dx * dx + dy * dy
            if (d > best) {
                best = d
                far = i
            }
        }
        val keep = BooleanArray(n)
        keep[0] = true
        keep[far] = true
        val tol2 = tol * tol
        // chain 1: 0..far, chain 2: far..n-1 and back to 0 (index n stands for point 0)
        fun pt(i: Int, k: Int) = r[2 * (if (i == n) 0 else i) + k]
        fun rdp(lo: Int, hi: Int) {
            if (hi <= lo + 1) return
            var md = -1.0
            var mi = -1
            for (i in lo + 1 until hi) {
                val d = distToChord2(pt(i, 0), pt(i, 1), pt(lo, 0), pt(lo, 1), pt(hi, 0), pt(hi, 1))
                if (d > md) {
                    md = d
                    mi = i
                }
            }
            if (md > tol2 && mi >= 0) {
                if (mi < n) keep[mi] = true
                rdp(lo, mi)
                rdp(mi, hi)
            }
        }
        rdp(0, far)
        rdp(far, n)
        val out = ArrayList<Int>()
        for (i in 0 until n) if (keep[i]) {
            out.add(r[2 * i])
            out.add(r[2 * i + 1])
        }
        return out.toIntArray()
    }

    /** Ear clipping. Appends 6 ints per triangle to [out]. A polygon that cannot be finished is cut short, not fatal. */
    private fun triangulate(p: IntArray, out: MutableList<Int>) {
        val n = p.size / 2
        if (n < 3) return
        val idx = ArrayList<Int>(n)
        for (i in 0 until n) idx.add(i)
        if (ringArea2(p) < 0) idx.reverse()                       // make every convex corner turn the same way
        fun x(i: Int) = p[2 * i].toLong()
        fun y(i: Int) = p[2 * i + 1].toLong()
        fun cross(a: Int, b: Int, c: Int): Long = (x(b) - x(a)) * (y(c) - y(a)) - (y(b) - y(a)) * (x(c) - x(a))
        fun add(a: Int, b: Int, c: Int) {
            out.add(p[2 * a]); out.add(p[2 * a + 1])
            out.add(p[2 * b]); out.add(p[2 * b + 1])
            out.add(p[2 * c]); out.add(p[2 * c + 1])
        }
        var guard = 0
        while (idx.size > 3 && guard++ < n * n) {
            var clipped = false
            val m = idx.size
            for (k in 0 until m) {
                val a = idx[(k + m - 1) % m]
                val b = idx[k]
                val c = idx[(k + 1) % m]
                if (cross(a, b, c) <= 0L) continue                // reflex or flat corner: not an ear
                var empty = true
                for (j in idx) {
                    if (j == a || j == b || j == c) continue
                    if (cross(a, b, j) >= 0L && cross(b, c, j) >= 0L && cross(c, a, j) >= 0L) {
                        empty = false
                        break
                    }
                }
                if (!empty) continue
                add(a, b, c)
                idx.removeAt(k)
                clipped = true
                break
            }
            if (!clipped) return                                  // degenerate: keep what we have
        }
        if (idx.size == 3 && cross(idx[0], idx[1], idx[2]) > 0L) add(idx[0], idx[1], idx[2])
    }

    private fun readFeature(f: Pb): RawFeature {
        var tags = IntArray(0)
        var type = 0
        var geom = IntArray(0)
        while (f.more()) {
            val tag = f.varint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            if (field == 2 && wire == 2) {
                tags = packed(f.sub())
            } else if (field == 3 && wire == 0) {
                type = f.varint().toInt()
            } else if (field == 4 && wire == 2) {
                geom = packed(f.sub())
            } else {
                f.skip(wire)
            }
        }
        return RawFeature(tags, type, geom)
    }

    private fun readValueString(v: Pb): String {
        var s = ""
        while (v.more()) {
            val tag = v.varint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            if (field == 1 && wire == 2) s = v.str() else v.skip(wire)
        }
        return s
    }

    private fun packed(s: Pb): IntArray {
        val l = ArrayList<Int>()
        while (s.more()) l.add(s.varint().toInt())
        return l.toIntArray()
    }

    private fun unzig(n: Int): Int = (n ushr 1) xor -(n and 1)

    /** Turns the tile's move/line commands into lines of x,y tile coordinates. */
    private fun decodeLines(g: IntArray): List<IntArray> {
        val lines = ArrayList<IntArray>()
        var cur = ArrayList<Int>()
        var x = 0
        var y = 0
        var i = 0
        while (i < g.size) {
            val ci = g[i++]
            val cmd = ci and 7
            val count = ci ushr 3
            if (cmd == 1 || cmd == 2) {
                for (n in 0 until count) {
                    if (i + 1 >= g.size) break
                    x += unzig(g[i++])
                    y += unzig(g[i++])
                    if (cmd == 1) {                  // move: start a new line
                        if (cur.size >= 4) lines.add(cur.toIntArray())
                        cur = ArrayList()
                    }
                    cur.add(x)
                    cur.add(y)
                }
            }
        }
        if (cur.size >= 4) lines.add(cur.toIntArray())
        return lines
    }

    /** Which roads to show. Paths, footways, rails, service roads and so on are left out on purpose. */
    private fun classCode(c: String): Int = when (c) {
        "motorway", "motorway_link", "trunk", "trunk_link" -> 2
        "primary", "primary_link", "secondary", "secondary_link", "tertiary", "tertiary_link" -> 1
        "street", "street_limited" -> 0
        else -> -1
    }

    // ---------------- choosing and packing ----------------

    private class Scored(val key: Double, val line: RoadLine)

    /** Keeps only the parts within the radius, simplifies them, and puts the most important and nearest first. */
    private fun prioritise(all: List<RoadLine>, c: LatLon): List<RoadLine> {
        val scored = ArrayList<Scored>()
        for (line in all) {
            var run = ArrayList<LatLon>()
            val pieces = ArrayList<List<LatLon>>()
            for (i in 0 until line.pts.size - 1) {
                val a = line.pts[i]
                val b = line.pts[i + 1]
                if (Geo.toSegment(c, a, b).dist <= RADIUS_M) {
                    if (run.isEmpty()) run.add(a)
                    run.add(b)
                } else if (run.isNotEmpty()) {
                    pieces.add(run)
                    run = ArrayList()
                }
            }
            if (run.isNotEmpty()) pieces.add(run)
            for (piece in pieces) {
                val s = Geo.simplify(piece, 3.0)
                if (s.size < 2) continue
                var d = Double.MAX_VALUE
                for (p in s) d = min(d, Geo.haversine(c, p))
                // bigger roads first, then nearer ones
                scored.add(Scored(-line.cls * 100000.0 + d, RoadLine(line.cls, s)))
            }
        }
        scored.sortBy { it.key }
        return scored.map { it.line }
    }

    private class OutTri(val cls: Int, val v: ShortArray, val dist: Double)

    /** Converts triangles to decimetres around the centre, keeps those near the screen, and applies the budget. */
    private fun chooseFills(fills: List<TileFill>, c: LatLon): List<OutTri> {
        val cosLat = cos(Math.toRadians(c.lat))
        val n = (1 shl ZOOM).toDouble()
        val lim = FILL_RADIUS_M * 10.0
        val all = ArrayList<OutTri>()
        val v = DoubleArray(6)
        for (f in fills) {
            var i = 0
            while (i + 5 < f.tris.size) {
                for (k in 0 until 3) {
                    val wx = (f.tx + f.tris[i + 2 * k].toDouble() / f.extent) / n
                    val wy = (f.ty + f.tris[i + 2 * k + 1].toDouble() / f.extent) / n
                    val lon = wx * 360.0 - 180.0
                    val lat = Math.toDegrees(atan(sinh(PI * (1.0 - 2.0 * wy))))
                    v[2 * k] = (lon - c.lon) * cosLat * M_PER_DEG * 10.0
                    v[2 * k + 1] = (lat - c.lat) * M_PER_DEG * 10.0
                }
                i += 6
                val minX = min(v[0], min(v[2], v[4]))
                val maxX = maxOf(v[0], v[2], v[4])
                val minY = min(v[1], min(v[3], v[5]))
                val maxY = maxOf(v[1], v[3], v[5])
                if (maxX < -lim || minX > lim || maxY < -lim || minY > lim) continue   // nowhere near the screen
                if (minX < -32000 || maxX > 32000 || minY < -32000 || maxY > 32000) continue   // does not fit in 16 bits
                val d = Math.hypot((v[0] + v[2] + v[4]) / 3.0, (v[1] + v[3] + v[5]) / 3.0)
                all.add(OutTri(f.cls, ShortArray(6) { v[it].roundToInt().toShort() }, d))
            }
        }
        val area = all.filter { it.cls != 2 }.sortedBy { it.dist }.take(MAX_AREA_TRIS)
        val bld = all.filter { it.cls == 2 }.sortedBy { it.dist }.take(MAX_TRIS - area.size)
        return (area + bld).sortedBy { it.cls }                   // parks, then water, then buildings on top
    }

    private fun pack(lines: List<RoadLine>, fills: List<OutTri>, origin: LatLon, maxPayload: Int): RoadPackets {
        val cosLat = cos(Math.toRadians(origin.lat))
        fun dx(p: LatLon): Short =
            ((p.lon - origin.lon) * cosLat * M_PER_DEG * 10.0).roundToInt().coerceIn(-32768, 32767).toShort()
        fun dy(p: LatLon): Short =
            ((p.lat - origin.lat) * M_PER_DEG * 10.0).roundToInt().coerceIn(-32768, 32767).toShort()

        val packets = ArrayList<ByteArray>()
        val begin = ByteBuffer.allocate(9).order(ByteOrder.LITTLE_ENDIAN)
        begin.put(0x30.toByte())
        begin.putInt((origin.lat * 1e6).roundToInt())
        begin.putInt((origin.lon * 1e6).roundToInt())
        packets.add(begin.array())

        fun newPacket(): ByteBuffer {
            val b = ByteBuffer.allocate(maxPayload).order(ByteOrder.LITTLE_ENDIAN)
            b.put(0x31.toByte())
            return b
        }

        fun finish(b: ByteBuffer): ByteArray = b.array().copyOf(b.position())

        val fullPiece = ((maxPayload - 1 - 2) / 4).coerceIn(2, 250)   // points in a piece that fills a packet
        var buf = newPacket()
        var usedLines = 0
        var usedPts = 0
        for (line in lines) {
            val m = line.pts.size
            // A long line is cut into pieces that overlap by one point. Work out the worst case first.
            val piecesNeeded = ceil((m - 1).toDouble() / (fullPiece - 1)).toInt().coerceAtLeast(1)
            if (usedLines + piecesNeeded > MAX_LINES || usedPts + m + piecesNeeded - 1 > MAX_POINTS) continue
            val xs = ShortArray(m) { dx(line.pts[it]) }
            val ys = ShortArray(m) { dy(line.pts[it]) }
            var idx = 0
            while (idx < m - 1) {
                var room = (maxPayload - buf.position() - 2) / 4
                if (room < 2) {
                    packets.add(finish(buf))
                    buf = newPacket()
                    room = (maxPayload - 1 - 2) / 4
                }
                val k = minOf(m - idx, room, 250)
                buf.put(line.cls.toByte())
                buf.put(k.toByte())
                for (j in 0 until k) {
                    buf.putShort(xs[idx + j])
                    buf.putShort(ys[idx + j])
                }
                usedLines++
                usedPts += k
                idx += k - 1
            }
        }
        if (buf.position() > 1) packets.add(finish(buf))

        // filled triangles, grouped by class
        fun newFillPacket(): ByteBuffer {
            val b = ByteBuffer.allocate(maxPayload).order(ByteOrder.LITTLE_ENDIAN)
            b.put(0x34.toByte())
            return b
        }
        var usedTris = 0
        var fb = newFillPacket()
        for (cls in 0..2) {
            val group = fills.filter { it.cls == cls }
            var gi = 0
            while (gi < group.size) {
                var room = (maxPayload - fb.position() - 2) / 12
                if (room < 1) {
                    packets.add(finish(fb))
                    fb = newFillPacket()
                    room = (maxPayload - 1 - 2) / 12
                }
                val k = minOf(group.size - gi, room, 255)
                fb.put(cls.toByte())
                fb.put(k.toByte())
                for (j in 0 until k) for (sv in group[gi + j].v) fb.putShort(sv)
                gi += k
                usedTris += k
            }
        }
        if (fb.position() > 1) packets.add(finish(fb))

        packets.add(byteArrayOf(0x32))
        return RoadPackets(packets, usedLines, usedPts, usedTris)
    }
}