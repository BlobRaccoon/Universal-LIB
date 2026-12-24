package com.blobraccoon.universallib.launcher;

import java.io.IOException;
import java.nio.charset.StandardCharsets;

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
    }
}
