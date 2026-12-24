package com.blobraccoon.universallib.launcher;

import java.io.IOException;

final class RootShell {
    interface Starter {
        Process start(String executable, String command) throws IOException;
    }

    private static final String[] SU_PATHS = {"/system/bin/su", "/system/xbin/su", "su"};
    private static final String MISSING = "Root command (su) was not found. Make sure root is "
            + "active in Tiramisu and allow Universal LIB Launcher in SukiSU Nova. "
            + "A root shell available to another app does not guarantee access for this app.";

    private RootShell() {}

    static Process start(String command) throws IOException {
        return start(command, (executable, script) -> new ProcessBuilder(executable, "-c", script)
                .redirectErrorStream(true).start());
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
        throw new IOException(MISSING, missing);
    }
}
