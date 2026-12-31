package com.routenav

import android.content.Context
import android.graphics.Color
import android.view.Gravity
import android.view.MotionEvent
import android.widget.FrameLayout
import android.widget.TextView
import com.mapbox.geojson.Point
import com.mapbox.maps.CameraOptions
import com.mapbox.maps.MapView
import com.mapbox.common.MapboxOptions
import com.mapbox.maps.Style
import com.mapbox.maps.plugin.annotation.annotations
import com.mapbox.maps.plugin.annotation.generated.CircleAnnotation
import com.mapbox.maps.plugin.annotation.generated.CircleAnnotationManager
import com.mapbox.maps.plugin.annotation.generated.CircleAnnotationOptions
import com.mapbox.maps.plugin.annotation.generated.PolylineAnnotationManager
import com.mapbox.maps.plugin.annotation.generated.PolylineAnnotationOptions
import com.mapbox.maps.plugin.annotation.generated.createCircleAnnotationManager
import com.mapbox.maps.plugin.annotation.generated.createPolylineAnnotationManager
import kotlin.math.PI
import kotlin.math.atan
import kotlin.math.exp
import kotlin.math.ln
import kotlin.math.max
import kotlin.math.min
import kotlin.math.tan

/**
 * Real map (Mapbox Maps SDK) with the route on top: traffic colours, start, destination and your position.
 * The map is created once a Mapbox token is known. Zooms to the whole route whenever the route changes;
 * after that you can pan and zoom it yourself.
 *
 * The activity must forward onStart / onStop / onDestroy (see [onHostStart] and friends).
 */
class RouteMapView(ctx: Context) : FrameLayout(ctx) {
    private var map: MapView? = null
    private var lines: PolylineAnnotationManager? = null
    private var circles: CircleAnnotationManager? = null
    private var styleReady = false
    private var token = ""

    private var path: List<LatLon> = emptyList()
    private var cong: IntArray = IntArray(0)
    private var pos: LatLon? = null
    private var dest: LatLon? = null

    // What is currently drawn, to redraw the route only when it changed (your position moves every second).
    private var drawnPath: List<LatLon>? = null
    private var drawnCong: IntArray? = null
    private var drawnDest: LatLon? = null
    private var posCircle: CircleAnnotation? = null
    private var needFit = false

    private val d = ctx.resources.displayMetrics.density
    private val hint = TextView(ctx).apply {
        text = "Route map appears here.\nEnter your Mapbox token and tap Preview."
        gravity = Gravity.CENTER
        setTextColor(Color.rgb(200, 208, 224))
        setBackgroundColor(Color.rgb(14, 18, 30))
    }
    private val titleTv = TextView(ctx).apply {
        setTextColor(Color.WHITE)
        setBackgroundColor(Color.argb(170, 14, 18, 30))
        setPadding((8 * d).toInt(), (4 * d).toInt(), (8 * d).toInt(), (4 * d).toInt())
        textSize = 13f
        visibility = GONE
    }

    init {
        addView(hint, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        addView(titleTv, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.START).apply {
            topMargin = (6 * d).toInt()
            leftMargin = (6 * d).toInt()
        })
    }

    /** Call with the current token text; the map is created the first time it is a real token. */
    fun setToken(t: String) {
        if (t == token) return
        token = t
        if (map == null && t.startsWith("pk.")) createMap()
    }

