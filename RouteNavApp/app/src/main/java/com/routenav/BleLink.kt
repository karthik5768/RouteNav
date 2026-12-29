package com.routenav

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import java.util.UUID

/**
 * Finds the RouteNav ESP32, connects, and keeps reconnecting whenever the link drops.
 * Everything runs on the main thread (callbacks are posted to it), so there are no locks.
 */
@SuppressLint("MissingPermission")
class BleLink(
    private val ctx: Context,
    private val onState: (String) -> Unit,
    private val onReady: () -> Unit
) {
    companion object {
        val SVC: UUID = UUID.fromString("7a0c0001-3d1e-4c36-9a6a-5c1d2b9e0001")
        val RX: UUID = UUID.fromString("7a0c0002-3d1e-4c36-9a6a-5c1d2b9e0001")
    }

    private class Item(val data: ByteArray, val bulk: Boolean, val bg: Boolean = false, val ctl: Boolean = false)

    private val handler = Handler(Looper.getMainLooper())
    private val adapter: BluetoothAdapter? =
        (ctx.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter

    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var wanted = false
    private var scanning = false
    private var mtu = 23

    private val queue = java.util.ArrayDeque<Item>()
    private val ctlQueue = java.util.ArrayDeque<Item>()  // settings: always sent first, never dropped
    private val bgQueue = java.util.ArrayDeque<Item>()   // road packets: only sent when the live queue is empty
    private var bulkCount = 0
    private var writing = false
    private var writeToken = 0

    @Volatile
    var ready = false
        private set

    /** Largest packet that fits in one write at the negotiated MTU. */
    val maxPayload: Int get() = mtu - 3

    // ---------------- public API ----------------

    fun start() {
        wanted = true
        handler.post { startScan() }
    }

    fun stop() {
        wanted = false
        handler.post {
            stopScan()
            handler.removeCallbacksAndMessages(null)
            closeGatt()
            onState("stopped")
        }
    }

    /** Position and next-turn updates. Old ones are dropped if the link is behind, and during a route upload. */
    fun sendLive(data: ByteArray) {
        handler.post {
            if (!ready || bulkCount > 0) return@post
            while (queue.size >= 2) queue.removeFirst()
            queue.addLast(Item(data, false))
            pump()
        }
    }

    /** Uploads a whole route, replacing anything queued. Chunk size follows the negotiated MTU. */
    fun sendRoute(points: List<LatLon>, traffic: ByteArray? = null) {
        handler.post {
            if (!ready) return@post
            queue.clear()
            val per = ((mtu - 3 - 3) / 8).coerceIn(1, 60)
            queue.addLast(Item(Pack.routeBegin(points.size), true))
            var i = 0
            while (i < points.size) {
                val n = minOf(per, points.size - i)
                queue.addLast(Item(Pack.routeChunk(i, points.subList(i, i + n)), true))
                i += n
            }
            if (traffic != null && traffic.any { it.toInt() != 0 }) {
                val tper = (mtu - 3 - 3).coerceIn(1, 200)
                var t = 0
                while (t < traffic.size) {
                    val n = minOf(tper, traffic.size - t)
                    queue.addLast(Item(Pack.traffic(t, traffic, t, n), true))
                    t += n
                }
            }
            queue.addLast(Item(Pack.routeEnd(), true))
            bulkCount = queue.size
            pump()
        }
    }

    /** A small setting change. Goes ahead of everything else and is not dropped when the link is busy. */
    fun sendControl(data: ByteArray) {
        handler.post {
            if (!ready) return@post
            ctlQueue.removeIf { it.data[0] == data[0] }     // a newer setting replaces an unsent older one (slider drags)
            ctlQueue.addLast(Item(data, false, false, true))
            pump()
        }
    }

    /** Low-priority upload (background roads). Replaces any earlier unsent background packets. */
    fun sendBackground(packets: List<ByteArray>) {
        handler.post {
            if (!ready) return@post
            bgQueue.clear()
            for (p in packets) bgQueue.addLast(Item(p, false, true))
            pump()
        }
    }

    // ---------------- scanning ----------------

    private val scanTimeout = Runnable {
        if (scanning) {
            stopScan()
            handler.postDelayed({ startScan() }, 1000)
        }
    }

    private fun startScan() {
        if (!wanted || gatt != null || scanning) return
        val ad = adapter
        val scanner = ad?.bluetoothLeScanner
        if (ad == null || !ad.isEnabled || scanner == null) {
            onState("Bluetooth is off")
            handler.postDelayed({ startScan() }, 3000)
            return
        }
        // A service-UUID filter is required for scanning to keep working with the screen off.
        val filters = listOf(ScanFilter.Builder().setServiceUuid(ParcelUuid(SVC)).build())
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        scanning = true
        onState("searching for RouteNav...")
        try {
            scanner.startScan(filters, settings, scanCb)
        } catch (e: Exception) {
            scanning = false
            onState("scan failed: ${e.message}")
            handler.postDelayed({ startScan() }, 3000)
            return
        }
        handler.postDelayed(scanTimeout, 12000)
    }

    private fun stopScan() {
        handler.removeCallbacks(scanTimeout)
        if (!scanning) return
        scanning = false
        try {
            adapter?.bluetoothLeScanner?.stopScan(scanCb)
        } catch (e: Exception) {
            // already stopped
        }
    }

    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            handler.post {
                if (!scanning || !wanted) return@post
                stopScan()
                onState("connecting...")
                gatt = result.device.connectGatt(ctx, false, gattCb, BluetoothDevice.TRANSPORT_LE)
            }
        }

        override fun onScanFailed(errorCode: Int) {
            handler.post {
                scanning = false
                onState("scan failed ($errorCode)")
                handler.postDelayed({ startScan() }, 3000)
            }
        }
    }

    // ---------------- connection ----------------

    private val gattCb = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            handler.post {
                if (g !== gatt) {
                    try {
                        g.close()
                    } catch (e: Exception) {
                        // ignore
                    }
                    return@post
                }
                if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                    onState("connected, negotiating...")
                    if (!g.requestMtu(247)) g.discoverServices()
                } else {
                    closeGatt()
                    onState("disconnected, reconnecting...")
                    if (wanted) handler.postDelayed({ startScan() }, 1500)
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, newMtu: Int, status: Int) {
            handler.post {
                if (g !== gatt) return@post
                if (status == BluetoothGatt.GATT_SUCCESS) mtu = newMtu
                g.discoverServices()
            }
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            handler.post {
                if (g !== gatt) return@post
                val ch = g.getService(SVC)?.getCharacteristic(RX)
                if (status != BluetoothGatt.GATT_SUCCESS || ch == null) {
                    onState("RouteNav service not found")
                    closeGatt()
                    handler.postDelayed({ startScan() }, 3000)
                    return@post
                }
                rx = ch
                ready = true
                onState("connected (MTU $mtu)")
                onReady()
            }
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            handler.post {
                writing = false
                pump()
            }
        }
    }

    private fun closeGatt() {
        ready = false
        rx = null
        mtu = 23
        queue.clear()
        bgQueue.clear()
        ctlQueue.clear()
        bulkCount = 0
        writing = false
        writeToken++
        try {
            gatt?.disconnect()
        } catch (e: Exception) {
            // ignore
        }
        try {
            gatt?.close()
        } catch (e: Exception) {
            // ignore
        }
        gatt = null
    }

    // ---------------- writing ----------------

    private fun doWrite(g: BluetoothGatt, ch: BluetoothGattCharacteristic, data: ByteArray): Boolean {
        return if (Build.VERSION.SDK_INT >= 33) {
            g.writeCharacteristic(ch, data, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE) ==
                    BluetoothStatusCodes.SUCCESS
        } else {
            writeLegacy(g, ch, data)
        }
    }

    @Suppress("DEPRECATION")
    private fun writeLegacy(g: BluetoothGatt, ch: BluetoothGattCharacteristic, data: ByteArray): Boolean {
        ch.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        ch.value = data
        return g.writeCharacteristic(ch)
    }

    private fun pump() {
        if (writing || !ready) return
        val item = ctlQueue.pollFirst() ?: queue.pollFirst() ?: bgQueue.pollFirst() ?: return
        if (item.bulk) bulkCount--
        val g = gatt
        val ch = rx
        if (g == null || ch == null) return
        writing = true
        val token = ++writeToken
        val ok = try {
            doWrite(g, ch, item.data)
        } catch (e: Exception) {
            false
        }
        if (!ok) {
            // The stack was busy: put it back and try again shortly.
            writing = false
            if (item.ctl) ctlQueue.addFirst(item) else if (item.bg) bgQueue.addFirst(item) else queue.addFirst(item)
            if (item.bulk) bulkCount++
            handler.postDelayed({ pump() }, 30)
            return
        }
        // Some phones never call onCharacteristicWrite for write-without-response, so don't wait forever.
        handler.postDelayed({
            if (writeToken == token && writing) {
                writing = false
                pump()
            }
        }, 250)
    }
}