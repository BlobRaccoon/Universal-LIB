package com.blobraccoon.universallib.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.Bundle;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.atomic.AtomicBoolean;

public final class MainActivity extends Activity {
    private static final String INJECTOR = "/data/local/tmp/.tiramisu/frida-inject";
    private final AtomicBoolean busy = new AtomicBoolean(false);
    private final List<Game> games = new ArrayList<>();
    private TextView status;
    private Spinner selector;
    private Button launchButton;
    private Button stopButton;
    private String launchedPackage;

    private static final class Game {
        final String label;
        final String packageName;

        Game(String label, String packageName) {
            this.label = label;
            this.packageName = packageName;
        }

        @Override public String toString() {
            return label + " (" + packageName + ")";
        }
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        int padding = (int) (16 * getResources().getDisplayMetrics().density);
        layout.setPadding(padding, padding, padding, padding);

        TextView title = new TextView(this);
        title.setText("Universal LIB Launcher — prototype");
        title.setTextSize(22);
        layout.addView(title);

        TextView warning = new TextView(this);
        warning.setText("Use only with games that allow mods. The experimental overlay has "
                + "previously crashed Lethal Ape Redux. No game files are modified. "
                + "Tiramisu root and its staged Frida injector are required.");
        layout.addView(warning);

        selector = new Spinner(this);
        layout.addView(selector);
        populateGames();

        launchButton = new Button(this);
        launchButton.setText("Launch with FPS overlay");
        launchButton.setEnabled(!games.isEmpty());
        launchButton.setOnClickListener(v -> confirmLaunch());
        layout.addView(launchButton);

        stopButton = new Button(this);
        stopButton.setText("Stop launched game");
        stopButton.setEnabled(false);
        stopButton.setOnClickListener(v -> stopGame());
        layout.addView(stopButton);

