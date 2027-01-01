// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.util.Log;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import com.santiquiroz.gow2recomp.setup.ByteSize;
import com.santiquiroz.gow2recomp.setup.GpuDriverInstaller;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Report a problem: shares the whole last log with the phone's details, or opens the project's report page.
 * The page's address can carry the details and the important lines of the log, which gives them to GitHub,
 * so the player sees that text first and chooses.
 */
final class ProblemReport {
    private static final String TAG = "ProblemReport";

    private ProblemReport() {
    }

    static void show(Activity activity, File dataDir) {
        new AlertDialog.Builder(activity)
                .setTitle(R.string.report_title)
                .setMessage(R.string.report_explanation)
                .setPositiveButton(R.string.launch_share_log, (dialog, which) -> shareLog(activity, dataDir))
                .setNeutralButton(R.string.report_open_page, (dialog, which) -> previewPage(activity, dataDir))
                .setNegativeButton(R.string.report_cancel, null)
                .show();
    }

    private static void shareLog(Activity activity, File dataDir) {
        try {
            File log = LastLogProvider.newest(dataDir);
            if (log == null) {
                tell(activity, activity.getString(R.string.launch_no_log));
                return;
            }
            Uri uri = LastLogProvider.uriFor(activity, log);
            Intent send = new Intent(Intent.ACTION_SEND);
            send.setType("text/plain");
            send.putExtra(Intent.EXTRA_SUBJECT, "G2 Native " + BuildConfig.VERSION_NAME);
            send.putExtra(Intent.EXTRA_TEXT, text(activity, dataDir));
            send.putExtra(Intent.EXTRA_STREAM, uri);
            send.setClipData(ClipData.newRawUri(log.getName(), uri));
            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            activity.startActivity(Intent.createChooser(send, activity.getString(R.string.launch_share_title)));
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "could not share the log", e);
            tell(activity, activity.getString(R.string.launch_share_failed, e.getMessage()));
        }
    }

    private static void previewPage(Activity activity, File dataDir) {
        LogExcerpt log = new LogExcerpt();
        try {
            log = LogExcerpt.of(LastLogProvider.newest(dataDir));
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "could not read the last log", e);
        }
        // The preview and the link are made from this one string.
        String body = ReportText.withLog(text(activity, dataDir), log, ReportLink::fits);
        TextView preview = new TextView(activity);
        preview.setText(body);
        preview.setTextIsSelectable(true);
        int edge = Math.round(20 * activity.getResources().getDisplayMetrics().density);
        preview.setPadding(edge, edge / 2, edge, edge / 2);
        ScrollView scroll = new ScrollView(activity);
        scroll.addView(preview);
        new AlertDialog.Builder(activity)
                .setTitle(R.string.report_preview_title)
                .setView(scroll)
                .setPositiveButton(R.string.report_open_filled,
                        (dialog, which) -> openPage(activity, ReportLink.of(body)))
                .setNeutralButton(R.string.report_open_empty,
                        (dialog, which) -> openPage(activity, ReportLink.page()))
                .setNegativeButton(R.string.report_cancel, null)
                .show();
    }

    private static void openPage(Activity activity, String address) {
        try {
            activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(address)));
        } catch (RuntimeException e) {
            Log.w(TAG, "no browser for the report page", e);
            tell(activity, ReportLink.page());
        }
    }

    private static String text(Activity activity, File dataDir) {
        GpuDriverInstaller.Driver driver = GpuDriverInstaller.installed(activity.getFilesDir());
        String chip = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
                ? Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL : Build.HARDWARE + " " + Build.BOARD;
        return ReportText.build(BuildConfig.VERSION_NAME, Build.MANUFACTURER + " " + Build.MODEL, chip,
                memory(activity), Build.VERSION.RELEASE,
                driver != null ? driver.label : "the phone's own", lastUsed(dataDir),
                settings(dataDir), lastExit(activity),
                activity.getString(R.string.report_what_happened), activity.getString(R.string.report_where));
    }

    private static String memory(Activity activity) {
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        activity.getSystemService(ActivityManager.class).getMemoryInfo(info);
        return ByteSize.format(info.totalMem);
    }

    private static String settings(File dataDir) {
        File file = new File(dataDir, "gow2.toml");
        try {
            return ReportSettings.of(file.exists()
                    ? new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8) : "");
        } catch (IOException e) {
            Log.w(TAG, "could not read the settings", e);
            return "";
        }
    }

    // Android's own record: a crash in the game's native code leaves nothing in its log.
    private static String lastExit(Activity activity) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return "";
        }
        try {
            for (ApplicationExitInfo exit : activity.getSystemService(ActivityManager.class)
                    .getHistoricalProcessExitReasons(null, 0, 5)) {
                if (activity.getPackageName().equals(exit.getProcessName())) {
                    return ExitReason.name(exit.getReason(), exit.getStatus());
                }
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "no record of the last exit", e);
        }
        return "";
    }

    private static String lastUsed(File dataDir) {
        try {
            return LoggedDriver.read(LastLogProvider.newest(dataDir));
        } catch (IOException e) {
            Log.w(TAG, "could not read the last log", e);
            return "";
        }
    }

    private static void tell(Activity activity, String message) {
        Toast.makeText(activity, message, Toast.LENGTH_LONG).show();
    }
}
