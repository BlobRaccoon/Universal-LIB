package com.blobraccoon.universallib.launcher;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.stream.Stream;

public final class AdbCommandsTest {
    public static void main(String[] args) throws Exception {
        if (AdbCommands.port(" 65535 ") != 65535 || AdbCommands.port("1") != 1)
            throw new AssertionError("Valid ports rejected");
        for (String invalid : new String[]{"", "0", "65536", "-1", "abc", "1.0"}) {
            try {
                AdbCommands.port(invalid);
                throw new AssertionError("Invalid port accepted: " + invalid);
            } catch (IOException expected) {
                // Expected.
            }
        }
        if (!AdbCommands.pairingCode("001234") || AdbCommands.pairingCode("12345")
                || AdbCommands.pairingCode("12345a"))
            throw new AssertionError("Invalid pairing-code validation");

        String wrapped = AdbCommands.withExitMarker("printf 'quoted output'; false", "EXIT:");
        Process shell = new ProcessBuilder("sh", "-c", wrapped).start();
        String output = new String(shell.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
        if (shell.waitFor() != 0 || !output.equals("quoted output\nEXIT:1\n"))
            throw new AssertionError("Exit status not preserved: " + output);
        String root = AdbCommands.rootCommand("echo 'quoted'; exit 7");
        if (!root.contains("'echo '\\''quoted'\\''; exit 7'"))
            throw new AssertionError("Root command incorrectly quoted: " + root);

        String command = AdbCommands.overlayStatus("game'quoted");
        String fixture = "pidof() { [ \"$1\" = \"game'quoted\" ] && echo '123 456'; }; "
                + "logcat() { printf '%s\\n' \"$*\"; };\n";
        shell = new ProcessBuilder("sh", "-c", fixture + command).start();
        output = new String(shell.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
        if (shell.waitFor() != 0 || !output.equals("-d -t 200 --pid=123 -s UniversalLIB:V\n"))
            throw new AssertionError("Incorrect overlay log request: " + output);
        shell = new ProcessBuilder("sh", "-c", "pidof() { return 1; };\n" + command).start();
        output = new String(shell.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
        if (shell.waitFor() != 0 || !output.equals("Game process is not running.\n"))
            throw new AssertionError("Missing game process not reported: " + output);

        String fileCommand = AdbCommands.overlayStatusFile("game'quoted");
        if (!fileCommand.contains("game'\\''quoted/files/universal-lib-status.txt"))
            throw new AssertionError("Status path not quoted: " + fileCommand);
        if (!AdbCommands.clearOverlayStatusFile("a.b").equals(
                "if [ -e '/sdcard/Android/data/a.b/files/universal-lib-status.txt' ]; then : > "
                + "'/sdcard/Android/data/a.b/files/universal-lib-status.txt'; fi"))
            throw new AssertionError("Incorrect status reset command");
        if (AdbCommands.overlayState("Overlay swapchains and view space ready\n")
                != AdbCommands.OverlayState.WAITING
                || AdbCommands.overlayState("Overlay quad layers submitted successfully; "
                + "headset visibility is unverified\n") != AdbCommands.OverlayState.READY
                || AdbCommands.overlayState("ERROR: draw failed\n") != AdbCommands.OverlayState.ERROR
                || AdbCommands.overlayState("CANNOT RUN: test\n"
                + "Overlay quad layers submitted successfully\n") != AdbCommands.OverlayState.READY
                || AdbCommands.overlayState("Overlay quad layers submitted successfully\n"
                + "STOPPED: test\n") != AdbCommands.OverlayState.ERROR
                || AdbCommands.overlayState("[2026-01-01 01:02:03.123] "
                + "Overlay quad layers submitted successfully\n") != AdbCommands.OverlayState.READY)
            throw new AssertionError("Incorrect overlay status classification");

        String log = "[2026-01-01 01:02:03.123] Universal LIB 1.1.0 loaded\n"
                + "[2026-01-01 01:02:04.123] Hooked xrGetInstanceProcAddr\n"
                + "[2026-01-01 01:02:05.123] ERROR: surface failed\n"
                + "[2026-01-01 01:02:06.123] First xrEndFrame call reached hook\n";
        String checklist = AdbCommands.checklist(log, false);
        if (!checklist.contains("[x] Library loaded") || !checklist.contains("[x] OpenXR hooked")
                || !checklist.contains("[ ] Instance") || !checklist.contains("[x] Frames")
                || !checklist.contains("First reported failure at or before Instance "
                + "(may recover): ERROR: surface failed"))
            throw new AssertionError("Incorrect diagnostics checklist: " + checklist);

        Path temp = Files.createTempDirectory("ulib-adb-test-");
        Path config = temp.resolve("game's config.ini");
        Files.writeString(config, "x=0.25\nrenderer=auto\nvisible=0\nrenderer=gles\n");
        shell = new ProcessBuilder("sh", "-c",
                "set -eu\n" + AdbCommands.writeRendererPath(config.toString(), "surface")).start();
        if (shell.waitFor() != 0 || !Files.readString(config).equals(
                "x=0.25\nvisible=0\n\nrenderer=surface\n"))
            throw new AssertionError("Renderer update did not preserve configuration");
        try {
            AdbCommands.writeRendererPath(config.toString(), "gles;echo bad");
            throw new AssertionError("Unsafe renderer accepted");
        } catch (IllegalArgumentException expected) {
            // Expected.
        }
        Path status = temp.resolve("status log.txt");
        Files.writeString(status, "first launch\n");
        shell = new ProcessBuilder("sh", "-c", "set -eu\nexec 3>>" + "'" + status + "'\n"
                + AdbCommands.archiveStatusPath(status.toString()) + "\n"
                + "printf 'next launch\\n' >&3\n").start();
        if (shell.waitFor() != 0 || !Files.readString(status).equals("next launch\n"))
            throw new AssertionError("Status truncation broke the existing writer");
        try (Stream<Path> files = Files.list(temp)) {
            Path archive = files.filter(path -> path.getFileName().toString().startsWith(
                    "status log.txt.history.")).findFirst().orElseThrow();
            if (!Files.readString(archive).equals("first launch\n"))
                throw new AssertionError("Previous launch history not preserved");
            Files.delete(archive);
        }
        Files.delete(config);
        Files.delete(status);
        Files.delete(temp);
    }
}
