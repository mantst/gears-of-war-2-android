// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.nio.charset.StandardCharsets;

/**
 * The address of GitHub's new-issue page with the report filled in. A player who is not signed in is sent
 * to a sign-in address that holds this one encoded again, and the browser repeats that address as the
 * referrer. GitHub answers "Whoops, something went wrong" when address, referrer, cookies and the other
 * headers exceed about 6,500 characters together (measured).
 */
final class ReportLink {
    private static final String NEW_ISSUE = "https://github.com/mantst/gears-of-war-2-android/issues/new";
    private static final String SIGN_IN = "https://github.com/login?return_to=";
    // Leaves 2,700 characters for the browser's cookies and headers.
    private static final int MAX_COST = 3800;
    private static final String PLAIN = "-_.~:/,()*!@";

    private ReportLink() {
    }

    static String of(String body) {
        return NEW_ISSUE + "?body=" + encode(body, true);
    }

    static boolean fits(String body) {
        String link = of(body);
        return link.length() + SIGN_IN.length() + encode(link, false).length() <= MAX_COST;
    }

    static String page() {
        return NEW_ISSUE;
    }

    // A space as + and common signs as they are: "%20" would grow to "%2520" in the sign-in address.
    private static String encode(String text, boolean compact) {
        StringBuilder out = new StringBuilder();
        for (byte b : text.getBytes(StandardCharsets.UTF_8)) {
            char c = (char) (b & 0xff);
            boolean plain = c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9'
                    || (compact ? PLAIN : "-_.~").indexOf(c) >= 0;
            if (plain) {
                out.append(c);
            } else if (c == ' ' && compact) {
                out.append('+');
            } else {
                out.append(String.format("%%%02X", (int) c));
            }
        }
        return out.toString();
    }
}
