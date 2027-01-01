// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp.setup;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class GameFolderTest {
    @Test
    public void matchesMainExecutableIgnoringCase() {
        assertTrue(GameFolder.containsMainExecutable(new String[]{"DEFAULT.XEX"}));
    }

    @Test
    public void matchesMainExecutableAmongOthers() {
        assertTrue(GameFolder.containsMainExecutable(new String[]{"foo", "default.xex"}));
    }

    @Test
    public void rejectsNullArray() {
        assertFalse(GameFolder.containsMainExecutable(null));
    }

    @Test
    public void rejectsEmptyArray() {
        assertFalse(GameFolder.containsMainExecutable(new String[]{}));
    }

    @Test
    public void rejectsSimilarExtension() {
        assertFalse(GameFolder.containsMainExecutable(new String[]{"default.xex.bak"}));
    }

    @Test
    public void ignoresNullElements() {
        assertFalse(GameFolder.containsMainExecutable(new String[]{null}));
    }

    @Test
    public void acceptsNonEmptyFileBelowGearGame() {
        String[] paths = {"default.xex", "GearGame/CookedXenon/Startup.xxx"};
        long[] sizes = {1024L, 4096L};
        assertTrue(GameFolder.containsGameData(paths, sizes));
    }

    @Test
    public void matchesGearGameFolderIgnoringCase() {
        assertTrue(GameFolder.containsGameData(
                new String[]{"default.xex", "geargame/sub/data.bin"},
                new long[]{1024L, 128L}));
        assertTrue(GameFolder.containsGameData(
                new String[]{"GEARGAME/data.bin"},
                new long[]{1L}));
    }

    @Test
    public void rejectsEmptyGearGameFolder() {
        String[] paths = {"default.xex", "GearGame/empty.bin"};
        long[] sizes = {1024L, 0L};
        assertFalse(GameFolder.containsGameData(paths, sizes));
    }

    @Test
    public void rejectsMissingGearGameFolder() {
        String[] paths = {"default.xex", "Other/data.bin"};
        long[] sizes = {1024L, 4096L};
        assertFalse(GameFolder.containsGameData(paths, sizes));
    }

    @Test
    public void rejectsGearGameNotAtRootOrAsFile() {
        String[] paths = {"sub/GearGame/data.bin", "GearGame", "GearGame/"};
        long[] sizes = {100L, 100L, 100L};
        assertFalse(GameFolder.containsGameData(paths, sizes));
    }

    @Test
    public void rejectsNullOrEmptyGameDataInputs() {
        assertFalse(GameFolder.containsGameData(null, new long[]{1L}));
        assertFalse(GameFolder.containsGameData(new String[]{"GearGame/a"}, null));
        assertFalse(GameFolder.containsGameData(new String[]{}, new long[]{}));
    }
}
