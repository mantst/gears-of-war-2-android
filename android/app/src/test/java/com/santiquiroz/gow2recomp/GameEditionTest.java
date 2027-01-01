// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public class GameEditionTest {
    @Rule
    public final TemporaryFolder folder = new TemporaryFolder();

    @Test
    public void hashesLikeTheGame() throws IOException {
        assertEquals(0xCBF29CE484222325L, GameEdition.hash(new ByteArrayInputStream(new byte[0])));
        assertEquals(0xAF63DC4C8601EC8CL, hashOf("a"));
        assertEquals(0x85944171F73967E8L, hashOf("foobar"));
    }

    @Test
    public void hashesBytesAbove127() throws IOException {
        assertEquals((0xCBF29CE484222325L ^ 0xFFL) * 0x100000001B3L,
                GameEdition.hash(new ByteArrayInputStream(new byte[] {(byte) 0xFF})));
    }

    @Test
    public void findsTheMainFileInAnyCase() throws IOException {
        assertNull(GameEdition.mainFile(folder.getRoot()));
        assertNull(GameEdition.mainFile(new File(folder.getRoot(), "missing")));
        File file = folder.newFile("Default.XEX");
        Files.write(file.toPath(), "foobar".getBytes(StandardCharsets.US_ASCII));
        assertEquals("Default.XEX", GameEdition.mainFile(folder.getRoot()).getName());
        assertEquals(0x85944171F73967E8L, GameEdition.hash(file));
    }

    private static long hashOf(String text) throws IOException {
        return GameEdition.hash(new ByteArrayInputStream(text.getBytes(StandardCharsets.US_ASCII)));
    }
}
