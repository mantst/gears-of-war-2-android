// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The GPU and driver version that a game log starts with. Android has no way to ask for them without
 * starting Vulkan, and the log names the driver that was really used.
 */
final class LoggedDriver {
    private static final int LINES = 400;
    private static final Pattern DEVICE = Pattern.compile(
            "Vulkan device '([^']+)': .*vendor 0x([0-9A-Fa-f]+), .*driver version 0x([0-9A-Fa-f]+)");
    private static final Pattern INFO = Pattern.compile("\\* driverInfo: (.+)");
    private static final Pattern MALI_RELEASE = Pattern.compile("r[0-9]+p[0-9]+");
    private static final long QUALCOMM = 0x5143;
    private static final long QUALCOMM_OWN_DRIVER = 0x80000000L;

    private LoggedDriver() {
    }

    /** Such as "Adreno (TM) 730, version 615.98"; empty when the log does not say. */
    static String read(File log) {
        if (log == null) {
            return "";
        }
        StringBuilder start = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                Files.newInputStream(log.toPath()), StandardCharsets.UTF_8))) {
            String line;
            for (int i = 0; i < LINES && (line = reader.readLine()) != null; i++) {
                start.append(line).append('\n');
            }
        } catch (IOException e) {
            return "";
        }
        return parse(start.toString());
    }

    static String parse(String log) {
        Matcher device = DEVICE.matcher(log);
        if (!device.find()) {
            return "";
        }
        Matcher info = INFO.matcher(log);
        return device.group(1) + ", version " + version(Long.parseLong(device.group(2), 16),
                Long.parseLong(device.group(3), 16), info.find() ? info.group(1).trim() : "");
    }

    private static String version(long vendor, long number, String info) {
        if (info.contains("Mesa")) {
            return info;  // Turnip and other open drivers
        }
        Matcher mali = MALI_RELEASE.matcher(info);
        if (mali.find()) {
            return mali.group();
        }
        if (vendor == QUALCOMM && (number & QUALCOMM_OWN_DRIVER) != 0) {
            return ((number >> 12) & 0x3FF) + "." + (number & 0xFFF);  // "615.65" as Qualcomm names it
        }
        return "0x" + Long.toHexString(number);
    }
}
