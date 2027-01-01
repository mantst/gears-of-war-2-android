// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

/** One start screen row that stands for one or more gow2.toml keys. */
final class LaunchChoice {
    /** The file holds a combination that is not in the row's list. */
    static final int CUSTOM = -1;

    // The same choices as the game's own menu (gow2_options_phone.cpp).
    static final LaunchChoice RESOLUTION = new LaunchChoice(
            new String[]{"resolution_scale", "gow2_render_scale"}, 1, new String[][]{
                    {"1", "\"75\""}, {"1", "\"100\""}, {"2", "\"75\""}});
    static final LaunchChoice FRAMERATE = new LaunchChoice(
            new String[]{"gow2_unlock_fps", "gow2_fps_cap"}, 0, new String[][]{
                    {"true", "30"}, {"true", "45"}, {"true", "60"}, {"true", "0"}});
    static final LaunchChoice ASPECT = new LaunchChoice(
            new String[]{"gow2_widescreen", "present_letterbox"}, 0, new String[][]{
                    {"\"auto\"", "true"}, {"\"off\"", "true"}});

    // How long a start may prepare stored shaders: 30 seconds, or until all are done (0).
    static final int ALL_SHADERS = 1;
    static final LaunchChoice SHADERS = new LaunchChoice(
            new String[]{"vulkan_shader_prepare_seconds"}, 0, new String[][]{{"30"}, {"0"}});

    private final String[] keys;
    private final int defaultIndex;
    private final String[][] values;

    private LaunchChoice(String[] keys, int defaultIndex, String[][] values) {
        this.keys = keys;
        this.defaultIndex = defaultIndex;
        this.values = values;
    }

    /** The entry the settings file stands for; a missing key counts as its default. */
    int selection(String toml) {
        for (int i = 0; i < values.length; i++) {
            if (matches(toml, values[i])) {
                return i;
            }
        }
        return CUSTOM;
    }

    String apply(String toml, int selection) {
        String updated = toml;
        for (int i = 0; i < keys.length; i++) {
            updated = TomlRows.set(updated, keys[i], values[selection][i]);
        }
        return updated;
    }

    private boolean matches(String toml, String[] wanted) {
        for (int i = 0; i < keys.length; i++) {
            String current = TomlRows.get(toml, keys[i]);
            if (!wanted[i].equals(current == null ? values[defaultIndex][i] : current)) {
                return false;
            }
        }
        return true;
    }
}
