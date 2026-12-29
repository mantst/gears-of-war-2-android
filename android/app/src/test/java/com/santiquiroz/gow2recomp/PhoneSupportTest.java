// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class PhoneSupportTest {
    @Test
    public void testedPhonesAreKnownByModel() {
        assertEquals(PhoneSupport.TESTED, PhoneSupport.of("M2012K11AG", "QTI", "qcom"));
        assertEquals(PhoneSupport.TESTED, PhoneSupport.of("CPH2415", "QTI", "qcom"));
        assertEquals(PhoneSupport.TESTED, PhoneSupport.of(" cph2417 ", null, null));
    }

    @Test
    public void otherSnapdragonPhonesAreUntested() {
        assertEquals(PhoneSupport.UNTESTED_SNAPDRAGON, PhoneSupport.of("SM-S938B", "QTI", "qcom"));
        assertEquals(PhoneSupport.UNTESTED_SNAPDRAGON, PhoneSupport.of("Pixel 5", "Qualcomm", "redfin"));
        assertEquals(PhoneSupport.UNTESTED_SNAPDRAGON, PhoneSupport.of("Android 11 phone", "", "qcom"));
    }

    @Test
    public void otherChipsAndUnknownPhonesGetTheStrongerNotice() {
        assertEquals(PhoneSupport.UNTESTED_OTHER, PhoneSupport.of("2412DPC0AG", "Mediatek", "mt6899"));
        assertEquals(PhoneSupport.UNTESTED_OTHER, PhoneSupport.of("SM-S901B", "Samsung", "s5e9925"));
        assertEquals(PhoneSupport.UNTESTED_OTHER, PhoneSupport.of("SM-X205", "Spreadtrum", "ums512"));
        assertEquals(PhoneSupport.UNTESTED_OTHER, PhoneSupport.of("Pixel 9", "Google", "tokay"));
        assertEquals(PhoneSupport.UNTESTED_OTHER, PhoneSupport.of(null, null, null));
    }
}
