// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.regex.Pattern;

/** Blanks the personal part of a line and keeps the rest, for text that goes into a public report. */
final class Redaction {
    private static final Pattern EMAIL = Pattern.compile("[\\w.+-]+@[\\w-]+(\\.[\\w-]+)+");
    private static final Pattern HOME = Pattern.compile("(?i)((?:[a-z]:[\\\\/]+Users|/home|/Users)[\\\\/]+)[^\\\\/'\":]+");
    // A memory card's number is its own, so it tells one phone from another.
    private static final Pattern CARD = Pattern.compile("/storage/[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}/");
    // Folders and files the player named. The app's own folder under Android/data stays.
    private static final Pattern SHARED = Pattern.compile(
            "((?:/storage/emulated/\\d+|/storage/self/primary|/storage/<card>|/sdcard)/)"
                    + "(?!Android/data/)(?:(?!: )[^\"])+");
    private static final Pattern CONTENT = Pattern.compile("content://\\S+");
    // A wireless controller can be renamed after its owner; the vendor and product numbers say what it is.
    private static final Pattern CONTROLLER = Pattern.compile("(OnControllerDevice\\w*:? )\".*\"");

    private Redaction() {
    }

    static String of(String text) {
        text = EMAIL.matcher(text).replaceAll("<email>");
        text = HOME.matcher(text).replaceAll("$1<user>");
        text = CARD.matcher(text).replaceAll("/storage/<card>/");
        text = SHARED.matcher(text).replaceAll("$1<path>");
        text = CONTENT.matcher(text).replaceAll("content://<file>");
        return CONTROLLER.matcher(text).replaceAll("$1\"<name>\"");
    }
}
