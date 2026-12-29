// SPDX-License-Identifier: BSD-3-Clause
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class PanelRateTest {
    @Test
    public void takesWholeMultiplesOnly() {
        assertTrue(PanelRate.suits(60f, 30));
        assertTrue(PanelRate.suits(59.94f, 30));
        assertTrue(PanelRate.suits(90f, 45));
        assertTrue(PanelRate.suits(120.00001f, 40));
        assertFalse(PanelRate.suits(60f, 45));
        assertFalse(PanelRate.suits(90f, 60));
    }

    @Test
    public void staysAtSixtyOrMore() {
        assertFalse(PanelRate.suits(30f, 30));
        assertFalse(PanelRate.suits(48f, 24));
    }

    @Test
    public void unlimitedHasNoPreference() {
        assertFalse(PanelRate.suits(120f, 0));
    }
}