        Button copyButton = new Button(this);
        copyButton.setText("Copy launcher status");
        copyButton.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("Universal LIB status", status.getText()));
        });
        layout.addView(copyButton);

        status = new TextView(this);
        status.setText(games.isEmpty() ? "No launchable games or apps found." : "Choose a game.");
        status.setTextIsSelectable(true);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(status);
        layout.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(layout);
    }

    private void populateGames() {
        PackageManager manager = getPackageManager();
        Map<String, Game> found = new LinkedHashMap<>();
        for (String category : new String[]{Intent.CATEGORY_LAUNCHER, "com.oculus.intent.category.VR"}) {
            Intent intent = new Intent(Intent.ACTION_MAIN).addCategory(category);
            for (ResolveInfo result : manager.queryIntentActivities(intent, 0)) {
                if (result.activityInfo == null) continue;
                String name = result.activityInfo.packageName;
                if (name.equals(getPackageName())) continue;
                CharSequence label = result.loadLabel(manager);
                found.put(name, new Game(label == null ? name : label.toString(), name));
            }
        }
        games.addAll(found.values());
        Collections.sort(games, Comparator.comparing(game -> game.label.toLowerCase(java.util.Locale.ROOT)));
        ArrayAdapter<Game> adapter = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_item, games);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        selector.setAdapter(adapter);
    }

    private void confirmLaunch() {
        Game game = (Game) selector.getSelectedItem();
        if (game == null) return;
        if (!game.packageName.matches("[A-Za-z0-9_]+(\\.[A-Za-z0-9_]+)+")) {
            status.setText("Invalid package name; refusing to run a root command.");
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle("Launch " + game.label + "?")
                .setMessage("This loads experimental code into the selected game. "
                        + "It may crash. Only continue if the game permits modding. "
                        + "Approve the root prompt if you trust this app.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Launch", (dialog, which) -> launch(game))
                .show();
    }

    private void launch(Game game) {
        if (!busy.compareAndSet(false, true)) return;
        launchButton.setEnabled(false);
        stopButton.setEnabled(false);
        status.setText("Preparing prototype. Approve the root request if prompted.\n");
        new Thread(() -> {
            try {
                File library = copyAsset("libuniversal_lib.so");
                File script = copyAsset("load_overlay.js");
                String command =
                        "set -eu\n"
                        + "if [ ! -x " + quote(INJECTOR) + " ]; then "
                        + "echo 'ERROR: Tiramisu injector not found; start its scripts feature first'; exit 10; fi\n"
                        + "dir=$(mktemp -d /data/local/tmp/universal-lib-launcher.XXXXXXXX)\n"
                        + "trap 'rm -f \"$dir/libuniversal_lib.so\" \"$dir/load_overlay.js\"; rmdir \"$dir\"' EXIT\n"
                        + "chmod 0755 \"$dir\"\n"
                        + "cp " + quote(library.getAbsolutePath()) + " \"$dir/libuniversal_lib.so\"\n"
                        + "cp " + quote(script.getAbsolutePath()) + " \"$dir/load_overlay.js\"\n"
                        + "chmod 0644 \"$dir/libuniversal_lib.so\" \"$dir/load_overlay.js\"\n"
                        + "params=$(printf '{\"library\":\"%s/libuniversal_lib.so\"}' \"$dir\")\n"
                        + "echo 'Universal LIB: starting injector'\n"
                        + quote(INJECTOR) + " -f " + quote(game.packageName)
                        + " -s \"$dir/load_overlay.js\" -P \"$params\" -e\n";
                Process process = new ProcessBuilder("su", "-c", command).redirectErrorStream(true).start();
                StringBuilder output = new StringBuilder();
                try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                        process.getInputStream(), StandardCharsets.UTF_8))) {
                    String line;
                    while ((line = reader.readLine()) != null) {
                        if (output.length() < 16000) output.append(line).append('\n');
                    }
                }
                int exit = process.waitFor();
                String message = output.toString();
                boolean loaded = exit == 0 && message.contains("Universal LIB loaded:");
                boolean attempted = message.contains("Universal LIB: starting injector");
                runOnUiThread(() -> {
                    launchedPackage = attempted ? game.packageName : null;
                    status.setText((loaded ? "Overlay load reported. Check the game; rendering is unverified.\n"
                            : "Launch or overlay loading was not confirmed. Exit " + exit
                            + ". The game may still be running; use Stop if needed.\n")
                            + message);
                    stopButton.setEnabled(launchedPackage != null);
                });
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                runOnUiThread(() -> status.setText("ERROR: " + error.getMessage()));
            } finally {
                busy.set(false);
                runOnUiThread(() -> launchButton.setEnabled(!games.isEmpty()));
            }
        }, "overlay-launch").start();
    }

    private void stopGame() {
        String target = launchedPackage;
        if (target == null || !busy.compareAndSet(false, true)) return;
        stopButton.setEnabled(false);
        new Thread(() -> {
            try {
                Process process = new ProcessBuilder("su", "-c", "am force-stop " + quote(target))
                        .redirectErrorStream(true).start();
                StringBuilder output = new StringBuilder();
                try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                        process.getInputStream(), StandardCharsets.UTF_8))) {
                    String line;
                    while ((line = reader.readLine()) != null) output.append(line).append('\n');
                }
                int exit = process.waitFor();
                runOnUiThread(() -> {
                    status.setText(exit == 0 ? "Stopped " + target : "ERROR stopping game: " + output);
                    if (exit == 0) launchedPackage = null;
                    else stopButton.setEnabled(true);
                });
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                runOnUiThread(() -> {
                    status.setText("ERROR stopping game: " + error.getMessage());
                    stopButton.setEnabled(true);
                });
            } finally {
                busy.set(false);
            }
        }, "overlay-stop").start();
    }

    private File copyAsset(String name) throws IOException {
        File destination = new File(getFilesDir(), name);
        try (InputStream input = getAssets().open(name);
             FileOutputStream output = new FileOutputStream(destination)) {
            byte[] buffer = new byte[16384];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
        }
        return destination;
    }

    private static String quote(String text) {
        return "'" + text.replace("'", "'\\''") + "'";
    }
}
