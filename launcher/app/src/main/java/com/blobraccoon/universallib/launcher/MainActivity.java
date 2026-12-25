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
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.Settings;
import android.text.InputType;
import android.text.method.PasswordTransformationMethod;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;

public final class MainActivity extends Activity {
    private static final int BACKGROUND = Color.rgb(24, 24, 24);
    private static final int TEXT = Color.rgb(238, 238, 238);
    private static final int MUTED = Color.rgb(189, 189, 189);
    private static final String ROOT_CHECK = "if [ \"$(id -u)\" != 0 ]; then "
            + "echo 'ERROR: ADB shell did not obtain root. Check SukiSU root access for the shell.'; "
            + "exit 13; fi\n";
    private final AtomicBoolean busy = new AtomicBoolean(false);
    private final AtomicInteger statusGeneration = new AtomicInteger();
    private final List<Game> games = new ArrayList<>();
    private TextView status;
    private TextView overlayLog;
    private TextView overlayChecklist;
    private ScrollView overlayLogScroll;
    private Spinner selector;
    private Spinner overlayMethod;
    private Button launchButton;
    private Button stopButton;
    private String launchedPackage;
    private LinearLayout homePanel;
    private LinearLayout toolsPanel;
    private Button homeTab;
    private Button toolsTab;
    private LinearLayout tabs;
    private LinearLayout pairingPanel;
    private EditText pairingPort;
    private EditText pairingCode;
    private EditText connectionPort;
    private TextView pairingStatus;
    private LinearLayout manualPorts;
    private WirelessAdb adb;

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
        layout.setPadding(dp(24), dp(20), dp(24), dp(20));

        TextView title = text("Universal LIB", 24, TEXT);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        layout.addView(title);

        TextView subtitle = text("Experimental Quest launcher", 14, MUTED);
        subtitle.setPadding(0, dp(4), 0, dp(12));
        layout.addView(subtitle);

        tabs = new LinearLayout(this);
        tabs.setOrientation(LinearLayout.HORIZONTAL);
        homeTab = button("Launcher");
        toolsTab = button("Tools");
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

        pairingPanel = panel();
        content.addView(pairingPanel);
        TextView pairingTitle = text("Connect this headset", 22, TEXT);
        pairingTitle.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        pairingPanel.addView(pairingTitle);
        TextView pairingHelp = text("In Android settings, open Developer options and turn on "
                + "Wireless debugging. Choose Pair device with pairing code, then enter the code "
                + "below while the pairing dialog is open. The connection stays on this headset.",
                14, MUTED);
        addSpaced(pairingPanel, pairingHelp, 12);
        Button settings = button("Open Android settings");
        settings.setOnClickListener(v -> openDeveloperSettings());
        addSpaced(pairingPanel, settings, 12);
        pairingCode = numberField("Six-digit pairing code");
        pairingCode.setTransformationMethod(PasswordTransformationMethod.getInstance());
        pairingCode.setSaveEnabled(false);
        addSpaced(pairingPanel, pairingCode, 8);
        int savedPort = getPreferences(MODE_PRIVATE).getInt("adb_connection_port", 0);
        Button pair = button("Pair with code");
        pair.setOnClickListener(v -> connectAdb(true));
        addSpaced(pairingPanel, pair, 12);
        Button reconnect = button("Connect");
        reconnect.setOnClickListener(v -> connectAdb(false));
        addSpaced(pairingPanel, reconnect, 8);
        pairingStatus = text("Enter the ports shown in Android settings.", 14, MUTED);
        addSpaced(pairingPanel, pairingStatus, 12);
        Button manual = button("Manual ports (if discovery fails)");
        addSpaced(pairingPanel, manual, 8);
        manualPorts = panel();
        manualPorts.setVisibility(View.GONE);
        pairingPanel.addView(manualPorts);
        pairingPort = numberField("Pairing port (optional)");
        addSpaced(manualPorts, pairingPort, 8);
        connectionPort = numberField("Connection port (optional)");
        addSpaced(manualPorts, connectionPort, 8);
        manual.setOnClickListener(v -> manualPorts.setVisibility(
                manualPorts.getVisibility() == View.VISIBLE ? View.GONE : View.VISIBLE));

