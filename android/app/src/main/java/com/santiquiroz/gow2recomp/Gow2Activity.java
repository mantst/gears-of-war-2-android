// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.InputDevice;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import com.santiquiroz.gow2recomp.setup.GameInstaller;
import com.santiquiroz.gow2recomp.setup.GameSetupException;
import com.santiquiroz.gow2recomp.setup.GpuDriverInstaller;
import com.santiquiroz.gow2recomp.setup.IsoInstaller;
import com.santiquiroz.gow2recomp.update.UpdateChecker;
import com.santiquiroz.gow2recomp.update.UpdateInfo;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

public class Gow2Activity extends SDLActivity
        implements GameSetupScreen.Actions, LaunchOptionsScreen.Actions {
    static final String EXTRA_SKIP_GAME_SETUP = "com.santiquiroz.gow2recomp.extra.SKIP_GAME_SETUP";
    static final String EXTRA_SHOW_WHEN_LOCKED = "com.santiquiroz.gow2recomp.extra.SHOW_WHEN_LOCKED";
    static final String EXTRA_LAUNCH_OPTIONS = "com.santiquiroz.gow2recomp.extra.LAUNCH_OPTIONS";
    // Shows the untested-phone notice on any phone, to check it on a tested one.
    static final String EXTRA_PHONE_NOTICE = "com.santiquiroz.gow2recomp.extra.PHONE_NOTICE";
    // The same for the notice about other game files.
    static final String EXTRA_EDITION_NOTICE = "com.santiquiroz.gow2recomp.extra.EDITION_NOTICE";
    private static final String TAG = "Gow2Activity";
    private static final int REQUEST_GAME_FOLDER = 0x6702;
    private static final int REQUEST_GAME_ISO = 0x6703;
    private static final int REQUEST_GPU_DRIVER = 0x6704;
    private static final String DRIVER_HELP =
            "https://github.com/mantst/gears-of-war-2-android/blob/snapdragon-870/docs/SNAPDRAGON_870.md#gpu-driver";

    private final ExecutorService installExecutor = Executors.newSingleThreadExecutor();
    private final AtomicBoolean installCancelled = new AtomicBoolean(false);
    private GamePaths paths;
    private GameSetupScreen setupScreen;
    private LaunchOptionsScreen launchScreen;
    private NetworkPlayLocks networkLocks;
    private LaunchMarker launchMarker;
    private boolean nativeStarted;
    private boolean resumed;
    private boolean safeModeEnabled;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        paths = GamePaths.of(this);
        launchMarker = new LaunchMarker(paths.dataDir());
        boolean previousLaunchCrashed = launchMarker.exists();
        NativeEnvironment.apply(paths);
        applyDebugLaunchOptions();
        super.onCreate(savedInstanceState);
        networkLocks = new NetworkPlayLocks(this);
        networkLocks.acquire();
        if (mBrokenLibraries || isFinishing()) {
            return;
        }
        UpdateChecker.refreshIfStale(getApplicationContext(), BuildConfig.VERSION_NAME);
        UpdateInfo pendingUpdate = UpdateChecker.pendingUpdate(this, BuildConfig.VERSION_NAME);
        boolean phoneNotice = PhoneNotice.isNeeded(this) || getIntent().getBooleanExtra(EXTRA_PHONE_NOTICE, false);
        boolean editionNotice = isEditionNoticeNeeded();
        boolean driverNotice = paths.isGameInstalled() && DriverNotice.isNeeded(this);
        if (pendingUpdate != null || phoneNotice || editionNotice || driverNotice) {
            // SDL starts the game as soon as its surface is on screen: keep it off until the
            // dialog is answered, or the game runs behind the dialog and under the next screen.
            setContentView(new View(this));
            Runnable launch = () -> {
                if (editionNotice) {
                    showEditionNotice(() -> continueLaunch(previousLaunchCrashed, true));
                } else {
                    continueLaunch(previousLaunchCrashed, true);
                }
            };
            Runnable afterUpdate = phoneNotice ? () -> PhoneNotice.show(this, launch) : launch;
            if (pendingUpdate != null) {
                showUpdateDialog(pendingUpdate, afterUpdate);
            } else {
                afterUpdate.run();
            }
        } else {
            continueLaunch(previousLaunchCrashed, false);
        }
        hideSystemBars();
    }

    private boolean isEditionNoticeNeeded() {
        return paths.isGameInstalled() && (EditionNotice.isNeeded(this, paths.gameDir())
                || getIntent().getBooleanExtra(EXTRA_EDITION_NOTICE, false));
    }

    private void showEditionNotice(Runnable playAnyway) {
        EditionNotice.show(this, playAnyway, this::showGameSetup);
    }

    private void continueLaunch(boolean previousLaunchCrashed, boolean surfaceHeldBack) {
        if (needsGameSetup()) {
            showGameSetup();
        } else if (shouldShowLaunchOptions(previousLaunchCrashed)) {
            showLaunchOptions(previousLaunchCrashed);
        } else if (surfaceHeldBack) {
            startGame();
        } else {
            markNativeStarted();
        }
    }

    /**
     * Android lays a pale film over a focused view while a controller or keyboard is in use. The game
     * screen fills the display and always has the focus, so its whole picture turned grey.
     */
    @Override
    protected SDLSurface createSDLSurface(Context context) {
        SDLSurface surface = super.createSDLSurface(context);
        surface.setDefaultFocusHighlightEnabled(false);
        return surface;
    }

    /**
     * SDL asks for "user landscape", which turns the picture with the phone only while the phone's own
     * auto-rotate is on. A game should turn either way: both landscape sides, whatever that switch says.
     */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (nativeStarted || !intent.getBooleanExtra(EXTRA_LAUNCH_OPTIONS, false)) {
            return;
        }
        setIntent(intent);
        if (paths.isGameInstalled()) {
            showLaunchOptions(false);
        }
    }

    @Override
    protected void onResume() {
        resumed = true;
        if (nativeStarted) {
            createLaunchMarker();
        }
        setAway(false);
        super.onResume();
        hideSystemBars();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            // Android can restore the bars as the activity gains focus.
            hideSystemBars();
        }
    }

    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
            return;
        }
        hideSystemBarsLegacy();
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBarsLegacy() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }

    @Override
    protected void onPause() {
        resumed = false;
        setAway(true);
        try {
            launchMarker.delete();
        } catch (IOException e) {
            Log.w(TAG, "could not remove launch marker", e);
        }
        super.onPause();
    }

    // Stops the game while another app is on screen (gow2_pause.cpp).
    private void setAway(boolean away) {
        if (!nativeStarted) {
            return;
        }
        try {
            nativeSetAway(away);
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "the game library cannot pause", e);
        }
    }

    private static native void nativeSetAway(boolean away);

    /** Called by the game (gow2_android_devices.cpp) just before it quits to be opened again. */
    @SuppressWarnings("unused")
    public boolean restartGame() {
        try {
            startActivity(new Intent(this, RestartActivity.class)
                    .putExtra(RestartActivity.EXTRA_GAME_PID, android.os.Process.myPid())
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "could not restart the game", e);
            return false;
        }
    }

    /** Called by the game's menu (gow2_android_devices.cpp): Report a problem. */
    @SuppressWarnings("unused")
    public void reportProblem() {
        runOnUiThread(() -> {
            if (!isFinishing() && !isDestroyed()) {
                ProblemReport.show(this, paths.dataDir());
            }
        });
    }

    /**
     * Called by the game when its frame limit changes. The screen takes the highest refresh rate of
     * at least 60 Hz that shows every picture equally long (capped by the phone's own refresh-rate
     * setting); 0 leaves the choice to Android.
     */
    @SuppressWarnings("unused")
    public void setPanelRate(int framesPerSecond) {
        runOnUiThread(() -> {
            android.view.Display display = getWindowManager().getDefaultDisplay();
            android.view.Display.Mode current = display.getMode();
            android.view.Display.Mode best = null;
            for (android.view.Display.Mode mode : display.getSupportedModes()) {
                if (mode.getPhysicalWidth() != current.getPhysicalWidth()
                        || mode.getPhysicalHeight() != current.getPhysicalHeight()
                        || !PanelRate.suits(mode.getRefreshRate(), framesPerSecond)) {
                    continue;
                }
                if (best == null || mode.getRefreshRate() > best.getRefreshRate()) {
                    best = mode;
                }
            }
            WindowManager.LayoutParams params = getWindow().getAttributes();
            params.preferredDisplayModeId = best == null ? 0 : best.getModeId();
            getWindow().setAttributes(params);
            Log.i(TAG, "Screen rate for " + framesPerSecond + " fps: "
                    + (best == null ? "no preference" : best.getRefreshRate() + " Hz"));
        });
    }

    /** Called by the game: joystick events as they come, not collected until the next screen refresh. */
    public boolean setQuickPadEvents(boolean on) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R || mSurface == null) {
            return false;
        }
        runOnUiThread(() -> mSurface.requestUnbufferedDispatch(
                on ? InputDevice.SOURCE_CLASS_JOYSTICK : InputDevice.SOURCE_CLASS_NONE));
        return true;
    }

    private boolean shouldShowLaunchOptions(boolean crashed) {
        return (paths.isGameInstalled() && crashed)
                || getIntent().getBooleanExtra(EXTRA_LAUNCH_OPTIONS, false);
    }

    private void showLaunchOptions(boolean crashed) {
        setupScreen = null;
        launchScreen = new LaunchOptionsScreen(this, paths.dataDir(), crashed, this);
        setContentView(launchScreen.view());
    }

    @Override
    public void play(boolean safeMode) {
        // Safe mode starts with the phone's driver; the custom one stays installed.
        safeModeEnabled = safeMode;
        startGame();
    }

    @Override
    public void chooseGpuDriver() {
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        pick.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"application/zip", "application/x-zip-compressed", "application/octet-stream"});
        try {
            startActivityForResult(pick, REQUEST_GPU_DRIVER);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "no file picker on this device", e);
            launchScreen.showStatus(getString(R.string.setup_no_picker));
        }
    }

    private void onGpuDriverChosen(Uri zipUri) {
        if (launchScreen == null || zipUri == null) {
            return;
        }
        launchScreen.showStatus(getString(R.string.launch_gpu_driver_installing));
        installExecutor.execute(() -> installGpuDriver(() -> getContentResolver().openInputStream(zipUri)));
    }

    private interface ZipSource {
        InputStream open() throws IOException;
    }

    private void installGpuDriver(ZipSource source) {
        String message;
        try (InputStream zip = source.open()) {
            if (zip == null) {
                throw new IOException("cannot open the driver package");
            }
            GpuDriverInstaller.Driver driver = GpuDriverInstaller.install(zip, getFilesDir());
            Log.i(TAG, "GPU driver installed: " + driver.label + " (" + driver.libraryName + ")");
            message = "";
        } catch (GameSetupException | IOException | RuntimeException e) {
            Log.w(TAG, "GPU driver not installed", e);
            message = getString(R.string.launch_gpu_driver_failed, e.getMessage());
        }
        String status = message;
        runOnUiThread(() -> {
            if (launchScreen != null && !isDestroyed()) {
                launchScreen.refreshGpuDriver();
                launchScreen.showStatus(status);
            }
        });
    }

    @Override
    public void installBundledGpuDriver() {
        if (launchScreen == null) {
            return;
        }
        launchScreen.showStatus(getString(R.string.launch_gpu_driver_installing));
        installExecutor.execute(() -> installGpuDriver(() -> getAssets().open(BuildConfig.BUNDLED_GPU_DRIVER_ASSET)));
    }

    private void markNativeStarted() {
        NativeEnvironment.applyGpuDriver(getFilesDir(), new File(getApplicationInfo().sourceDir), safeModeEnabled);
        if (resumed) {
            createLaunchMarker();
        }
        nativeStarted = true;
    }

    private void createLaunchMarker() {
        try {
            launchMarker.create();
        } catch (IOException e) {
            Log.w(TAG, "could not create launch marker", e);
        }
    }

    @Override
    protected String[] getLibraries() {
        return NativeLibraries.loadOrder(BuildConfig.GAME_LIBRARIES);
    }

    @Override
    protected String[] getArguments() {
        // ReXGlue applies CLI above TOML, including cvars registered by late-loaded GPU plugins.
        return SafeLaunch.buildArguments(paths.gameDir().getAbsolutePath(), safeModeEnabled);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_GAME_FOLDER) {
            onGameFolderChosen(chosenTree(resultCode, data));
        } else if (requestCode == REQUEST_GAME_ISO) {
            onGameIsoChosen(chosenTree(resultCode, data));
        } else if (requestCode == REQUEST_GPU_DRIVER) {
            onGpuDriverChosen(chosenTree(resultCode, data));
        }
    }

    @Override
    protected void onDestroy() {
        installCancelled.set(true);
        installExecutor.shutdownNow();
        if (networkLocks != null) {
            networkLocks.release();
        }
        super.onDestroy();
    }

    @Override
    public void onChooseFolder() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQUEST_GAME_FOLDER);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "no folder picker on this device", e);
            setupScreen.showChoice(getString(R.string.setup_no_picker));
        }
    }

    @Override
    public void onCheckAgain() {
        if (paths.isGameInstalled()) {
            onGameReady();
            return;
        }
        setupScreen.showChoice(getString(R.string.setup_still_missing, paths.gameDir().getAbsolutePath()));
    }

    private boolean needsGameSetup() {
        return !paths.isGameInstalled() && !isSetupSkipRequested();
    }

    private boolean isSetupSkipRequested() {
        // Debug builds only: lets the native side start on a device that has no game files.
        return BuildConfig.DEBUG && getIntent().getBooleanExtra(EXTRA_SKIP_GAME_SETUP, false);
    }

    private void applyDebugLaunchOptions() {
        // Debug builds only: lets an unattended adb run on a locked phone show the activity.
        if (!BuildConfig.DEBUG || !getIntent().getBooleanExtra(EXTRA_SHOW_WHEN_LOCKED, false)) {
            return;
        }
        setShowWhenLocked(true);
        setTurnScreenOn(true);
    }

    private void showGameSetup() {
        Log.i(TAG, "default.xex not found in " + paths.gameDir() + ", showing the game setup");
        setupScreen = new GameSetupScreen(this, SetupShaders.load(paths.dataDir()), this);
        // SDL's layout is detached, so its surface is never created and the native thread does not start.
        setContentView(setupScreen.view());
    }

    private static Uri chosenTree(int resultCode, Intent data) {
        if (resultCode != RESULT_OK || data == null) {
            return null;
        }
        return data.getData();
    }

    @Override
    public void onChooseIso() {
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        try {
            startActivityForResult(pick, REQUEST_GAME_ISO);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "no file picker on this device", e);
            setupScreen.showChoice(getString(R.string.setup_no_picker));
        }
    }

    private void onGameIsoChosen(Uri isoUri) {
        if (setupScreen == null) {
            return;
        }
        if (isoUri == null) {
            setupScreen.showChoice(getString(R.string.setup_no_file));
            return;
        }
        Log.i(TAG, "extracting the game files from " + isoUri);
        setupScreen.showCopying();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        installExecutor.execute(() -> installFromIso(isoUri));
    }

    private void installFromIso(Uri isoUri) {
        try {
            IsoInstaller.install(getContentResolver(), isoUri, paths.gameDir(), paths.stagingDir(),
                    this::postProgress, installCancelled);
            runOnUiThread(this::onInstallFinished);
        } catch (GameSetupException e) {
            Log.w(TAG, "disc image rejected: " + e.getMessage());
            runOnUiThread(() -> onInstallFailed(e.getMessage()));
        } catch (IOException | RuntimeException e) {
            Log.e(TAG, "disc image extraction failed", e);
            runOnUiThread(() -> onInstallFailed(getString(R.string.setup_copy_failed, e.getMessage())));
        }
    }

    private void onGameFolderChosen(Uri treeUri) {
        if (setupScreen == null) {
            return;
        }
        if (treeUri == null) {
            setupScreen.showChoice(getString(R.string.setup_no_folder));
            return;
        }
        Log.i(TAG, "copying the game files from " + treeUri);
        setupScreen.showCopying();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        installExecutor.execute(() -> installFrom(treeUri));
    }

    private void installFrom(Uri treeUri) {
        try {
            GameInstaller.install(getContentResolver(), treeUri, paths.gameDir(), paths.stagingDir(),
                    this::postProgress, installCancelled);
            runOnUiThread(this::onInstallFinished);
        } catch (GameSetupException e) {
            Log.w(TAG, "game folder rejected: " + e.getMessage());
            runOnUiThread(() -> onInstallFailed(e.getMessage()));
        } catch (IOException | RuntimeException e) {
            Log.e(TAG, "game copy failed", e);
            runOnUiThread(() -> onInstallFailed(getString(R.string.setup_copy_failed, e.getMessage())));
        }
    }

    private void postProgress(long copiedBytes, long totalBytes, String relativePath) {
        runOnUiThread(() -> showProgress(copiedBytes, totalBytes, relativePath));
    }

    private void showProgress(long copiedBytes, long totalBytes, String relativePath) {
        if (setupScreen != null) {
            setupScreen.showProgress(copiedBytes, totalBytes);
        }
    }

    private void onInstallFinished() {
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        Log.i(TAG, "game files copied to " + paths.gameDir());
        if (!isDestroyed()) {
            onGameReady();
        }
    }

    private void onInstallFailed(String message) {
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (setupScreen != null && !isDestroyed()) {
            setupScreen.showChoice(message);
        }
    }

    private void onGameReady() {
        if (setupScreen != null) {
            SetupShaders.save(paths.dataDir(), setupScreen.wantsAllShaders());
        }
        if (EditionNotice.isNeeded(this, paths.gameDir())) {
            showEditionNotice(this::launchInstalledGame);
            return;
        }
        launchInstalledGame();
    }

    private void launchInstalledGame() {
        if (shouldShowLaunchOptions(launchMarker.exists())) {
            showLaunchOptions(launchMarker.exists());
            return;
        }
        startGame();
    }

    /** The last stop before the game: a phone driver known to crash it is pointed out first. */
    private void startGame() {
        if (!DriverNotice.isNeeded(this)) {
            startNativeSide();
            return;
        }
        DriverNotice.show(this, () -> {
            showLaunchOptions(false);
            chooseGpuDriver();
        }, this::openDriverHelp, this::startNativeSide);
    }

    private void openDriverHelp() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(DRIVER_HELP)));
        } catch (RuntimeException e) {
            Log.w(TAG, "no browser for the driver page", e);
        }
    }

    private void showUpdateDialog(UpdateInfo pending, Runnable continueLaunch) {
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.update_title, pending.tag()))
                .setPositiveButton(R.string.update_download, (dialog, which) -> {
                    openUpdateUrl(pending.downloadUrl());
                    continueLaunch.run();
                })
                .setNegativeButton(R.string.update_later, (dialog, which) -> continueLaunch.run())
                .setNeutralButton(R.string.update_skip, (dialog, which) -> {
                    UpdateChecker.skipVersion(this, pending.tag());
                    continueLaunch.run();
                })
                .setCancelable(false)
                .show();
    }

    private void openUpdateUrl(String url) {
        // Only this repository's releases, whatever the API response says.
        if (!UpdateInfo.isTrustedUrl(url)) {
            Log.w(TAG, "ignoring an update link outside the project's releases: " + url);
            return;
        }
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (RuntimeException e) {
            Log.w(TAG, "no browser for the update link", e);
        }
    }

    private void startNativeSide() {
        Log.i(TAG, "starting the native side with the game in " + paths.gameDir());
        markNativeStarted();
        setupScreen = null;
        launchScreen = null;
        setContentView(mLayout);
        mSurface.requestFocus();
    }
}
