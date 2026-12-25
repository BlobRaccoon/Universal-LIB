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
                + "else logcat -d --pid=\"$1\" -s UniversalLIB:V | tail -n 100; fi";
    }

    static String overlayStatusFile(String packageName) {
        String path = "/sdcard/Android/data/" + packageName + "/files/universal-lib-status.txt";
        return "if [ -e " + quote(path) + " ]; then tail -c 12000 " + quote(path)
                + "; else echo 'Waiting for overlay status file.'; fi";
    }

    static String clearOverlayStatusFile(String packageName) {
        return clearStatusPath("/sdcard/Android/data/" + packageName
                + "/files/universal-lib-status.txt");
    }

    static String archiveOverlayStatusFile(String packageName) {
        return archiveStatusPath("/sdcard/Android/data/" + packageName
                + "/files/universal-lib-status.txt");
    }

    static String clearStatusPath(String file) {
        String path = quote(file);
        return "if [ -e " + path + " ]; then : > " + path + "; fi";
    }

    static String archiveStatusPath(String file) {
        String path = quote(file);
        return "if [ -s " + path + " ]; then history=$(mktemp " + path
                + ".history.XXXXXXXX); cat " + path + " > \"$history\"; fi\n"
                + clearStatusPath(file);
    }

    static String writeRenderer(String packageName, String renderer) {
        return writeRendererPath("/sdcard/Android/data/" + packageName
                + "/files/universal-lib.ini", renderer);
    }

    static String writeRendererPath(String path, String renderer) {
        if (!renderer.equals("auto") && !renderer.equals("surface") && !renderer.equals("gles"))
            throw new IllegalArgumentException("Invalid renderer");
        String file = quote(path);
        return "file=" + file + "\n"
                + "mkdir -p \"$(dirname \"$file\")\"\n"
                + "tmp=$(mktemp \"${file}.tmp.XXXXXXXX\")\n"
                + "trap 'rm -f \"$tmp\"' EXIT\n"
                + "if [ -f \"$file\" ]; then sed '/^renderer=/d' \"$file\" > \"$tmp\"; fi\n"
                + "printf '\\nrenderer=%s\\n' " + quote(renderer) + " >> \"$tmp\"\n"
                + "cat \"$tmp\" > \"$file\"\n";
    }

    enum OverlayState { WAITING, READY, ERROR }

    static String statusMessage(String line) {
        return line.replaceFirst("^\\[[^]]+\\] ", "");
    }

    static OverlayState overlayState(String output) {
        OverlayState state = OverlayState.WAITING;
        for (String line : output.split("\n")) {
            line = statusMessage(line);
            if (line.startsWith("Overlay quad layers submitted successfully"))
                state = OverlayState.READY;
            else if (line.startsWith("CANNOT RUN") || line.startsWith("STOPPED")
                    || line.startsWith("ERROR"))
                state = OverlayState.ERROR;
        }
        return state;
    }

    static String checklist(String output, boolean libraryLoaded) {
        String[] labels = {"Library loaded", "OpenXR hooked", "Instance", "Session",
                "Swapchains", "Frames", "Layers submitted"};
        String[] markers = {"Universal LIB 1.1.0 loaded", "Hooked xrGetInstanceProcAddr",
                "OpenXR instance created", "OpenXR session created",
                "Overlay swapchains and view space ready", "First xrEndFrame call reached hook",
                "Overlay quad layers submitted successfully"};
        boolean[] seen = new boolean[labels.length];
        seen[0] = libraryLoaded;
        String firstError = null;
        for (String raw : output.split("\n")) {
            String line = statusMessage(raw);
            for (int i = 0; i < markers.length; ++i)
                if (line.startsWith(markers[i])) seen[i] = true;
            if (firstError == null && (line.startsWith("ERROR") || line.startsWith("CANNOT RUN")
                    || line.startsWith("STOPPED"))) {
                int step = 0;
                while (step < seen.length && seen[step]) ++step;
                String stage = step < labels.length ? labels[step] : "after layer submission";
                firstError = "First reported failure at or before " + stage
                        + " (may recover): " + line;
            }
        }
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < labels.length; ++i)
            text.append(seen[i] ? "[x] " : "[ ] ").append(labels[i]).append('\n');
        if (firstError != null) text.append(firstError);
        else text.append("First reported failure: none; unchecked steps are not yet confirmed.");
        return text.toString();
    }

    private static String quote(String text) {
        return "'" + text.replace("'", "'\\''") + "'";
    }
}
