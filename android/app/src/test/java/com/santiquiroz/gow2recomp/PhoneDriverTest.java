// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class PhoneDriverTest {
    private static final String F3 = "OpenGL ES 3.2 V@0502.0 (GIT@db3d445dbc, Ia06b22fa1a, 1633355031) (Date:10/04/21)";

    @Test
    public void warnsAboutTheOldDriverOfTheAdreno650Only() {
        assertTrue(PhoneDriver.crashesTheGame("Adreno (TM) 650", F3));
        assertTrue(PhoneDriver.crashesTheGame("Adreno (TM) 650", "OpenGL ES 3.2 V@512.0 (GIT@1)"));
        assertFalse(PhoneDriver.crashesTheGame("Adreno (TM) 650", "OpenGL ES 3.2 V@0615.65 (GIT@1)"));
        assertFalse(PhoneDriver.crashesTheGame("Adreno (TM) 730", F3));
        assertFalse(PhoneDriver.crashesTheGame("Mali-G68", "OpenGL ES 3.2 v1.r32p1"));
    }

    @Test
    public void staysQuietWhenTheDriverIsNotKnown() {
        assertFalse(PhoneDriver.crashesTheGame(null, F3));
        assertFalse(PhoneDriver.crashesTheGame("Adreno (TM) 650", null));
        assertFalse(PhoneDriver.crashesTheGame("Adreno (TM) 650", "OpenGL ES 3.2"));
    }

    @Test
    public void looksCloserOnlyAtChipsThatMayHaveAnAdreno650() {
        assertTrue(PhoneDriver.mayHaveAdreno650("SM8250", "qcom"));
        assertTrue(PhoneDriver.mayHaveAdreno650("SM8250-AC", "qcom"));
        assertTrue(PhoneDriver.mayHaveAdreno650("", "qcom"));
        assertTrue(PhoneDriver.mayHaveAdreno650("unknown", "qcom"));
        assertFalse(PhoneDriver.mayHaveAdreno650("SM8475", "qcom"));
        assertFalse(PhoneDriver.mayHaveAdreno650("MT6877V/TTZA", "mt6877"));
        assertFalse(PhoneDriver.mayHaveAdreno650(null, null));
    }
}
