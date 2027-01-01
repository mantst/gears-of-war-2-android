// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Knows the phone drivers that crash this game: those the Adreno 650 was sold with. */
final class PhoneDriver {
    // "OpenGL ES 3.2 V@0502.0 (GIT@...)": the POCO F3's own driver, which loses the GPU in the first
    // level. 615.65 works. Nobody has tried one in between, so only the older series is warned about.
    private static final Pattern VERSION = Pattern.compile("V@0*(\\d+)\\.");
    private static final int FIRST_NOT_WARNED = 600;

    private PhoneDriver() {
    }

    /** False only when Android names the chip (12 and later) and it is not one with an Adreno 650. */
    static boolean mayHaveAdreno650(String socModel, String hardware) {
        String model = socModel == null ? "" : socModel.trim().toUpperCase(Locale.ROOT);
        if (model.startsWith("SM")) {
            return model.startsWith("SM8250");
        }
        return hardware != null && hardware.trim().toLowerCase(Locale.ROOT).startsWith("qcom");
    }

    /** Takes GL_RENDERER and GL_VERSION as the phone's own driver reports them. */
    static boolean crashesTheGame(String renderer, String version) {
        if (renderer == null || version == null || !renderer.matches(".*Adreno.*\\b650\\b.*")) {
            return false;
        }
        Matcher matcher = VERSION.matcher(version);
        return matcher.find() && Integer.parseInt(matcher.group(1)) < FIRST_NOT_WARNED;
    }
}
