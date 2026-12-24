package com.blobraccoon.universallib.launcher;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.net.wifi.WifiManager;

import java.io.IOException;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.net.SocketException;
import java.util.ArrayDeque;
import java.util.Queue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

final class LocalAdbDiscovery {
    private LocalAdbDiscovery() {}

    static int findPort(Context context, String serviceType) throws IOException, InterruptedException {
        NsdManager nsd = (NsdManager) context.getSystemService(Context.NSD_SERVICE);
        WifiManager wifi = (WifiManager) context.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (nsd == null || wifi == null) throw new IOException("Network discovery is unavailable.");
        WifiManager.MulticastLock lock = wifi.createMulticastLock("universal-lib-adb-discovery");
        lock.setReferenceCounted(false);
        CountDownLatch done = new CountDownLatch(1);
        AtomicInteger result = new AtomicInteger(-1);
        AtomicInteger failure = new AtomicInteger(-1);
        Queue<NsdServiceInfo> pending = new ArrayDeque<>();
        Object guard = new Object();
        boolean[] resolving = {false};
        boolean[] stopped = {false};
        boolean[] started = {false};

        class Resolver implements NsdManager.ResolveListener {
            void next() {
                synchronized (guard) {
                    if (stopped[0] || resolving[0] || pending.isEmpty()) return;
                    resolving[0] = true;
                    try {
                        nsd.resolveService(pending.remove(), this);
                    } catch (IllegalArgumentException error) {
                        resolving[0] = false;
                        failure.set(-2);
                        done.countDown();
                    }
                }
            }

            @Override public void onResolveFailed(NsdServiceInfo info, int errorCode) {
                synchronized (guard) { resolving[0] = false; }
                next();
            }

            @Override public void onServiceResolved(NsdServiceInfo info) {
                InetAddress address = info.getHost();
                try {
                    if (address != null && (address.isLoopbackAddress()
                            || NetworkInterface.getByInetAddress(address) != null)
                            && info.getPort() > 0 && info.getPort() <= 65535) {
                        result.compareAndSet(-1, info.getPort());
                        done.countDown();
                    }
                } catch (SocketException error) {
                    failure.set(-2);
                    done.countDown();
                }
                synchronized (guard) { resolving[0] = false; }
                next();
            }
        }
        Resolver resolver = new Resolver();
        NsdManager.DiscoveryListener listener = new NsdManager.DiscoveryListener() {
            @Override public void onDiscoveryStarted(String type) {
                synchronized (guard) {
                    started[0] = true;
                    if (stopped[0]) nsd.stopServiceDiscovery(this);
                }
            }
            @Override public void onStartDiscoveryFailed(String type, int errorCode) {
                failure.set(errorCode);
                done.countDown();
            }
            @Override public void onDiscoveryStopped(String type) {}
            @Override public void onStopDiscoveryFailed(String type, int errorCode) {
                android.util.Log.w("UniversalLIB", "Stopping discovery failed: " + errorCode);
            }
            @Override public void onServiceFound(NsdServiceInfo info) {
                synchronized (guard) { if (!stopped[0]) pending.add(info); }
                resolver.next();
            }
            @Override public void onServiceLost(NsdServiceInfo info) {}
        };
        lock.acquire();
        try {
            nsd.discoverServices(serviceType, NsdManager.PROTOCOL_DNS_SD, listener);
            if (!done.await(12, TimeUnit.SECONDS)) {
                throw new IOException("Could not discover this headset. Use manual ports below.");
            }
            if (result.get() == -1) {
                throw new IOException("Discovery failed (" + failure.get() + "). Use manual ports below.");
            }
            return result.get();
        } finally {
            synchronized (guard) {
                stopped[0] = true;
                if (started[0]) {
                    try {
                        nsd.stopServiceDiscovery(listener);
                    } catch (IllegalArgumentException error) {
                        android.util.Log.w("UniversalLIB", "Discovery already stopped", error);
                    }
                }
            }
            lock.release();
        }
    }
}
