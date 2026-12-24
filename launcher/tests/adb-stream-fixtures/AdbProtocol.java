package io.github.muntashirakon.adb;

final class AdbProtocol {
    static byte[] generateReady(int localId, int remoteId) { return new byte[0]; }
    static byte[] generateClose(int localId, int remoteId) { return new byte[0]; }
    static byte[] generateWrite(int localId, int remoteId, byte[] bytes, int offset, int length) {
        return new byte[0];
    }
}
