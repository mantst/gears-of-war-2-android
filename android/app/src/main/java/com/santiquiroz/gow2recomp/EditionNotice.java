// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;

import java.io.File;
import java.io.IOException;

/** Tells the player, once for each set of files, that the game files are not the supported release. */
final class EditionNotice {
    private static final String TAG = "gow2";
    private static final String PREFERENCES = "edition_notice";
    // The file is read again only when its size or date changes.
    private static final String KEY_FILE = "file";
    private static final String KEY_HASH = "hash";
    private static final String KEY_ACCEPTED = "accepted";

    private EditionNotice() {
    }

    static boolean isNeeded(Context context, File gameDir) {
        File file = GameEdition.mainFile(gameDir);
        if (file == null) {
            return false;
        }
        SharedPreferences preferences = preferences(context);
        String stamp = file.length() + ":" + file.lastModified();
        long hash;
        if (stamp.equals(preferences.getString(KEY_FILE, null)) && preferences.contains(KEY_HASH)) {
            hash = preferences.getLong(KEY_HASH, 0L);
        } else {
            try {
                hash = GameEdition.hash(file);
            } catch (IOException e) {
                Log.w(TAG, "could not read " + file, e);
                return false;
            }
            preferences.edit().putString(KEY_FILE, stamp).putLong(KEY_HASH, hash).apply();
        }
        if (hash == GameEdition.US_RETAIL) {
            return false;
        }
        return !preferences.contains(KEY_ACCEPTED) || preferences.getLong(KEY_ACCEPTED, 0L) != hash;
    }

    static void show(Activity activity, Runnable playAnyway, Runnable chooseFiles) {
        new AlertDialog.Builder(activity)
                .setTitle(R.string.edition_notice_title)
                .setMessage(R.string.edition_notice_text)
                .setPositiveButton(R.string.edition_notice_choose, (dialog, which) -> chooseFiles.run())
                .setNegativeButton(R.string.edition_notice_continue, (dialog, which) -> {
                    SharedPreferences preferences = preferences(activity);
                    preferences.edit().putLong(KEY_ACCEPTED, preferences.getLong(KEY_HASH, 0L)).apply();
                    playAnyway.run();
                })
                .setCancelable(false)
                .show();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
