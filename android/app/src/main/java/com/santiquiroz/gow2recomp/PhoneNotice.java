// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;

/** Tells the owner of a phone with little memory or an untested chip, once and before the game is copied, what to expect. */
final class PhoneNotice {
    private static final String PREFERENCES = "phone_notice";
    private static final String KEY_CHIP_SHOWN = "shown";
    private static final String KEY_MEMORY_SHOWN = "memory_shown";

    private PhoneNotice() {
    }

    static boolean isNeeded(Context context) {
        return needsChipNotice(context) || needsMemoryNotice(context);
    }

    /** One window for both; the chip's text when neither applies (EXTRA_PHONE_NOTICE). */
    static void show(Activity activity, Runnable then) {
        boolean memory = needsMemoryNotice(activity);
        boolean chip = needsChipNotice(activity) || !memory;
        StringBuilder message = new StringBuilder();
        if (memory) {
            message.append(activity.getString(R.string.phone_notice_memory)).append("\n\n");
        }
        if (chip) {
            message.append(activity.getString(R.string.phone_notice_chip)).append("\n\n");
        }
        message.append(activity.getString(R.string.phone_notice_go_on));
        new AlertDialog.Builder(activity)
                .setTitle(memory ? R.string.phone_notice_memory_title : R.string.phone_notice_title)
                .setMessage(message)
                .setPositiveButton(R.string.phone_notice_continue, (dialog, which) -> {
                    SharedPreferences.Editor editor = preferences(activity).edit();
                    if (memory) {
                        editor.putBoolean(KEY_MEMORY_SHOWN, true);
                    }
                    if (chip) {
                        editor.putBoolean(KEY_CHIP_SHOWN, true);
                    }
                    editor.apply();
                    then.run();
                })
                .setCancelable(false)
                .show();
    }

    private static boolean needsChipNotice(Context context) {
        return support() == PhoneSupport.UNTESTED && !preferences(context).getBoolean(KEY_CHIP_SHOWN, false);
    }

    private static boolean needsMemoryNotice(Context context) {
        return PhoneSupport.hasLittleMemory(totalMemory(context))
                && !preferences(context).getBoolean(KEY_MEMORY_SHOWN, false);
    }

    private static long totalMemory(Context context) {
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        context.getSystemService(ActivityManager.class).getMemoryInfo(info);
        return info.totalMem;
    }

    private static PhoneSupport support() {
        boolean named = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S;
        return PhoneSupport.of(named ? Build.SOC_MANUFACTURER : "", named ? Build.SOC_MODEL : "", Build.HARDWARE);
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
