// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import com.santiquiroz.gow2recomp.setup.GameFolder;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;

/** Which default.xex the player has: the same 64-bit FNV-1a as src/gow2_xex_identity.h. */
final class GameEdition {
    /** The US retail release, the only one this port was made from. */
    static final long US_RETAIL = 0xFAC26BECC11DA6A6L;

    private static final long BASIS = 0xCBF29CE484222325L;
    private static final long PRIME = 0x100000001B3L;

    private GameEdition() {
    }

    /** The main file in the game folder whatever its case, or null. */
    static File mainFile(File gameDir) {
        String[] names = gameDir.list();
        if (names == null) {
            return null;
        }
        for (String name : names) {
            if (GameFolder.containsMainExecutable(new String[] {name})) {
                return new File(gameDir, name);
            }
        }
        return null;
    }

    static long hash(File file) throws IOException {
        try (InputStream in = new FileInputStream(file)) {
            return hash(in);
        }
    }

    static long hash(InputStream in) throws IOException {
        byte[] buffer = new byte[1024 * 1024];
        long hash = BASIS;
        int read;
        while ((read = in.read(buffer)) != -1) {
            hash = update(hash, buffer, read);
        }
        return hash;
    }

    private static long update(long hash, byte[] bytes, int count) {
        for (int i = 0; i < count; i++) {
            hash = (hash ^ (bytes[i] & 0xFF)) * PRIME;
        }
        return hash;
    }
}