        homePanel = panel();
        content.addView(homePanel);
        TextView section = text("Game overlay", 22, TEXT);
        section.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        homePanel.addView(section);
        TextView warning = text("Experimental: the overlay has crashed games before. "
                + "Use only with games that allow mods. Root is required.",
                14, MUTED);
        warning.setPadding(0, dp(8), 0, dp(20));
        homePanel.addView(warning);

        TextView rootLabel = text("Root access required", 14, MUTED);
        homePanel.addView(rootLabel);
        Button checkRoot = button("Check root access");
        checkRoot.setOnClickListener(v -> checkRoot(checkRoot));
        addSpaced(homePanel, checkRoot, 8);
        Button adbSettings = button("Wireless debugging connection");
        adbSettings.setOnClickListener(v -> {
            if (busy.get()) {
                status.setText("Wait for the current operation to finish before reconnecting.");
                return;
            }
            showPairing("Update the connection port or pair again.");
        });
        addSpaced(homePanel, adbSettings, 8);

        TextView chooseLabel = text("Select a game", 14, MUTED);
        addSpaced(homePanel, chooseLabel, 20);
        selector = new Spinner(this);
        selector.setPadding(dp(14), dp(4), dp(14), dp(4));
        selector.setMinimumHeight(dp(56));
        addSpaced(homePanel, selector, 8);
        populateGames();

