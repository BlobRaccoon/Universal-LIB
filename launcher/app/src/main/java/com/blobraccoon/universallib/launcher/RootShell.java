package com.blobraccoon.universallib.launcher;

import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

final class RootShell {
    interface Starter {
        Process start(String executable, String command) throws IOException;
    }

    private static final String[] SU_PATHS = {"/system/bin/su", "/system/xbin/su", "su"};
    private static final String MISSING = "The launcher cannot start su, even if it is allowed "
            + "in the root manager. Root may be active only for a different process or su may "
            + "not be exposed to this app. Check Tiramisu's root status and SukiSU Nova's su "
            + "compatibility setting.";

    private RootShell() {}

    static Process start(String command) throws IOException {
        Process process = start(command, (executable, script) -> {
            ProcessBuilder builder = "/system/bin/sh".equals(executable)
                    ? new ProcessBuilder(executable, "-c", script)
                    : new ProcessBuilder(executable);
            return builder.redirectErrorStream(true).start();
        });
        try {
            sendCommand(process.getOutputStream(), command);
            return process;
        } catch (IOException error) {
            process.destroy();
            throw error;
        }
    }

    static Process start(String command, Starter starter) throws IOException {
        IOException missing = null;
        for (String path : SU_PATHS) {
            try {
                return starter.start(path, command);
            } catch (IOException error) {
                String message = error.getMessage();
                if (message == null || !message.contains("error=2")) throw error;
                missing = error;
            }
        }
        try {
            return starter.start("/system/bin/sh", "exec /system/bin/su");
        } catch (IOException error) {
            error.addSuppressed(missing);
            throw new IOException(MISSING + " Shell launch failed: " + error.getMessage(), error);
        }
    }

    static void sendCommand(OutputStream output, String command) throws IOException {
        try (OutputStream stream = output) {
            stream.write((command + "\nexit $?\n").getBytes(StandardCharsets.UTF_8));
            stream.flush();
        }
    }
}
