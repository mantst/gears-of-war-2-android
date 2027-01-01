// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp.setup;

public final class GameFolder {
    public static final String MAIN_EXECUTABLE = "default.xex";
    public static final String DATA_FOLDER = "GearGame";

    private GameFolder() {
    }

    public static boolean containsMainExecutable(String[] names) {
        if (names == null) {
            return false;
        }
        for (String name : names) {
            if (matchesMainExecutable(name)) {
                return true;
            }
        }
        return false;
    }

    public static boolean containsGameData(String[] relativePaths, long[] sizes) {
        if (relativePaths == null || sizes == null) {
            return false;
        }
        int count = Math.min(relativePaths.length, sizes.length);
        for (int i = 0; i < count; i++) {
            if (sizes[i] > 0 && isBelowDataFolder(relativePaths[i])) {
                return true;
            }
        }
        return false;
    }

    private static boolean matchesMainExecutable(String name) {
        if (name == null) {
            return false;
        }
        return MAIN_EXECUTABLE.equalsIgnoreCase(name);
    }

    private static boolean isBelowDataFolder(String relativePath) {
        if (relativePath == null) {
            return false;
        }
        int slash = relativePath.indexOf('/');
        if (slash <= 0 || slash == relativePath.length() - 1) {
            return false;
        }
        return DATA_FOLDER.equalsIgnoreCase(relativePath.substring(0, slash));
    }
}
