// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The lines of a game log that a public report needs: its errors and how it ended. Lines about the
 * network, the player's profile or the phone's identity are left out; {@link Redaction} blanks the rest.
 */
final class LogExcerpt {
    private static final int MAX_ERRORS = 5;
    private static final int MAX_LAST = 25;
    private static final int MAX_LINE = 110;
    // [2026-12-29 22:05:34.291] [error] [gpu] [t24218] text
    private static final Pattern LINE = Pattern.compile(
            "\\[\\S+ (\\d\\d:\\d\\d:\\d\\d)\\S*\\] \\[(\\w+)\\] \\[(\\w+)\\] \\[t\\d+\\] (.*)");
    private static final Pattern PRIVATE = Pattern.compile(
            "(?i)PCOPTIONS set|user[_ ]?name|nick_?name|account_?name|net|peer|host|upnp|gamertag|xuid|player|address"
                    + "|wi-?fi|wlan|ssid|\\bserial(no|[_ ]?number)?\\b|android_?id|\\bimei\\b"
                    // IPv4, IPv6 and hardware addresses. A "::" with no digit, or inside a C++ name, is not one.
                    + "|(\\d{1,3}\\.){3}\\d{1,3}|([0-9a-f]{1,4}:){3,}|([0-9a-f]{2}-){5}[0-9a-f]{2}"
                    + "|(?<!\\w)(?=[a-f:]*\\d)[0-9a-f]{1,4}(:[0-9a-f]{1,4})*::(?!\\w)"
                    + "|(?<!\\w)(?=[a-f:]*\\d)([0-9a-f]{1,4}(:[0-9a-f]{1,4})*)?::[0-9a-f]{1,4}(?!\\w)");

    // Every start of the game writes these; the link to the report has room for few lines.
    private static final Pattern NOISE = Pattern.compile("SCRIPTPATCH |WIDESCREEN |PCOPTIONS shortcut |NATIVE[A-Z]+ "
            + "|ResolvePath\\(cache:|\\[NtCreateFile\\] FAILED: path='D:");

    private final Set<String> errors = new LinkedHashSet<>();
    private final Deque<String> last = new ArrayDeque<>();
    private String lastKind = "";

    static LogExcerpt of(File log) throws IOException {
        LogExcerpt excerpt = new LogExcerpt();
        if (log == null) {
            return excerpt;
        }
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                Files.newInputStream(log.toPath()), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                excerpt.add(line);
            }
        }
        return excerpt;
    }

    void add(String line) {
        Matcher parts = LINE.matcher(line);
        if (!parts.matches() || PRIVATE.matcher(parts.group(4)).find()
                || NOISE.matcher(parts.group(4)).lookingAt()) {
            return;
        }
        String safe = Redaction.of(parts.group(4));
        String text = safe.length() <= MAX_LINE ? safe : safe.substring(0, MAX_LINE) + "...";
        String level = parts.group(2);
        if ((level.equals("error") || level.equals("critical")) && errors.size() < MAX_ERRORS) {
            errors.add(level + " " + parts.group(3) + ": " + text);
        }
        // Of a run of alike lines (a stutter report per frame) only the newest is kept.
        String kind = level + parts.group(3) + firstWords(text);
        if (kind.equals(lastKind)) {
            last.removeLast();
        }
        lastKind = kind;
        last.addLast(parts.group(1) + " " + (level.equals("info") ? "" : level + " ") + text);
        if (last.size() > MAX_LAST) {
            last.removeFirst();
        }
    }

    private static String firstWords(String text) {
        String[] words = text.split(" ", 3);
        return words.length < 3 ? text : words[0] + " " + words[1];
    }

    /** The excerpt with at most this many of the last lines; empty when the log had none. */
    String text(int lastLines) {
        List<String> lines = new ArrayList<>();
        if (!errors.isEmpty()) {
            lines.add("Errors:");
            lines.addAll(errors);
        }
        List<String> end = new ArrayList<>(last);
        end = end.subList(Math.max(0, end.size() - lastLines), end.size());
        if (!end.isEmpty()) {
            lines.add("Last lines:");
            lines.addAll(end);
        }
        return lines.isEmpty() ? "" : "```\n" + String.join("\n", lines).replace("```", "~~~") + "\n```\n";
    }

    int size() {
        return last.size();
    }
}
