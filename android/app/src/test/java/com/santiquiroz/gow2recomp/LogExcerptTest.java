// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

public class LogExcerptTest {
    private static final String AT = "[2026-12-29 22:05:34.291] ";

    @Rule
    public TemporaryFolder temporaryFolder = new TemporaryFolder();

    @Test
    public void showsErrorsOnceAndTheLastLines() {
        LogExcerpt log = new LogExcerpt();
        log.add(AT + "[error] [gpu] [t24218] Failed to await fences");
        log.add(AT + "[error] [gpu] [t24218] Failed to await fences");
        log.add("Date: 05/02/25");
        log.add(AT + "[info] [core] [t1] SCRIPTPATCH wire: wire=2");
        log.add(AT + "[error] [fs] [t1] ResolvePath(cache:) failed - device not found");
        log.add(AT + "[info] [core] [t1] Window closing");
        assertEquals("```\nErrors:\nerror gpu: Failed to await fences\nLast lines:\n"
                + "22:05:34 Window closing\n```\n", log.text(1));
    }

    @Test
    public void ofARunOfAlikeLinesOnlyTheNewestStays() {
        LogExcerpt log = new LogExcerpt();
        log.add(AT + "[info] [core] [t1] STUTTER screen 51.2 ms");
        log.add(AT + "[info] [core] [t1] STUTTER screen 49.5 ms");
        log.add(AT + "[info] [core] [t1] Execution complete");
        log.add(AT + "[info] [core] [t1] STUTTER screen 47.0 ms");
        assertEquals("```\nLast lines:\n22:05:34 STUTTER screen 49.5 ms\n"
                + "22:05:34 Execution complete\n22:05:34 STUTTER screen 47.0 ms\n```\n",
                log.text(25));
    }

    @Test
    public void privateLinesNeverAppear() {
        LogExcerpt log = new LogExcerpt();
        log.add(AT + "[info] [core] [t1] Signed-in player: XUID B13EBABEBABEBABE, gamertag 'User'");
        log.add(AT + "[info] [core] [t1] [netlink] link reported down");
        log.add(AT + "[error] [core] [t1] send to 192.168.10.10:41000 failed");
        log.add(AT + "[info] [core] [t1] fe80:0:0:1::7 found");
        log.add(AT + "[info] [core] [t1] joined ::1");
        log.add(AT + "[info] [core] [t1] Host name example.org");
        log.add(AT + "[info] [core] [t1] PCOPTIONS set user_name = Somebody");
        assertEquals("", log.text(25));
    }

    @Test
    public void addressesAndPhoneIdentityLinesNeverAppear() {
        LogExcerpt log = new LogExcerpt();
        for (String text : new String[] {"got 10.1.2.3", "got 2001:db8::", "got fe80::ab%if0", "got 2001:db8::7: refused",
                "got 02-00-5E-10-00-01", "got 02:00:5e:10:00:01", "SSID 'Somewhere'", "Wi-Fi state changed",
                "wlan0 up", "ro.serialno=ABC123", "Serial number: ABC123", "android_id=0123abcd",
                "User name: Somebody", "nickname Somebody"}) {
            log.add(AT + "[error] [core] [t1] " + text);
        }
        assertEquals("", log.text(25));
    }

    @Test
    public void technicalLinesStay() {
        LogExcerpt log = new LogExcerpt();
        String[] lines = {"terminate: std::bad_alloc", "rex::ui::Window closed", "Add::Face failed",
                "the runtime serializes its input system"};
        for (String text : lines) {
            log.add(AT + "[info] [core] [t1] " + text);
        }
        for (String text : lines) {
            assertTrue(text, log.text(25).contains(text + "\n"));
        }
    }

    @Test
    public void personalPartsOfALineAreBlanked() {
        assertEquals("mail <email> now", Redaction.of("mail some.one+x@example.org now"));
        assertEquals("C:\\Users\\<user>\\game\\a.log", Redaction.of("C:\\Users\\Some Body\\game\\a.log"));
        assertEquals("open /home/<user>/a: denied", Redaction.of("open /home/somebody/a: denied"));
        assertEquals("open /storage/emulated/0/<path>: denied",
                Redaction.of("open /storage/emulated/0/Download/Somebody's files/a.iso: denied"));
        assertEquals("/storage/<card>/<path>", Redaction.of("/storage/1A2B-3C4D/Somebody/a.iso"));
        assertEquals("/storage/emulated/0/Android/data/app/files/gow2.toml",
                Redaction.of("/storage/emulated/0/Android/data/app/files/gow2.toml"));
        assertEquals("from content://<file>", Redaction.of("from content://docs/Somebody%2Fa.iso"));
        assertEquals("SDL OnControllerDeviceAdded: \"<name>\", VendorID(0x1)",
                Redaction.of("SDL OnControllerDeviceAdded: \"Somebody's pad\", VendorID(0x1)"));

        LogExcerpt log = new LogExcerpt();
        log.add(AT + "[error] [fs] [t1] " + "x".repeat(100) + " some.one@example.org");
        assertFalse(log.text(25).contains("some.one"));
    }

    @Test
    public void longLinesAndCodeFencesAreTamed() {
        LogExcerpt log = new LogExcerpt();
        log.add(AT + "[info] [gpu] [t1] ``` " + "x".repeat(500));
        String text = log.text(25);
        assertTrue(text.length() < 230);
        assertEquals(2, text.split("```", -1).length - 1);
    }

    @Test
    public void keepsOnlyTheEndOfALongLog() throws IOException {
        StringBuilder lines = new StringBuilder();
        for (int i = 0; i < 5000; i++) {
            lines.append(AT).append("[info] [gpu] [t1] ").append(i).append(" number ").append(i).append('\n');
        }
        File file = temporaryFolder.newFile("gow2_001.log");
        Files.write(file.toPath(), lines.toString().getBytes(StandardCharsets.UTF_8));
        LogExcerpt log = LogExcerpt.of(file);
        assertEquals(25, log.size());
        assertTrue(log.text(25).contains("number 4999\n"));
        assertFalse(log.text(25).contains("number 4974\n"));
        assertEquals("", LogExcerpt.of(null).text(25));
    }
}
