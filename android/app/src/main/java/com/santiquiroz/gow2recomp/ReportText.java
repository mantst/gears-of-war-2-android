// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.function.Predicate;

/** The text of a problem report: the facts a player should not have to look up, and two questions. */
final class ReportText {
    private ReportText() {
    }

    static String build(String appVersion, String phone, String chip, String memory, String android,
            String gpuDriver, String lastUsedDriver, String settings, String lastExit, String whatHappened,
            String whereInGame) {
        return whatHappened + "\n\n\n"
                + whereInGame + "\n\n\n"
                + "App: " + known(appVersion) + "\n"
                + "Phone: " + known(phone) + "\n"
                + "Chip: " + known(chip) + "\n"
                + "Memory: " + known(memory) + "\n"
                + "Android: " + known(android) + "\n"
                + "GPU driver: " + Redaction.of(known(gpuDriver)) + "\n"
                + "GPU in the last log: " + Redaction.of(known(lastUsedDriver)) + "\n"
                + "Settings: " + known(settings) + "\n"
                + "Last time the app closed: " + known(lastExit) + "\n";
    }

    /** The report with as many of the log's last lines as fit. */
    static String withLog(String report, LogExcerpt log, Predicate<String> fits) {
        for (int lines = log.size(); lines >= 0; lines--) {
            String full = report + "\n" + log.text(lines);
            if (fits.test(full)) {
                return full;
            }
        }
        return report;
    }

    private static String known(String value) {
        return value == null || value.trim().isEmpty() ? "unknown" : value.trim();
    }
}
