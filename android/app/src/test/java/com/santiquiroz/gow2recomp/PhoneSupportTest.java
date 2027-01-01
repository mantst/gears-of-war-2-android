// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class PhoneSupportTest {
    @Test
    public void snapdragonPhonesGetNoNotice() {
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("QTI", "SM8250", "qcom"));
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("Qualcomm", "SM7250", "redfin"));
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("", "", "qcom"));
    }

    @Test
    public void dimensityPhonesGetNoNotice() {
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("Mediatek", "MT6877V/TTZA", "mt6877"));
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("Mediatek", "MT6991", "mt6991"));
        assertEquals(PhoneSupport.KNOWN, PhoneSupport.of("", "", "mt6833"));
    }

    @Test
    public void otherChipsGetTheNotice() {
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Mediatek", "MT6765V/CB", "mt6765"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Mediatek", "MT6789", "mt6789"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Mediatek", "MT8183", "mt8183"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Samsung", "s5e9925", "s5e9925"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Spreadtrum", "T618", "ums512"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of("Google", "Tensor G4", "tokay"));
        assertEquals(PhoneSupport.UNTESTED, PhoneSupport.of(null, null, null));
    }

    @Test
    public void onlyPhonesBelowSixGigabytesHaveLittleMemory() {
        assertTrue(PhoneSupport.hasLittleMemory(2800L << 20));
        assertTrue(PhoneSupport.hasLittleMemory(3900L << 20));
        assertFalse(PhoneSupport.hasLittleMemory(5535L << 20));
        assertFalse(PhoneSupport.hasLittleMemory(7226L << 20));
        assertFalse(PhoneSupport.hasLittleMemory(0L));
    }
}
