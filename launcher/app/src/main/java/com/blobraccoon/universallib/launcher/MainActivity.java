package com.blobraccoon.universallib.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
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
    private static final int BACKGROUND = Color.rgb(20, 16, 12);
    private static final int CARD = Color.rgb(37, 29, 20);
    private static final int ACCENT = Color.rgb(236, 194, 145);
    private static final int TEXT = Color.rgb(247, 239, 228);
    private static final int MUTED = Color.rgb(214, 204, 190);
    private final AtomicBoolean busy = new AtomicBoolean(false);
    private final List<Game> games = new ArrayList<>();
    private TextView status;
    private Spinner selector;
    private Button launchButton;
    private Button stopButton;
    private String launchedPackage;
    private LinearLayout homePanel;
    private LinearLayout toolsPanel;
    private Button homeTab;
    private Button toolsTab;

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
        layout.setBackgroundColor(BACKGROUND);
        layout.setPadding(dp(20), dp(16), dp(20), dp(16));

        TextView title = text("UNIVERSAL LIB", 24, ACCENT);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        layout.addView(title);

        TextView subtitle = text("QUEST LAUNCHER  /  EXPERIMENTAL", 12, MUTED);
        layout.addView(subtitle);

        LinearLayout tabs = new LinearLayout(this);
        tabs.setOrientation(LinearLayout.HORIZONTAL);
        homeTab = button("Launcher", false);
        toolsTab = button("Tools", false);
        tabs.addView(homeTab, new LinearLayout.LayoutParams(0, dp(52), 1));
        tabs.addView(toolsTab, new LinearLayout.LayoutParams(0, dp(52), 1));
        layout.addView(tabs);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(content);
        layout.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        homePanel = panel();
        content.addView(homePanel);
        homePanel.addView(text("Game overlay", 20, TEXT));
        TextView warning = text("Experimental: the overlay has crashed games before. "
                + "Use only with games that allow mods. Root is required.", 14, MUTED);
        warning.setPadding(0, dp(8), 0, dp(12));
        homePanel.addView(warning);

        selector = new Spinner(this);
        homePanel.addView(selector);
        populateGames();

        launchButton = button("Launch with FPS overlay", true);
        launchButton.setEnabled(!games.isEmpty());
        launchButton.setOnClickListener(v -> confirmLaunch());
        homePanel.addView(launchButton);

        stopButton = button("Stop launched game", false);
        stopButton.setEnabled(false);
        stopButton.setOnClickListener(v -> stopGame());
        homePanel.addView(stopButton);

        Button copyButton = button("Copy launcher status", false);
        copyButton.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("Universal LIB status", status.getText()));
        });
        homePanel.addView(copyButton);

        status = text("", 14, MUTED);
        status.setPadding(dp(12), dp(12), dp(12), dp(12));
        status.setBackground(rounded(BACKGROUND));
        status.setText(games.isEmpty() ? "No launchable games or apps found." : "Choose a game.");
        status.setTextIsSelectable(true);
        homePanel.addView(status);

        toolsPanel = panel();
        content.addView(toolsPanel);
        homeTab.setOnClickListener(v -> showTools(false));
        toolsTab.setOnClickListener(v -> {
            refreshTools();
            showTools(true);
        });
        showTools(false);
        setContentView(layout);
    }

    @Override public void onResume() {
        super.onResume();
        if (toolsPanel != null) refreshTools();
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private GradientDrawable rounded(int color) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(14));
        return shape;
    }

    private TextView text(String value, int size, int color) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private Button button(String label, boolean primary) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextColor(primary ? BACKGROUND : TEXT);
        button.setBackground(rounded(primary ? ACCENT : CARD));
        button.setMinHeight(dp(48));
        return button;
    }

    private LinearLayout panel() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(16), dp(16), dp(16), dp(16));
        panel.setBackground(rounded(CARD));
        return panel;
    }

    private void showTools(boolean tools) {
        homePanel.setVisibility(tools ? View.GONE : View.VISIBLE);
        toolsPanel.setVisibility(tools ? View.VISIBLE : View.GONE);
        homeTab.setTextColor(tools ? MUTED : ACCENT);
        toolsTab.setTextColor(tools ? ACCENT : MUTED);
    }

    private void refreshTools() {
        toolsPanel.removeAllViews();
        toolsPanel.addView(text("Tools", 20, TEXT));
        TextView description = text("Open an installed companion app. Unavailable apps are dimmed.",
                14, MUTED);
        description.setPadding(0, dp(8), 0, dp(12));
        toolsPanel.addView(description);
        addTool("Tiramisu", new String[]{"tir.am.isu"}, new String[]{"tiramisu"});
        addTool("SukiSU Nova", new String[]{"com.sukisu.nova", "com.sukisu.nova.pr"},
                new String[]{"sukisu", "sukisu nova"});
        addTool("KernelSU", new String[]{"me.weishu.kernelsu"}, new String[]{"kernelsu"});
        addTool("QuestPatcher", new String[]{}, new String[]{"questpatcher", "quest patcher"});
        TextView note = text("Official QuestPatcher runs on a computer, not on Quest.", 13, MUTED);
        note.setPadding(0, dp(12), 0, 0);
        toolsPanel.addView(note);
    }

    private void addTool(String label, String[] packages, String[] labels) {
        Intent intent = findTool(packages, labels);
        Button tool = button(label + (intent == null ? "  ·  Not found" : "  ·  Open"), false);
        tool.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        tool.setPadding(dp(16), 0, dp(16), 0);
        tool.setEnabled(intent != null);
        tool.setAlpha(intent == null ? 0.4f : 1f);
        if (intent != null) {
            tool.setOnClickListener(v -> {
                try {
                    startActivity(intent);
                } catch (ActivityNotFoundException | SecurityException error) {
                    status.setText("Could not open " + label + ": " + error.getMessage());
                    showTools(false);
                    refreshTools();
                }
            });
        }
        toolsPanel.addView(tool);
    }

    private Intent findTool(String[] packages, String[] labels) {
        PackageManager manager = getPackageManager();
        for (String packageName : packages) {
            Intent launch = manager.getLaunchIntentForPackage(packageName);
            if (launch != null) return launch;
        }
        for (String category : new String[]{Intent.CATEGORY_LAUNCHER, "com.oculus.intent.category.VR"}) {
            Intent query = new Intent(Intent.ACTION_MAIN).addCategory(category);
            for (ResolveInfo result : manager.queryIntentActivities(query, 0)) {
                if (result.activityInfo == null || !result.activityInfo.exported) continue;
                CharSequence appLabel = result.loadLabel(manager);
                if (appLabel == null) continue;
                for (String label : labels) {
                    if (label.equalsIgnoreCase(appLabel.toString().trim())) {
                        return new Intent(Intent.ACTION_MAIN).addCategory(category)
                                .setClassName(result.activityInfo.packageName, result.activityInfo.name)
                                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    }
                }
            }
        }
        return null;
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
                File injector = copyAsset("frida-inject");
                String command =
                        "set -eu\n"
                        + "dir=$(mktemp -d /data/local/tmp/universal-lib-launcher.XXXXXXXX)\n"
                        + "trap 'rm -f \"$dir/libuniversal_lib.so\" \"$dir/load_overlay.js\" \"$dir/frida-inject\"; rmdir \"$dir\"' EXIT\n"
                        + "chmod 0755 \"$dir\"\n"
                        + "cp " + quote(library.getAbsolutePath()) + " \"$dir/libuniversal_lib.so\"\n"
                        + "cp " + quote(script.getAbsolutePath()) + " \"$dir/load_overlay.js\"\n"
                        + "cp " + quote(injector.getAbsolutePath()) + " \"$dir/frida-inject\"\n"
                        + "chmod 0644 \"$dir/libuniversal_lib.so\" \"$dir/load_overlay.js\"\n"
                        + "chmod 0755 \"$dir/frida-inject\"\n"
                        + "params=$(printf '{\"library\":\"%s/libuniversal_lib.so\"}' \"$dir\")\n"
                        + "echo 'Universal LIB: starting injector'\n"
                        + "\"$dir/frida-inject\" -f " + quote(game.packageName)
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
