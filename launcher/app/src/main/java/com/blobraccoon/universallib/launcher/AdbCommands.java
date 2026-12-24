package com.blobraccoon.universallib.launcher;

import java.io.IOException;

final class AdbCommands {
    private AdbCommands() {}

    static int port(String value) throws IOException {
        try {
            int port = Integer.parseInt(value.trim());
            if (port >= 1 && port <= 65535) return port;
        } catch (NumberFormatException ignored) {
            // Report the same validation message for empty and malformed input.
        }
        throw new IOException("Enter a valid port between 1 and 65535.");
    }

    static boolean pairingCode(String value) {
        return value.matches("[0-9]{6}");
    }

    static String rootCommand(String command) {
        return "if [ \"$(id -u)\" = 0 ]; then /system/bin/sh -c "
                + quote(command) + "; else /system/bin/su -c " + quote(command) + "; fi";
    }

    static String withExitMarker(String command, String marker) {
        return command + "\nrc=$?\nprintf '\\n" + marker + "%s\\n' \"$rc\"\n";
    }

    static String overlayStatus(String packageName) {
        return "set -- $(pidof " + quote(packageName) + ")\n"
                + "if [ \"$#\" -eq 0 ]; then echo 'Game process is not running.'; "
                + "else logcat -d -t 200 --pid=\"$1\" -s UniversalLIB:V; fi";
    }

    static String overlayStatusFile(String packageName) {
        String path = "/sdcard/Android/data/" + packageName + "/files/universal-lib-status.txt";
        return "if [ -e " + quote(path) + " ]; then cat " + quote(path)
                + "; else echo 'Waiting for overlay status file.'; fi";
    }

    static String clearOverlayStatusFile(String packageName) {
        return "rm -f " + quote("/sdcard/Android/data/" + packageName
                + "/files/universal-lib-status.txt");
    }

    enum OverlayState { WAITING, READY, ERROR }

    static OverlayState overlayState(String output) {
        OverlayState state = OverlayState.WAITING;
        for (String line : output.split("\n")) {
            if (line.startsWith("Overlay quad layers submitted successfully"))
                state = OverlayState.READY;
            else if (line.startsWith("CANNOT RUN") || line.startsWith("STOPPED")
                    || line.startsWith("ERROR"))
                state = OverlayState.ERROR;
        }
        return state;
    }

    private static String quote(String text) {
        return "'" + text.replace("'", "'\\''") + "'";
    }
}
