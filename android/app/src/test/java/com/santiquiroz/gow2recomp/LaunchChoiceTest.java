// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class LaunchChoiceTest {
    @Test
    public void anEmptyFileShowsTheDefaults() {
        assertEquals(2, LaunchChoice.RESOLUTION.selection(""));
        assertEquals(0, LaunchChoice.FRAMERATE.selection(""));
        assertEquals(0, LaunchChoice.ASPECT.selection(""));
    }

    @Test
    public void everyEntryIsReadBackAfterItIsWritten() {
        for (int i = 0; i < 4; i++) {
            assertEquals(i, LaunchChoice.RESOLUTION.selection(LaunchChoice.RESOLUTION.apply("", i)));
            assertEquals(i, LaunchChoice.FRAMERATE.selection(LaunchChoice.FRAMERATE.apply("", i)));
        }
        for (int i = 0; i < 2; i++) {
            assertEquals(i, LaunchChoice.ASPECT.selection(LaunchChoice.ASPECT.apply("", i)));
        }
    }

    @Test
    public void aHandWrittenCombinationIsCustom() {
        assertEquals(LaunchChoice.CUSTOM, LaunchChoice.FRAMERATE.selection("gow2_fps_cap = 40\n"));
        assertEquals(LaunchChoice.CUSTOM, LaunchChoice.ASPECT.selection("gow2_widescreen = \"21:9\"\n"));
    }

    @Test
    public void otherRowsStay() {
        String toml = "vsync = true\ngow2_fps_cap = 30\n";
        assertEquals("vsync = true\ngow2_fps_cap = 60\ngow2_unlock_fps = true\n",
                LaunchChoice.FRAMERATE.apply(toml, 2));
    }
}
