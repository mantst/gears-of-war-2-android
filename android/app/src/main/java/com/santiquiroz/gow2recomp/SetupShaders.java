// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** The setup page's choice to prepare all shaders, kept in gow2.toml like the same row of the launch options. */
final class SetupShaders {
    private static final String TAG = "Gow2Activity";

    private SetupShaders() {
    }

    static boolean load(File dataDir) {
        try {
            return LaunchChoice.SHADERS.selection(read(settings(dataDir))) == LaunchChoice.ALL_SHADERS;
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "could not read the settings", e);
            return false;
        }
    }

    static void save(File dataDir, boolean all) {
        try {
            store(settings(dataDir), all);
        } catch (IOException | RuntimeException e) {
            // The game still starts, with the short preparation.
            Log.w(TAG, "could not keep the choice of shaders", e);
        }
    }

    /** Writes only a changed choice: a time limit written by hand stays when the box stays empty. */
    static void store(File settings, boolean all) throws IOException {
        String toml = read(settings);
        boolean before = LaunchChoice.SHADERS.selection(toml) == LaunchChoice.ALL_SHADERS;
        if (before != all) {
            LaunchSettings.save(settings, toml, LaunchChoice.SHADERS.apply(toml, all ? LaunchChoice.ALL_SHADERS : 0), false);
        }
    }

    private static String read(File settings) throws IOException {
        return settings.exists() ? new String(Files.readAllBytes(settings.toPath()), StandardCharsets.UTF_8) : "";
    }

    private static File settings(File dataDir) {
        return new File(dataDir, "gow2.toml");
    }
}
