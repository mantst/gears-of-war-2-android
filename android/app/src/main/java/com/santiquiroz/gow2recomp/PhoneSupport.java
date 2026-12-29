// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.Locale;
import java.util.Set;

/** What is known about this phone before the long copy of the game files starts. */
enum PhoneSupport {
    /** Played on by this version's testers. */
    TESTED,
    /** Same family of GPU as the tested phones, but nobody has reported on this model. */
    UNTESTED_SNAPDRAGON,
    /** Another maker's chip, usually with a Mali GPU. */
    UNTESTED_OTHER;

    // POCO F3; OnePlus 10T (the three regions of one phone).
    private static final Set<String> TESTED_MODELS = Set.of("M2012K11AG", "CPH2413", "CPH2415", "CPH2417");

    static PhoneSupport of(String model, String socManufacturer, String hardware) {
        if (model != null && TESTED_MODELS.contains(model.trim().toUpperCase(Locale.ROOT))) {
            return TESTED;
        }
        return isQualcomm(socManufacturer) || isQualcomm(hardware) ? UNTESTED_SNAPDRAGON : UNTESTED_OTHER;
    }

    // Build.SOC_MANUFACTURER is "QTI" or "Qualcomm" (Android 12 and later); Build.HARDWARE is "qcom".
    private static boolean isQualcomm(String name) {
        if (name == null) {
            return false;
        }
        String lower = name.trim().toLowerCase(Locale.ROOT);
        return lower.equals("qti") || lower.startsWith("qualcomm") || lower.startsWith("qcom");
    }
}
