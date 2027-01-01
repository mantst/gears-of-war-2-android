// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.Locale;

/** What is known about this phone's chip before the long copy of the game files starts. */
enum PhoneSupport {
    /** Snapdragon or MediaTek Dimensity: the families of the phones this version was played on. */
    KNOWN,
    /** Any other chip: nobody has reported on its GPU and driver. */
    UNTESTED;

    // MediaTek's Dimensity numbers start here (Dimensity 700 is mt6833). Below are Helio and older chips.
    private static final int FIRST_DIMENSITY = 6830;

    // A "6 GB" phone reports about 5500 MB (5535 on a Redmi Note 12 Pro 5G), a "4 GB" one less than 4000.
    private static final long LITTLE_MEMORY = 5L << 30;

    static boolean hasLittleMemory(long totalBytes) {
        return totalBytes > 0 && totalBytes < LITTLE_MEMORY;
    }

    static PhoneSupport of(String socManufacturer, String socModel, String hardware) {
        boolean known = isQualcomm(socManufacturer) || isQualcomm(hardware)
                || isDimensity(socModel) || isDimensity(hardware);
        return known ? KNOWN : UNTESTED;
    }

    // Build.SOC_MANUFACTURER is "QTI" or "Qualcomm" (Android 12 and later); Build.HARDWARE is "qcom".
    private static boolean isQualcomm(String name) {
        if (name == null) {
            return false;
        }
        String lower = name.trim().toLowerCase(Locale.ROOT);
        return lower.equals("qti") || lower.startsWith("qualcomm") || lower.startsWith("qcom");
    }

    // Build.SOC_MODEL is like "MT6877V/TTZA", Build.HARDWARE like "mt6877".
    private static boolean isDimensity(String name) {
        if (name == null) {
            return false;
        }
        String lower = name.trim().toLowerCase(Locale.ROOT);
        if (!lower.matches("mt6\\d{3}(\\D.*)?")) {
            return false;
        }
        return Integer.parseInt(lower.substring(2, 6)) >= FIRST_DIMENSITY;
    }
}
