// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class ReportTextTest {
    @Test
    public void asksFirstAndThenListsThePhone() {
        assertEquals("What?\n\n\nWhere?\n\n\nApp: 1.2\nPhone: Maker Model\nChip: QTI SM8475\nMemory: 7.2 GB\nAndroid: 15\n"
                + "GPU driver: v615\nGPU in the last log: Adreno, version 615.65\nSettings: a=1\n"
                + "Last time the app closed: low memory\n",
                ReportText.build("1.2", "Maker Model", "QTI SM8475", "7.2 GB", "15", "v615",
                        "Adreno, version 615.65", "a=1", "low memory", "What?", "Where?"));
    }

    @Test
    public void missingFactsSaySo() {
        String text = ReportText.build("1.2", null, " ", "", "15", "", "", "", "", "What?", "Where?");
        assertTrue(text.contains("Phone: unknown\nChip: unknown\n"));
        assertTrue(text.contains("GPU driver: unknown\n"));
    }

    @Test
    public void driverNamesAreBlankedAndAppVersionsStay() {
        String text = ReportText.build("0.4.23.3", "Maker Model", "chip", "8 GB", "15", "by some.one@example.org",
                "/home/somebody/driver", "", "", "What?", "Where?");
        assertTrue(text.contains("App: 0.4.23.3\n"));
        assertTrue(text.contains("GPU driver: by <email>\n"));
        assertTrue(text.contains("GPU in the last log: /home/<user>/driver\n"));
    }

    @Test
    public void theLogIsShortenedUntilTheLinkFits() {
        LogExcerpt log = new LogExcerpt();
        for (int i = 10; i < 30; i++) {
            log.add("[2026-12-29 22:05:" + i + ".000] [info] [gpu] [t1] " + i + " line " + i);
        }
        String all = ReportText.withLog("report\n", log, body -> true);
        assertTrue(all.contains("line 10\n") && all.contains("line 29\n"));
        String some = ReportText.withLog("report\n", log, body -> body.length() <= 200);
        assertTrue(some.length() <= 200 && some.length() > 150);
        assertTrue(some.contains("line 29\n") && !some.contains("line 10\n"));
        assertEquals("report\n", ReportText.withLog("report\n", log, body -> false));
    }
}
