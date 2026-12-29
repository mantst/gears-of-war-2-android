// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class ReportSettingsTest {
    @Test
    public void listsOnlyPictureSettings() {
        assertEquals("resolution_scale=1, gow2_render_scale=75, gow2_fps_cap=30, present_effect=sgsr",
                ReportSettings.of("# comment\ngow2_fps_cap = 30\npresent_effect = \"sgsr\"\nresolution_scale = 1\n"
                        + "gow2_render_scale = \"75\"\nnet_public_address = \"home.example.org\"\nuser_name = \"Me\"\n"));
        assertEquals("all default", ReportSettings.of(""));
    }

    @Test
    public void exitReasonsAreInPlainWords() {
        assertEquals("crash in the game's native code (signal 6)", ExitReason.name(5, 6));
        assertEquals("killed by the system (signal 9), often for lack of memory", ExitReason.name(2, 9));
        assertEquals("low memory", ExitReason.name(3, 0));
        assertEquals("Android's reason 13, status 0", ExitReason.name(13, 0));
    }
}
