package com.blobraccoon.universallib.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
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
    private static final int BACKGROUND = Color.rgb(0, 0, 0);
    private static final int CARD = Color.rgb(27, 31, 42);
    private static final int CARD_HIGH = Color.rgb(27, 31, 42);
    private static final int OUTLINE = Color.rgb(86, 97, 127);
    private static final int ACCENT = Color.rgb(53, 196, 90);
    private static final int ON_ACCENT = Color.rgb(16, 20, 31);
    private static final int ROOT = Color.rgb(155, 123, 255);
    private static final int FAIL = Color.rgb(255, 90, 82);
    private static final int TEXT = Color.WHITE;
    private static final int MUTED = Color.rgb(202, 209, 224);
    private static final String ROOT_CHECK = "if [ \"$(id -u)\" != 0 ]; then "
            + "echo 'ERROR: su did not provide root. Check root access for Universal LIB Launcher.'; "
            + "exit 13; fi\n";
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
    private Typeface headingFont;
    private Typeface bodyFont;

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
        headingFont = Typeface.createFromAsset(getAssets(), "fonts/ChakraPetch-Bold.ttf");
        bodyFont = Typeface.createFromAsset(getAssets(), "fonts/AtkinsonHyperlegible-Regular.ttf");
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        getWindow().getDecorView().setBackgroundColor(BACKGROUND);
        layout.setBackground(new ControllerPattern(this, headingFont));
        layout.setPadding(dp(24), dp(20), dp(24), dp(20));

        TextView title = text("UNIVERSAL LIB", 28, TEXT);
        title.setTypeface(headingFont);
        title.setBackgroundColor(BACKGROUND);
        layout.addView(title);

        View titleRule = new View(this);
        titleRule.setBackgroundColor(ACCENT);
        layout.addView(titleRule, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(6)));
        TextView subtitle = text("QUEST LAUNCHER  /  EXPERIMENTAL", 12, MUTED);
        subtitle.setBackgroundColor(BACKGROUND);
        subtitle.setPadding(0, dp(8), 0, dp(12));
        layout.addView(subtitle);

        LinearLayout tabs = new LinearLayout(this);
        tabs.setOrientation(LinearLayout.HORIZONTAL);
        homeTab = button("Launcher", false);
        toolsTab = button("Tools", false);
        LinearLayout.LayoutParams firstTab = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
        firstTab.setMargins(0, 0, dp(6), 0);
        LinearLayout.LayoutParams secondTab = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
        secondTab.setMargins(dp(6), 0, 0, 0);
        tabs.addView(homeTab, firstTab);
        tabs.addView(toolsTab, secondTab);
        layout.addView(tabs);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setClipToPadding(false);
        scroll.setPadding(0, dp(16), 0, 0);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(content);
        layout.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        homePanel = panel();
        content.addView(homePanel);
        TextView section = text("Game overlay", 22, TEXT);
        section.setTypeface(headingFont);
        section.setBackgroundColor(BACKGROUND);
        homePanel.addView(section);
        TextView warning = text("Experimental: the overlay has crashed games before. "
                + "Use only with games that allow mods. Root is required.", 14, MUTED);
        warning.setBackgroundColor(BACKGROUND);
        warning.setPadding(0, dp(8), 0, dp(20));
        homePanel.addView(warning);

        TextView rootLabel = text("ROOT ACCESS  /  REQUIRED", 12, ROOT);
        rootLabel.setTypeface(headingFont);
        rootLabel.setBackgroundColor(BACKGROUND);
        homePanel.addView(rootLabel);
        Button checkRoot = button("Check root access", false);
        checkRoot.setOnClickListener(v -> checkRoot(checkRoot));
        addSpaced(homePanel, checkRoot, 8);

        TextView chooseLabel = text("SELECT A GAME", 12, ACCENT);
        chooseLabel.setTypeface(headingFont);
        chooseLabel.setBackgroundColor(BACKGROUND);
        addSpaced(homePanel, chooseLabel, 20);
        selector = new Spinner(this);
        selector.setBackground(rounded(BACKGROUND));
        selector.setPadding(dp(14), dp(4), dp(14), dp(4));
        selector.setMinimumHeight(dp(56));
        addSpaced(homePanel, selector, 8);
        populateGames();

        launchButton = button("Launch with FPS overlay", true);
        launchButton.setEnabled(!games.isEmpty());
        launchButton.setOnClickListener(v -> confirmLaunch());
        addSpaced(homePanel, launchButton, 16);

        stopButton = button("Stop launched game", false);
        stopButton.setBackground(buttonBackground(FAIL));
        stopButton.setTextColor(ON_ACCENT);
        stopButton.setEnabled(false);
        stopButton.setOnClickListener(v -> stopGame());
        addSpaced(homePanel, stopButton, 10);

        Button copyButton = button("Copy launcher status", false);
        copyButton.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("Universal LIB status", status.getText()));
        });
        addSpaced(homePanel, copyButton, 10);

        TextView statusHeading = text("LAUNCHER STATUS", 12, ACCENT);
        statusHeading.setTypeface(headingFont);
        statusHeading.setBackgroundColor(BACKGROUND);
        addSpaced(homePanel, statusHeading, 22);
        status = text("", 14, MUTED);
        status.setPadding(dp(16), dp(16), dp(16), dp(16));
        status.setBackgroundColor(CARD);
        status.setText(games.isEmpty() ? "No launchable games or apps found." : "Choose a game.");
        status.setTextIsSelectable(true);
        LinearLayout statusRow = new LinearLayout(this);
        statusRow.setOrientation(LinearLayout.HORIZONTAL);
        statusRow.setBackgroundColor(CARD);
        View statusBar = new View(this);
        statusBar.setBackgroundColor(ROOT);
        statusRow.addView(statusBar, new LinearLayout.LayoutParams(dp(10),
                ViewGroup.LayoutParams.MATCH_PARENT));
        statusRow.addView(status, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        addSpaced(homePanel, statusRow, 8);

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
        shape.setCornerRadii(new float[]{dp(2), dp(2), dp(14), dp(14),
                dp(2), dp(2), dp(2), dp(2)});
        return shape;
    }

    private void addSpaced(LinearLayout parent, View child, int topMargin) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(topMargin);
        parent.addView(child, params);
    }

    private TextView text(String value, int size, int color) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(bodyFont);
        return view;
    }

    private Button button(String label, boolean primary) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setTypeface(headingFont);
        int normalColor = primary ? ON_ACCENT : TEXT;
        button.setTextColor(new ColorStateList(
                new int[][]{new int[]{-android.R.attr.state_enabled}, new int[]{}},
                new int[]{MUTED, normalColor}));
        button.setBackground(buttonBackground(primary ? ACCENT : CARD_HIGH));
        button.setPadding(dp(18), dp(12), dp(18), dp(12));
        button.setMinHeight(dp(56));
        return button;
    }

    private RippleDrawable buttonBackground(int color) {
        GradientDrawable background = rounded(color);
        background.setStroke(dp(2), ON_ACCENT);
        return new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 58, 168, 245)),
                background, null);
    }

    private LinearLayout panel() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(0, dp(12), 0, dp(24));
        return panel;
    }

    private void showTools(boolean tools) {
        homePanel.setVisibility(tools ? View.GONE : View.VISIBLE);
        toolsPanel.setVisibility(tools ? View.VISIBLE : View.GONE);
        homeTab.setTextColor(tools ? MUTED : TEXT);
        toolsTab.setTextColor(tools ? TEXT : MUTED);
        homeTab.setAlpha(tools ? 0.7f : 1f);
        toolsTab.setAlpha(tools ? 1f : 0.7f);
    }

    private void refreshTools() {
        toolsPanel.removeAllViews();
        TextView heading = text("Companion tools", 22, TEXT);
        heading.setTypeface(headingFont);
        heading.setBackgroundColor(BACKGROUND);
        toolsPanel.addView(heading);
        TextView description = text("Open an installed companion app. Unavailable apps are dimmed.",
                14, MUTED);
        description.setBackgroundColor(BACKGROUND);
        description.setPadding(0, dp(8), 0, dp(12));
        toolsPanel.addView(description);
        addTool("Tiramisu", new String[]{"tir.am.isu"}, new String[]{"tiramisu"});
        addTool("SukiSU Nova", new String[]{"com.sukisu.nova", "com.sukisu.nova.pr"},
                new String[]{"sukisu", "sukisu nova"});
    }

    private void addTool(String label, String[] packages, String[] labels) {
        Intent intent = findTool(packages, labels);
        Button tool = button(label + (intent == null ? "  ·  Not found" : "  ·  Open"), false);
        tool.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        tool.setPadding(dp(18), dp(12), dp(18), dp(12));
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
        addSpaced(toolsPanel, tool, 10);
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
        ArrayAdapter<Game> adapter = new ArrayAdapter<Game>(this,
                android.R.layout.simple_spinner_item, games) {
            @Override public View getView(int position, View convertView, ViewGroup parent) {
                TextView view = (TextView) super.getView(position, convertView, parent);
                view.setTextColor(TEXT);
                view.setTextSize(15);
                view.setSingleLine(true);
                view.setEllipsize(android.text.TextUtils.TruncateAt.END);
                return view;
            }

            @Override public View getDropDownView(int position, View convertView, ViewGroup parent) {
                TextView view = (TextView) super.getDropDownView(position, convertView, parent);
                view.setTextColor(TEXT);
                view.setBackgroundColor(CARD_HIGH);
                view.setPadding(dp(16), dp(14), dp(16), dp(14));
                return view;
            }
        };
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

    private void checkRoot(Button checkButton) {
        if (!busy.compareAndSet(false, true)) return;
        checkButton.setEnabled(false);
        launchButton.setEnabled(false);
        status.setText("Checking root access. Approve the request if prompted.");
        new Thread(() -> {
            try {
                Process process = RootShell.start(ROOT_CHECK + "echo 'Root access confirmed.'");
                String output = readOutput(process);
                int exit = process.waitFor();
                runOnUiThread(() -> status.setText(exit == 0 ? output
                        : "Root check failed (exit " + exit + "). A SukiSU Nova grant does not "
                        + "guarantee su is exposed to this app. Check Tiramisu root status and "
                        + "SukiSU's su compatibility setting.\n" + output));
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                runOnUiThread(() -> status.setText("Root check failed: " + error.getMessage()));
            } finally {
                busy.set(false);
                runOnUiThread(() -> {
                    checkButton.setEnabled(true);
                    launchButton.setEnabled(!games.isEmpty());
                });
            }
        }, "root-check").start();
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
                        "set -eu\n" + ROOT_CHECK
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
                Process process = RootShell.start(command);
                String message = readOutput(process);
                int exit = process.waitFor();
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
                Process process = RootShell.start(ROOT_CHECK + "am force-stop " + quote(target));
                String output = readOutput(process);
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

    private static String readOutput(Process process) throws IOException {
        StringBuilder output = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                process.getInputStream(), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (output.length() < 16000) output.append(line).append('\n');
            }
        }
        return output.toString();
    }

    private static String quote(String text) {
        return "'" + text.replace("'", "'\\''") + "'";
    }
}