        TextView methodLabel = text("FPS display method", 14, MUTED);
        addSpaced(homePanel, methodLabel, 16);
        overlayMethod = new Spinner(this);
        ArrayAdapter<String> methods = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_item, new String[]{
                "Unity UI (IL2CPP games)",
                "Automatic (surface, then GLES)",
                "Android surface (OpenXR)",
                "OpenGL ES (OpenXR games only)"
        });
        methods.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        overlayMethod.setAdapter(methods);
        overlayMethod.setMinimumHeight(dp(56));
        addSpaced(homePanel, overlayMethod, 8);
        TextView methodHelp = text("Unity UI needs a compatible IL2CPP game. "
                + "Native selections are saved to the game's universal-lib.ini at launch. "
                + "GLES only works with OpenGL ES games.", 14, MUTED);
        addSpaced(homePanel, methodHelp, 8);

        launchButton = button("Launch selected game");
        launchButton.setEnabled(!games.isEmpty());
        launchButton.setOnClickListener(v -> confirmLaunch());
        addSpaced(homePanel, launchButton, 16);

        stopButton = button("Stop launched game");
        stopButton.setEnabled(false);
        stopButton.setOnClickListener(v -> stopGame());
        addSpaced(homePanel, stopButton, 10);

        Button copyButton = button("Copy launcher status");
        copyButton.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("Universal LIB status", status.getText()));
        });
        addSpaced(homePanel, copyButton, 10);

        TextView statusHeading = text("Launcher status", 14, MUTED);
        addSpaced(homePanel, statusHeading, 22);
        status = text("", 14, MUTED);
        status.setPadding(dp(16), dp(16), dp(16), dp(16));
        status.setBackgroundColor(Color.rgb(48, 48, 48));
        status.setText(games.isEmpty() ? "No launchable games or apps found." : "Choose a game.");
        status.setTextIsSelectable(true);
        addSpaced(homePanel, status, 8);

        TextView debugHeading = text("Native overlay diagnostics", 20, TEXT);
        addSpaced(homePanel, debugHeading, 22);
        overlayChecklist = text(AdbCommands.checklist("", false), 14, MUTED);
        overlayChecklist.setTextIsSelectable(true);
        addSpaced(homePanel, overlayChecklist, 8);
        overlayLogScroll = new ScrollView(this);
        overlayLog = text("Launch a native OpenXR mode to see the status log.", 14, MUTED);
        overlayLog.setTextIsSelectable(true);
        overlayLog.setPadding(dp(12), dp(12), dp(12), dp(12));
        overlayLog.setBackgroundColor(Color.rgb(48, 48, 48));
        overlayLogScroll.addView(overlayLog);
        homePanel.addView(overlayLogScroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(220)));
        Button copyLog = button("Copy log");
        copyLog.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("Universal LIB log", overlayLog.getText()));
        });
        addSpaced(homePanel, copyLog, 8);
        Button clearLog = button("Clear log");
        clearLog.setOnClickListener(v -> clearNativeLog());
        addSpaced(homePanel, clearLog, 8);

        toolsPanel = panel();
        content.addView(toolsPanel);
        homeTab.setOnClickListener(v -> showTools(false));
        toolsTab.setOnClickListener(v -> {
            refreshTools();
            showTools(true);
        });
        showPairing("Checking the saved wireless debugging connection...");
        setContentView(layout);
        if (savedPort != 0) connectAdb(false);
        else pairingStatus.setText("Open settings and enter the pairing code.");
    }

    @Override public void onResume() {
        super.onResume();
        if (toolsPanel != null) refreshTools();
    }

    @Override public void onDestroy() {
        statusGeneration.incrementAndGet();
        super.onDestroy();
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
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
        return view;
    }

    private Button button(String label) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setPadding(dp(18), dp(12), dp(18), dp(12));
        button.setMinHeight(dp(56));
        return button;
    }

    private EditText numberField(String hint) {
        EditText field = new EditText(this);
        field.setHint(hint);
        field.setSingleLine(true);
        field.setInputType(InputType.TYPE_CLASS_NUMBER);
        return field;
    }

    private void showPairing(String message) {
        tabs.setVisibility(View.GONE);
        homePanel.setVisibility(View.GONE);
        toolsPanel.setVisibility(View.GONE);
        pairingPanel.setVisibility(View.VISIBLE);
        pairingStatus.setText(message);
    }

    private void openDeveloperSettings() {
        Intent details = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS)
                .setData(Uri.parse("package:com.android.settings"))
                .setPackage("com.android.settings")
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        Intent launch = getPackageManager().getLaunchIntentForPackage("com.android.settings");
        for (Intent intent : new Intent[]{details, launch,
                new Intent(Settings.ACTION_APPLICATION_DEVELOPMENT_SETTINGS)
                        .setPackage("com.android.settings")}) {
            if (intent == null) continue;
            try {
                if (intent == details) Toast.makeText(this,
                        "On the app info screen, tap Open.", Toast.LENGTH_LONG).show();
                startActivity(intent);
                pairingStatus.setText("If the app information screen opens, tap Open, then "
                        + "find Developer options and Wireless debugging.");
                return;
            } catch (ActivityNotFoundException | SecurityException ignored) {
                // Try the next Android Settings entry point.
            }
        }
        pairingStatus.setText("Could not open Settings. Open Developer options manually.");
    }

    private void connectAdb(boolean pairFirst) {
        if (busy.get()) return;
        final int port;
        final int pairPort;
        final String code;
        try {
            String connectionText = connectionPort.getText().toString().trim();
            String pairingText = pairingPort.getText().toString().trim();
            port = connectionText.isEmpty() ? 0 : AdbCommands.port(connectionText);
            pairPort = !pairFirst || pairingText.isEmpty() ? 0 : AdbCommands.port(pairingText);
            code = pairFirst ? pairingCode.getText().toString().trim() : "";
            if (pairFirst && !AdbCommands.pairingCode(code))
                throw new IOException("Enter the six-digit pairing code.");
        } catch (IOException error) {
            pairingStatus.setText(error.getMessage());
            return;
        }
        if (!busy.compareAndSet(false, true)) return;
        pairingCode.setText("");
        pairingStatus.setText(pairFirst ? "Finding the pairing port..." : "Finding the connection port...");
        new Thread(() -> {
            boolean paired = false;
            try {
                if (!pairFirst && adb != null) {
                    adb.disconnect();
                    adb = null;
                }
                if (adb == null) adb = new WirelessAdb(getApplicationContext());
                if (pairFirst) {
                    int resolvedPairPort = pairPort != 0 ? pairPort : LocalAdbDiscovery.findPort(
                            getApplicationContext(), "_adb-tls-pairing._tcp");
                    adb.pairLocal(resolvedPairPort, code);
                    paired = true;
                    runOnUiThread(() -> pairingStatus.setText("Paired. Finding the connection port..."));
                }
                int resolvedPort = port != 0 ? port : LocalAdbDiscovery.findPort(
                        getApplicationContext(), "_adb-tls-connect._tcp");
                adb.connectLocal(resolvedPort);
                getPreferences(MODE_PRIVATE).edit().putInt("adb_connection_port", resolvedPort).apply();
                runOnUiThread(() -> {
                    pairingPanel.setVisibility(View.GONE);
                    tabs.setVisibility(View.VISIBLE);
                    showTools(false);
                    status.setText("Wireless ADB connected. Check root access.");
                });
            } catch (Exception error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                if (adb != null && adb.getAdbConnection() != null) {
                    try {
                        adb.disconnect();
                    } catch (IOException closeError) {
                        android.util.Log.w("UniversalLIB", "Failed to close ADB connection", closeError);
                    }
                    adb = null;
                }
                final boolean pairingSucceeded = paired;
                runOnUiThread(() -> {
                    manualPorts.setVisibility(View.VISIBLE);
                    pairingStatus.setText((pairingSucceeded ? "Paired, but connection failed. "
                            : pairFirst ? "Pairing failed. " : "Connection failed. ")
                            + error.getClass().getSimpleName() + ": "
                            + (error.getMessage() == null ? "Check wireless debugging." : error.getMessage())
                            + " Enter the port manually if needed.");
                });
            } finally {
                busy.set(false);
            }
        }, "adb-connect").start();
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
        homeTab.setAlpha(tools ? 0.7f : 1f);
        toolsTab.setAlpha(tools ? 1f : 0.7f);
    }

    private void refreshTools() {
        toolsPanel.removeAllViews();
        TextView heading = text("Companion tools", 22, TEXT);
        heading.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        toolsPanel.addView(heading);
        TextView description = text("Open an installed companion app. Unavailable apps are dimmed.",
                14, MUTED);
        description.setPadding(0, dp(8), 0, dp(12));
        toolsPanel.addView(description);
        addTool("Tiramisu", new String[]{"tir.am.isu"}, new String[]{"tiramisu"});
        addTool("SukiSU Nova", new String[]{"com.sukisu.nova", "com.sukisu.nova.pr"},
                new String[]{"sukisu", "sukisu nova"});
        addTool("Lightning Launcher", new String[]{"com.threethan.launcher",
                "com.threethan.launcher.metastore", "com.threethan.launcher.playstore"},
                new String[]{"lightning launcher"});
    }

    private void addTool(String label, String[] packages, String[] labels) {
        Intent intent = findTool(packages, labels);
        Button tool = button(label + (intent == null ? "  ·  Not found" : "  ·  Open"));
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
        int method = overlayMethod.getSelectedItemPosition();
        if (!game.packageName.matches("[A-Za-z0-9_]+(\\.[A-Za-z0-9_]+)+")) {
            status.setText("Invalid package name; refusing to run a root command.");
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle("Launch " + game.label + "?")
                .setMessage("This loads experimental code into the selected game. "
                        + "It may crash. Only continue if the game permits modding. "
                        + "The ADB shell must have root access.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Launch", (dialog, which) ->
                        launch(game, method == 0 ? "unity" : method == 2 ? "surface"
                                : method == 3 ? "gles" : "auto"))
                .show();
    }

    private void checkRoot(Button checkButton) {
        if (!busy.compareAndSet(false, true)) return;
        checkButton.setEnabled(false);
        launchButton.setEnabled(false);
        status.setText("Checking root access through wireless ADB.");
        new Thread(() -> {
            try {
                WirelessAdb.Result result = adb.executeRoot(ROOT_CHECK + "echo 'Root access confirmed.'");
                runOnUiThread(() -> status.setText(result.exitCode == 0 ? result.output
                        : "Root check through ADB failed (exit " + result.exitCode
                        + "). Check root access for the ADB shell.\n" + result.output));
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

    private void launch(Game game, String renderer) {
        if (!busy.compareAndSet(false, true)) return;
        final int generation = statusGeneration.incrementAndGet();
        launchButton.setEnabled(false);
        stopButton.setEnabled(false);
        status.setText("Preparing prototype through wireless ADB.\n");
        overlayLog.setText("Waiting for native overlay status.");
        overlayChecklist.setText(AdbCommands.checklist("", false));
        new Thread(() -> {
            try {
                File library = new File(getApplicationInfo().nativeLibraryDir, "libuniversal_lib.so");
                boolean unity = renderer.equals("unity");
                if (!unity && !library.isFile())
                    throw new IOException("Installed overlay library is missing.");
                File script = copyAsset(unity ? "unity_overlay.js" : "load_overlay.js");
                File injector = copyAsset("frida-inject");
                if (!unity) {
                    WirelessAdb.Result config = adb.executeRoot("set -eu\n" + ROOT_CHECK
                            + AdbCommands.writeRenderer(game.packageName, renderer)
                            + AdbCommands.archiveOverlayStatusFile(game.packageName));
                    if (config.exitCode != 0)
                        throw new IOException("Could not save renderer or archive status (exit "
                                + config.exitCode + "): " + config.output);
                }
                String command =
                        "set -eu\n" + ROOT_CHECK
                        + "dir=$(mktemp -d /data/local/tmp/universal-lib-launcher.XXXXXXXX)\n"
                        + "trap 'rm -f \"$dir/load_overlay.js\" \"$dir/frida-inject\"; rmdir \"$dir\"' EXIT\n"
                        + "chmod 0755 \"$dir\"\n"
                        + "cp " + quote(script.getAbsolutePath()) + " \"$dir/load_overlay.js\"\n"
                        + "cp " + quote(injector.getAbsolutePath()) + " \"$dir/frida-inject\"\n"
                        + "chmod 0644 \"$dir/load_overlay.js\"\n"
                        + "chmod 0755 \"$dir/frida-inject\"\n"
                        + "params=$(printf '{\"library\":\"%s\",\"renderer\":\"%s\"}' "
                        + quote(library.getAbsolutePath()) + " " + quote(renderer) + ")\n"
                        + "echo 'Universal LIB: starting injector'\n"
                        + "\"$dir/frida-inject\" -f " + quote(game.packageName)
                        + " -s \"$dir/load_overlay.js\" -P \"$params\" -e\n";
                runOnUiThread(() -> {
                    launchedPackage = game.packageName;
                    stopButton.setEnabled(true);
                });
                WirelessAdb.Result result = adb.executeRoot(command);
                String message = result.output;
                int exit = result.exitCode;
                boolean loaded = exit == 0 && message.contains(unity
                        ? "Universal LIB Unity script started" : "Universal LIB loaded:");
                boolean attempted = message.contains("Universal LIB: starting injector");
                runOnUiThread(() -> {
                    launchedPackage = attempted ? game.packageName : null;
                    status.setText((loaded ? (unity
                            ? "Unity script started. Check the game; rendering is unverified.\n"
                            : "Library loaded, waiting for overlay.\n")
                            : "Launch or overlay loading was not confirmed. Exit " + exit
                            + ". The game may still be running; use Stop if needed.\n")
                            + message);
                    if (!loaded && !unity)
                        overlayChecklist.setText("First failed step: library load was not confirmed.\n"
                                + AdbCommands.checklist("", false));
                    stopButton.setEnabled(launchedPackage != null);
                });
                if (unity && loaded) collectOverlayStatus(game.packageName, 25000, generation);
                else if (!unity && attempted)
                    pollNativeOverlayStatus(game.packageName, generation, adb, loaded);
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                runOnUiThread(() -> {
                    status.setText("ERROR: " + error.getMessage()
                            + "\nThe game might still be running; reconnect and use Stop if needed.");
                    overlayChecklist.setText("First failed step: launch preparation or injection: "
                            + error.getMessage());
                });
            } finally {
                busy.set(false);
                runOnUiThread(() -> launchButton.setEnabled(!games.isEmpty()));
            }
        }, "overlay-launch").start();
    }

    private void pollNativeOverlayStatus(String packageName, int generation, WirelessAdb connection,
                                         boolean loaded) {
        new Thread(() -> {
            long deadline = SystemClock.elapsedRealtime() + 90000;
            String details = "No overlay status yet.";
            try {
                while (generation == statusGeneration.get()) {
                    WirelessAdb.Result result = connection.executeRoot(
                            ROOT_CHECK + AdbCommands.overlayStatusFile(packageName));
                    if (result.exitCode != 0)
                        throw new IOException("status read failed (exit " + result.exitCode
                                + "): " + result.output);
                    details = result.output.trim();
                    AdbCommands.OverlayState state = AdbCommands.overlayState(details);
                    boolean timedOut = SystemClock.elapsedRealtime() >= deadline;
                    String heading = state == AdbCommands.OverlayState.READY
                            ? "Overlay submitted; headset visibility is unverified."
                            : state == AdbCommands.OverlayState.ERROR
                            ? "Overlay reported an error; it may still recover."
                            : timedOut ? "Timed out waiting for overlay; visibility is unverified."
                            : loaded ? "Library loaded, waiting for overlay."
                            : "Library load was not confirmed; watching for status.";
                    String current = heading;
                    String log = details;
                    String checklist = (!loaded && !details.contains("Universal LIB 1.1.0 loaded")
                            ? "First failed step: library load was not confirmed.\n" : "")
                            + AdbCommands.checklist(details, loaded);
                    runOnUiThread(() -> {
                        if (generation == statusGeneration.get() && packageName.equals(launchedPackage)) {
                            status.setText(current);
                            if (!log.contentEquals(overlayLog.getText())) {
                                overlayLog.setText(log);
                                overlayLogScroll.post(() -> overlayLogScroll.fullScroll(View.FOCUS_DOWN));
                            }
                            overlayChecklist.setText(checklist);
                        }
                    });
                    Thread.sleep(2000);
                }
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                String message = "Could not read overlay status: " + error.getMessage()
                        + "\nLast status:\n" + details;
                runOnUiThread(() -> {
                    if (generation == statusGeneration.get() && packageName.equals(launchedPackage))
                        status.setText(message);
                });
            }
        }, "native-overlay-status").start();
    }

    private void clearNativeLog() {
        if (busy.get()) {
            status.setText("Wait for the current operation before clearing the log.");
            return;
        }
        Game selected = (Game) selector.getSelectedItem();
        String target = launchedPackage != null ? launchedPackage
                : selected != null ? selected.packageName : null;
        if (target == null || adb == null) {
            status.setText("Select a game and connect wireless ADB before clearing the log.");
            return;
        }
        WirelessAdb connection = adb;
        new Thread(() -> {
            try {
                WirelessAdb.Result result = connection.executeRoot("set -eu\n" + ROOT_CHECK
                        + AdbCommands.clearOverlayStatusFile(target));
                runOnUiThread(() -> {
                    if (result.exitCode == 0) {
                        overlayLog.setText("Log cleared.");
                        overlayChecklist.setText(AdbCommands.checklist("", false));
                    } else status.setText("Could not clear log (exit " + result.exitCode
                            + "): " + result.output);
                });
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                runOnUiThread(() -> status.setText("Could not clear log: " + error.getMessage()));
            }
        }, "clear-overlay-log").start();
    }

    private void collectOverlayStatus(String packageName, long delayMs, int generation) {
        new Thread(() -> {
            String details;
            try {
                Thread.sleep(delayMs);
                WirelessAdb.Result result = adb.executeRoot(AdbCommands.overlayStatus(packageName));
                details = result.exitCode == 0
                        ? (result.output.trim().isEmpty() ? "No overlay messages yet." : result.output)
                        : "Could not read overlay status (exit " + result.exitCode + "): " + result.output;
            } catch (IOException | InterruptedException error) {
                if (error instanceof InterruptedException) Thread.currentThread().interrupt();
                details = "Could not read overlay status: " + error.getMessage();
            }
            String finalDetails = details;
            runOnUiThread(() -> {
                if (generation == statusGeneration.get() && packageName.equals(launchedPackage))
                    status.append("\nOverlay status:\n" + finalDetails);
            });
        }, "overlay-status").start();
    }

    private void stopGame() {
        String target = launchedPackage;
        if (target == null || !busy.compareAndSet(false, true)) return;
        statusGeneration.incrementAndGet();
        stopButton.setEnabled(false);
        new Thread(() -> {
            try {
                WirelessAdb.Result result = adb.executeRoot(ROOT_CHECK + "am force-stop " + quote(target));
                String output = result.output;
                int exit = result.exitCode;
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
