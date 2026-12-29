// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;

/** Tells the owner of an untested phone, once and before the game is copied, what to expect. */
final class PhoneNotice {
    private static final String PREFERENCES = "phone_notice";
    private static final String KEY_SHOWN = "shown";

    private PhoneNotice() {
    }

    static boolean isNeeded(Context context) {
        return support() != PhoneSupport.TESTED && !preferences(context).getBoolean(KEY_SHOWN, false);
    }

    static void show(Activity activity, Runnable then) {
        int message = support() == PhoneSupport.UNTESTED_OTHER
                ? R.string.phone_notice_other : R.string.phone_notice_snapdragon;
        new AlertDialog.Builder(activity)
                .setTitle(R.string.phone_notice_title)
                .setMessage(activity.getString(message) + "\n\n" + activity.getString(R.string.phone_notice_tested))
                .setPositiveButton(R.string.phone_notice_continue, (dialog, which) -> {
                    preferences(activity).edit().putBoolean(KEY_SHOWN, true).apply();
                    then.run();
                })
                .setCancelable(false)
                .show();
    }

    private static PhoneSupport support() {
        String soc = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ? Build.SOC_MANUFACTURER : "";
        return PhoneSupport.of(Build.MODEL, soc, Build.HARDWARE);
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
