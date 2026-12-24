package io.github.muntashirakon.adb;

import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

public final class AdbStreamTest {
    public static void main(String[] args) throws Exception {
        AdbStream queued = new AdbStream(new AdbConnection(), 1);
        queued.addPayload("hello".getBytes(StandardCharsets.UTF_8));
        queued.notifyClose(true);
        assertReadToEnd(queued.openInputStream(), "hello");

        AdbStream buffered = new AdbStream(new AdbConnection(), 2);
        buffered.addPayload("hello".getBytes(StandardCharsets.UTF_8));
        InputStream input = buffered.openInputStream();
        byte[] first = new byte[2];
        if (input.read(first) != 2) throw new AssertionError("Expected first two bytes");
        buffered.notifyClose(true);
        assertReadToEnd(input, "llo");
    }

    private static void assertReadToEnd(InputStream input, String expected) throws Exception {
        ExecutorService worker = Executors.newSingleThreadExecutor();
        try {
            Future<String> result = worker.submit(
                    () -> new String(input.readAllBytes(), StandardCharsets.UTF_8));
            if (!expected.equals(result.get(2, TimeUnit.SECONDS)))
                throw new AssertionError("Buffered output was lost");
        } finally {
            worker.shutdownNow();
        }
    }
}
