package io.github.muntashirakon.adb;

import java.io.IOException;

final class AdbConnection {
    int getMaxData() throws IOException, InterruptedException, AdbPairingRequiredException {
        return 1024;
    }

    void sendPacket(byte[] packet) throws IOException {}
    void flushPacket() throws IOException {}
}
