package com.blobraccoon.universallib.launcher;

import java.io.IOException;
import java.io.ByteArrayOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class RootShellTest {
    public static void main(String[] args) throws Exception {
        List<String> attempted = new ArrayList<>();
        RootShell.start("id", (path, command) -> {
            attempted.add(path);
            if (!"id".equals(command)) throw new AssertionError("Command changed");
            if (attempted.size() < 2) throw new IOException("error=2, No such file");
            return null;
        });
        if (!attempted.equals(Arrays.asList("/system/bin/su", "/system/xbin/su")))
            throw new AssertionError(attempted);

        attempted.clear();
        List<String> commands = new ArrayList<>();
        RootShell.start("echo 'quoted'", (path, command) -> {
            attempted.add(path);
            commands.add(command);
            if (!path.equals("/system/bin/sh")) throw new IOException("error=2, No such file");
            return null;
        });
        if (!attempted.equals(Arrays.asList("/system/bin/su", "/system/xbin/su", "su",
                "/system/bin/sh"))) throw new AssertionError(attempted);
        if (!commands.get(3).equals("exec /system/bin/su"))
            throw new AssertionError(commands.get(3));
        ByteArrayOutputStream input = new ByteArrayOutputStream();
        RootShell.sendCommand(input, "echo 'quoted'");
        if (!new String(input.toByteArray(), StandardCharsets.UTF_8)
                .equals("echo 'quoted'\nexit $?\n")) throw new AssertionError(input);

        Process shell = new ProcessBuilder("sh").start();
        RootShell.sendCommand(shell.getOutputStream(), "printf 'a b'; false");
        String output = new String(shell.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
        if (!output.equals("a b") || shell.waitFor() != 1)
            throw new AssertionError("Interactive command output or exit status incorrect");

        attempted.clear();
        try {
            RootShell.start("id", (path, command) -> {
                attempted.add(path);
                throw new IOException("error=2, No such file");
            });
            throw new AssertionError("Missing su was not reported");
        } catch (IOException error) {
            if (!error.getMessage().contains("cannot start su"))
                throw new AssertionError(error);
            if (!attempted.equals(Arrays.asList("/system/bin/su", "/system/xbin/su", "su",
                    "/system/bin/sh")))
                throw new AssertionError(attempted);
        }

        attempted.clear();
        try {
            RootShell.start("id", (path, command) -> {
                attempted.add(path);
                throw new IOException("error=13, Permission denied");
            });
            throw new AssertionError("Permission failure was not reported");
        } catch (IOException error) {
            if (!error.getMessage().contains("Permission denied") || attempted.size() != 1)
                throw new AssertionError(error);
        }
    }
}
