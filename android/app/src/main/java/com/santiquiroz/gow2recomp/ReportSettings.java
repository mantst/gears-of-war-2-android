// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** The picture settings of gow2.toml that matter in a report; nothing else of the file is shown. */
final class ReportSettings {
    private static final String[] KEYS = {"resolution_scale", "gow2_render_scale", "gow2_unlock_fps", "gow2_fps_cap",
            "gow2_widescreen", "present_effect", "swap_post_effect", "gow2_native_renderer", "gow2_native_frontend",
            "vulkan_async_max_held_frames"};

    private ReportSettings() {
    }

    static String of(String toml) {
        List<String> found = new ArrayList<>();
        for (String key : KEYS) {
            Matcher row = Pattern.compile("(?m)^\\s*" + key + "\\s*=\\s*\"?([\\w.-]+)").matcher(toml);
            if (row.find()) {
                found.add(key + "=" + row.group(1));
            }
        }
        return found.isEmpty() ? "all default" : String.join(", ", found);
    }
}
