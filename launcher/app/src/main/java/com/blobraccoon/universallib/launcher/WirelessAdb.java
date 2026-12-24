package com.blobraccoon.universallib.launcher;

import android.content.Context;
import android.os.Build;
import android.util.AtomicFile;

import androidx.annotation.NonNull;

import org.bouncycastle.asn1.x500.X500Name;
import org.bouncycastle.cert.jcajce.JcaX509CertificateConverter;
import org.bouncycastle.cert.jcajce.JcaX509v3CertificateBuilder;
import org.bouncycastle.jce.provider.BouncyCastleProvider;
import org.bouncycastle.operator.jcajce.JcaContentSignerBuilder;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Provider;
import java.security.SecureRandom;
import java.security.cert.Certificate;
import java.util.Date;
import java.util.UUID;
import java.util.concurrent.TimeUnit;

import io.github.muntashirakon.adb.AbsAdbConnectionManager;
import io.github.muntashirakon.adb.AdbStream;

final class WirelessAdb extends AbsAdbConnectionManager {
    private static final String HOST = "127.0.0.1";
    private static final char[] STORE_PASSWORD = new char[0];
    private final PrivateKey key;
    private final Certificate certificate;

    static final class Result {
        final int exitCode;
        final String output;

        Result(int exitCode, String output) {
            this.exitCode = exitCode;
            this.output = output;
        }
    }

    WirelessAdb(Context context) throws Exception {
        File file = new File(context.getFilesDir(), "wireless-adb-identity.p12");
        KeyStore store = KeyStore.getInstance("PKCS12");
        if (file.exists()) {
            try (FileInputStream input = new FileInputStream(file)) {
                store.load(input, STORE_PASSWORD);
            }
        } else {
            store.load(null, STORE_PASSWORD);
            KeyPairGenerator generator = KeyPairGenerator.getInstance("RSA");
            generator.initialize(2048);
            KeyPair pair = generator.generateKeyPair();
            Provider provider = new BouncyCastleProvider();
            X500Name name = new X500Name("CN=Universal LIB Launcher");
            long now = System.currentTimeMillis();
            Certificate cert = new JcaX509CertificateConverter().setProvider(provider).getCertificate(
                    new JcaX509v3CertificateBuilder(name,
                            new BigInteger(128, new SecureRandom()).add(BigInteger.ONE),
                            new Date(now - 86400000L), new Date(now + 315360000000L),
                            name, pair.getPublic())
                            .build(new JcaContentSignerBuilder("SHA256withRSA")
                                    .setProvider(provider).build(pair.getPrivate())));
            store.setKeyEntry("adb", pair.getPrivate(), STORE_PASSWORD, new Certificate[]{cert});
            AtomicFile atomic = new AtomicFile(file);
            FileOutputStream output = atomic.startWrite();
            try {
                store.store(output, STORE_PASSWORD);
                atomic.finishWrite(output);
            } catch (Exception error) {
                atomic.failWrite(output);
                throw error;
            }
        }
        key = (PrivateKey) store.getKey("adb", STORE_PASSWORD);
        certificate = store.getCertificate("adb");
        if (key == null || certificate == null) throw new IOException("ADB identity is incomplete.");
        setHostAddress(HOST);
        setApi(Build.VERSION.SDK_INT);
        setTimeout(10, TimeUnit.SECONDS);
        setThrowOnUnauthorised(true);
    }

    @NonNull @Override protected PrivateKey getPrivateKey() { return key; }
    @NonNull @Override protected Certificate getCertificate() { return certificate; }
    @NonNull @Override protected String getDeviceName() { return "Universal LIB Launcher"; }

    synchronized void pairLocal(int port, String code) throws Exception {
        if (Build.VERSION.SDK_INT < 30) {
            throw new IOException("Wireless debugging pairing requires Android 11 or later.");
        }
        if (!AdbCommands.pairingCode(code)) throw new IOException("Enter the six-digit pairing code.");
        pair(HOST, validPort(port), code);
    }

    synchronized void connectLocal(int port) throws Exception {
        if (!connect(HOST, validPort(port))) throw new IOException("ADB connection timed out.");
        Result result = execute("id -u");
        if (result.exitCode != 0 || !result.output.trim().matches("[0-9]+")) {
            disconnect();
            throw new IOException("ADB connected but the shell did not respond correctly.");
        }
    }

    synchronized Result executeRoot(String command) throws IOException, InterruptedException {
        return execute(AdbCommands.rootCommand(command));
    }

    private Result execute(String command) throws IOException, InterruptedException {
        if (!isConnected()) throw new IOException("Wireless ADB is disconnected.");
        String marker = "ULIB_EXIT_" + UUID.randomUUID().toString().replace("-", "") + ":";
        String wrapped = AdbCommands.withExitMarker(command, marker);
        StringBuilder output = new StringBuilder();
        try (AdbStream stream = openStream("shell:" + wrapped);
             BufferedReader reader = new BufferedReader(new InputStreamReader(
                     stream.openInputStream(), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (line.startsWith(marker)) {
                    try {
                        return new Result(Integer.parseInt(line.substring(marker.length())), output.toString());
                    } catch (NumberFormatException error) {
                        throw new IOException("Invalid ADB shell exit status.", error);
                    }
                }
                if (output.length() < 16000) output.append(line).append('\n');
            }
        }
        throw new IOException("ADB shell closed before reporting its exit status.");
    }

    private static int validPort(int port) throws IOException {
        if (port < 1 || port > 65535) throw new IOException("Enter a valid port (1-65535).");
        return port;
    }
}
