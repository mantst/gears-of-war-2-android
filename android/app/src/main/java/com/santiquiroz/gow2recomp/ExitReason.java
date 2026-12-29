// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

/** Plain words for ApplicationExitInfo's reasons (Android 11 and later). */
final class ExitReason {
    private static final int SIGKILL = 9;

    private ExitReason() {
    }

    static String name(int reason, int status) {
        switch (reason) {
            case 1:
                return "closed by itself (code " + status + ")";
            case 2:
                return status == SIGKILL ? "killed by the system (signal 9), often for lack of memory"
                        : "stopped by signal " + status;
            case 3:
                return "low memory";
            case 4:
                return "crash in the app's Java code";
            case 5:
                return "crash in the game's native code (signal " + status + ")";
            case 6:
                return "not responding";
            case 10:
                return "closed by the player";
            case 11:
                return "stopped by the player";
            default:
                return "Android's reason " + reason + ", status " + status;
        }
    }
}
