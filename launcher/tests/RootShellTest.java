package com.blobraccoon.universallib.launcher;

import java.io.IOException;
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
        try {
            RootShell.start("id", (path, command) -> {
                attempted.add(path);
                throw new IOException("error=2, No such file");
            });
            throw new AssertionError("Missing su was not reported");
        } catch (IOException error) {
            if (!error.getMessage().contains("Root command (su) was not found"))
                throw new AssertionError(error);
            if (!attempted.equals(Arrays.asList("/system/bin/su", "/system/xbin/su", "su")))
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
