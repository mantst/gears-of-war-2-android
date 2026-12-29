// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.net.URLDecoder;

import org.junit.Test;

public class ReportLinkTest {
    @Test
    public void theBodySurvivesTheLink() throws Exception {
        String body = "What?\n¿Qué pasó? 1+1=2 & 50% #x; \"a\" [b] C:\\d\n```\n22:05 fps=30\n```\n";
        String link = ReportLink.of(body);
        assertTrue(link.matches("[\\x21-\\x7e]+"));
        assertEquals(body, URLDecoder.decode(link.substring(link.indexOf("?body=") + 6), "UTF-8"));
    }

    @Test
    public void aLinkGitHubRefusesDoesNotFit() {
        assertTrue(ReportLink.fits("word ".repeat(250)));
        assertFalse(ReportLink.fits("word ".repeat(400)));
    }
}
