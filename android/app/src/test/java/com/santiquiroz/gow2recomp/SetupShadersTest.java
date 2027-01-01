// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public class SetupShadersTest {
    private static final String KEY = "vulkan_shader_prepare_seconds";

    @Rule
    public final TemporaryFolder folder = new TemporaryFolder();

    @Test
    public void anEmptyBoxWritesNothing() throws IOException {
        File settings = new File(folder.getRoot(), "gow2.toml");
        SetupShaders.store(settings, false);
        assertFalse(settings.exists());
    }

    @Test
    public void allShadersMeansNoTimeLimitAndCanBeTakenBack() throws IOException {
        File settings = new File(folder.getRoot(), "gow2.toml");
        Files.write(settings.toPath(), "gow2_fps_cap = 30\n".getBytes(StandardCharsets.UTF_8));
        SetupShaders.store(settings, true);
        assertEquals("0", TomlRows.get(read(settings), KEY));
        assertEquals("30", TomlRows.get(read(settings), "gow2_fps_cap"));
        SetupShaders.store(settings, false);
        assertEquals("30", TomlRows.get(read(settings), KEY));
    }

    @Test
    public void aLimitWrittenByHandStays() throws IOException {
        File settings = new File(folder.getRoot(), "gow2.toml");
        Files.write(settings.toPath(), (KEY + " = 90\n").getBytes(StandardCharsets.UTF_8));
        SetupShaders.store(settings, false);
        assertEquals("90", TomlRows.get(read(settings), KEY));
    }

    private static String read(File file) throws IOException {
        return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
    }
}