    private fun createMap() {
        MapboxOptions.accessToken = token            // must be set before the MapView is created
        val mv = MapView(context)
        map = mv
        addView(mv, 0, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        hint.visibility = GONE
        mv.mapboxMap.loadStyle(Style.MAPBOX_STREETS) {
            lines = mv.annotations.createPolylineAnnotationManager()
            circles = mv.annotations.createCircleAnnotationManager()
            styleReady = true
            render()
        }
    }

    fun show(path: List<LatLon>, cong: IntArray, pos: LatLon?, dest: LatLon?, title: String) {
        this.path = path
        this.cong = cong
        this.pos = pos
        this.dest = dest
        if (path.size >= 2) {
            titleTv.text = title
            titleTv.visibility = VISIBLE
        } else {
            titleTv.visibility = GONE
        }
        render()
    }

    private fun pt(p: LatLon) = Point.fromLngLat(p.lon, p.lat)

    private fun levelColor(lv: Int): Int = when (lv) {
        2 -> Color.rgb(255, 160, 20)      // moderate
        3 -> Color.rgb(240, 50, 50)       // heavy
        4 -> Color.rgb(150, 0, 40)        // severe
        else -> Color.rgb(30, 120, 255)   // free flowing / unknown
    }

    private fun render() {
        val lm = lines ?: return
        val cm = circles ?: return
        if (!styleReady) return

        val changed = path !== drawnPath || cong !== drawnCong || dest != drawnDest
        if (changed) {
            lm.deleteAll()
            cm.deleteAll()
            posCircle = null
            if (path.size >= 2) {
                // White outline under the whole route, then one coloured line per run of equal traffic level.
                lm.create(
                    PolylineAnnotationOptions()
                        .withPoints(path.map { pt(it) })
                        .withLineColor(Color.WHITE)
                        .withLineWidth(9.0)
                )
                var i = 0
                val n = path.size - 1                       // segments
                while (i < n) {
                    val lv = if (i < cong.size) cong[i].coerceIn(0, 4) else 0
                    var j = i
                    while (j + 1 < n && (if (j + 1 < cong.size) cong[j + 1].coerceIn(0, 4) else 0) == lv) j++
                    lm.create(
                        PolylineAnnotationOptions()
                            .withPoints(path.subList(i, j + 2).map { pt(it) })
                            .withLineColor(levelColor(lv))
                            .withLineWidth(6.0)
                    )
                    i = j + 1
                }
                // Start (green) and destination (red with white ring).
                cm.create(
                    CircleAnnotationOptions().withPoint(pt(path.first()))
                        .withCircleRadius(7.0).withCircleColor(Color.rgb(60, 200, 110))
                        .withCircleStrokeWidth(2.0).withCircleStrokeColor(Color.WHITE)
                )
                val dp = dest ?: path.last()
                cm.create(
                    CircleAnnotationOptions().withPoint(pt(dp))
                        .withCircleRadius(9.0).withCircleColor(Color.rgb(235, 40, 80))
                        .withCircleStrokeWidth(3.0).withCircleStrokeColor(Color.WHITE)
                )
                needFit = true
            }
            drawnPath = path
            drawnCong = cong
            drawnDest = dest
        }

        // Your position (blue dot): moved, not recreated.
        val p = pos
        if (p == null || path.size < 2) {
            posCircle?.let { cm.delete(it) }
            posCircle = null
        } else {
            val c = posCircle
            if (c == null) {
                posCircle = cm.create(
                    CircleAnnotationOptions().withPoint(pt(p))
                        .withCircleRadius(8.0).withCircleColor(Color.rgb(40, 120, 255))
                        .withCircleStrokeWidth(3.0).withCircleStrokeColor(Color.WHITE)
                )
            } else {
                c.point = pt(p)
                cm.update(c)
            }
        }

        if (needFit) fitToRoute()
    }

    /** Camera that shows the whole route (route, you and the destination), worked out here with Web Mercator maths. */
    private fun fitToRoute() {
        val mv = map ?: return
        if (width == 0 || height == 0) return          // not laid out yet: onSizeChanged tries again
        var minLat = 90.0; var maxLat = -90.0; var minLon = 180.0; var maxLon = -180.0
        fun grow(p: LatLon) {
            minLat = min(minLat, p.lat); maxLat = max(maxLat, p.lat)
            minLon = min(minLon, p.lon); maxLon = max(maxLon, p.lon)
        }
        for (p in path) grow(p)
        pos?.let { grow(it) }
        dest?.let { grow(it) }
        fun mercY(lat: Double) = ln(tan(PI / 4 + Math.toRadians(lat) / 2))
        val yMin = mercY(minLat.coerceIn(-85.0, 85.0))
        val yMax = mercY(maxLat.coerceIn(-85.0, 85.0))
        val fracX = max((maxLon - minLon) / 360.0, 1e-7)
        val fracY = max((yMax - yMin) / (2 * PI), 1e-7)
        val padDp = 44.0
        val availW = max(width / d - 2 * padDp, 50.0)
        val availH = max(height / d - 2 * padDp, 50.0)
        // The world is 512 dp wide at zoom 0 and doubles with each zoom level.
        val zx = ln(availW / (512.0 * fracX)) / ln(2.0)
        val zy = ln(availH / (512.0 * fracY)) / ln(2.0)
        val zoom = min(zx, zy).coerceIn(2.0, 17.0)
        val yMid = (yMin + yMax) / 2
        val latMid = Math.toDegrees(2 * atan(exp(yMid)) - PI / 2)
        mv.mapboxMap.setCamera(
            CameraOptions.Builder()
                .center(Point.fromLngLat((minLon + maxLon) / 2, latMid))
                .zoom(zoom)
                .bearing(0.0)
                .pitch(0.0)
                .build()
        )
        needFit = false
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (needFit) post { fitToRoute() }
    }

    // The map sits inside a ScrollView: keep the touches for the map so you can pan and zoom it.
    override fun dispatchTouchEvent(ev: MotionEvent): Boolean {
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN -> parent?.requestDisallowInterceptTouchEvent(true)
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> parent?.requestDisallowInterceptTouchEvent(false)
        }
        return super.dispatchTouchEvent(ev)
    }

    // Forwarded from the activity (a plain Activity does not tell the MapView about its lifecycle).
    fun onHostStart() { map?.onStart() }
    fun onHostStop() { map?.onStop() }
    fun onHostDestroy() { map?.onDestroy() }
}