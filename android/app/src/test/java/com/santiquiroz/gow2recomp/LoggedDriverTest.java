// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

public class LoggedDriverTest {
    private static final String QUALCOMM = "[info] Vulkan device 'Adreno (TM) 730': API 1.1.128, vendor 0x5143, "
            + "device 0x7030002, driver version 0x80267062\n"
            + "[info] * driverInfo: Driver Build: 0c393b63cf, I94e2bd5684, 1746191168\nDate: 05/02/25\n";

    @Rule
    public TemporaryFolder temporaryFolder = new TemporaryFolder();

    @Test
    public void qualcommVersionIsWrittenAsQualcommDoes() {
        assertEquals("Adreno (TM) 730, version 615.98", LoggedDriver.parse(QUALCOMM));
    }

    @Test
    public void maliVersionIsItsRelease() {
        assertEquals("Mali-G52, version r34p0", LoggedDriver.parse(
                "Vulkan device 'Mali-G52': API 1.1.191, vendor 0x13B5, device 0x74021000, driver version 0x8800000\n"
                + "* driverInfo: v1.r34p0-01eac0.ab7ff64a33c26144175106a0ec40fedb\n"));
    }

    @Test
    public void turnipSaysItsMesaVersion() {
        assertEquals("Turnip Adreno (TM) 650, version Mesa 26.1.0", LoggedDriver.parse(
                "Vulkan device 'Turnip Adreno (TM) 650': API 1.3.1, vendor 0x5143, device 0x1, driver version 0x6801000\n"
                + "* driverInfo: Mesa 26.1.0\n"));
    }

    @Test
    public void unknownDriverKeepsItsNumber() {
        assertEquals("Xclipse 920, version 0x2003", LoggedDriver.parse(
                "Vulkan device 'Xclipse 920': API 1.3.1, vendor 0x144D, device 0x1, driver version 0x2003\n"));
    }

    @Test
    public void readsALogAndSurvivesAMissingOne() throws IOException {
        File log = temporaryFolder.newFile("gow2_001.log");
        assertEquals("", LoggedDriver.read(log));
        Files.write(log.toPath(), QUALCOMM.getBytes(StandardCharsets.UTF_8));
        assertEquals("Adreno (TM) 730, version 615.98", LoggedDriver.read(log));
        assertEquals("", LoggedDriver.read(null));
        assertEquals("", LoggedDriver.read(new File(temporaryFolder.getRoot(), "none.log")));
    }
}
