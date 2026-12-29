// SPDX-License-Identifier: BSD-3-Clause
package com.santiquiroz.gow2recomp;

/** Which screen refresh rates suit a frame limit. */
final class PanelRate {
    private static final float LOWEST_HZ = 59f;

    private PanelRate() {
    }

    /** True when the rate is a whole multiple of the frame limit and not below 60 Hz. */
    static boolean suits(float hz, int framesPerSecond) {
        if (framesPerSecond <= 0 || hz < LOWEST_HZ) {
            return false;
        }
        float ratio = hz / framesPerSecond;
        int whole = Math.round(ratio);
        return whole >= 1 && Math.abs(ratio - whole) < 0.02f * whole;
    }
}
