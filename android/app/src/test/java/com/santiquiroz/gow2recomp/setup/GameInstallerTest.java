// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp.setup;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import java.io.File;
import java.io.IOException;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

public class GameInstallerTest {
    @Rule
    public TemporaryFolder temporaryFolder = new TemporaryFolder();

    @Test
    public void replaceGameFolderReplacesExistingCopy() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File stagingDir = new File(root, "game.incoming");
        File previousDir = new File(root, "game.previous");
        assertTrue(gameDir.mkdirs());
        assertTrue(new File(gameDir, "old.xex").createNewFile());
        assertTrue(stagingDir.mkdirs());
        assertTrue(new File(stagingDir, "new.xex").createNewFile());

        GameInstaller.replaceGameFolder(gameDir, stagingDir);

        assertTrue(new File(gameDir, "new.xex").isFile());
        assertFalse(new File(gameDir, "old.xex").exists());
        assertFalse(stagingDir.exists());
        assertFalse(previousDir.exists());
    }

    @Test
    public void replaceGameFolderWorksWithoutExistingCopy() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File stagingDir = new File(root, "game.incoming");
        File previousDir = new File(root, "game.previous");
        assertTrue(stagingDir.mkdirs());
        assertTrue(new File(stagingDir, "default.xex").createNewFile());

        GameInstaller.replaceGameFolder(gameDir, stagingDir);

        assertTrue(new File(gameDir, "default.xex").isFile());
        assertFalse(stagingDir.exists());
        assertFalse(previousDir.exists());
    }

    @Test
    public void replaceGameFolderKeepsOldCopyWhenFinalRenameFails() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File missingStaging = new File(root, "game.incoming");
        File previousDir = new File(root, "game.previous");
        assertTrue(gameDir.mkdirs());
        assertTrue(new File(gameDir, "old.xex").createNewFile());

        try {
            GameInstaller.replaceGameFolder(gameDir, missingStaging);
            fail("expected IOException when staging folder is missing");
        } catch (IOException expected) {
            // Expected because stagingDir does not exist.
        }

        assertTrue(new File(gameDir, "old.xex").isFile());
        assertFalse(previousDir.exists());
    }

    @Test
    public void replaceGameFolderReplacesWhenOlderPreviousExists() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File stagingDir = new File(root, "game.incoming");
        File previousDir = new File(root, "game.previous");
        assertTrue(gameDir.mkdirs());
        assertTrue(new File(gameDir, "current.xex").createNewFile());
        assertTrue(previousDir.mkdirs());
        assertTrue(new File(previousDir, "stale.xex").createNewFile());
        assertTrue(stagingDir.mkdirs());
        assertTrue(new File(stagingDir, "new.xex").createNewFile());

        GameInstaller.replaceGameFolder(gameDir, stagingDir);

        assertTrue(new File(gameDir, "new.xex").isFile());
        assertFalse(new File(gameDir, "current.xex").exists());
        assertFalse(stagingDir.exists());
        assertFalse(previousDir.exists());
    }

    @Test
    public void replaceGameFolderKeepsPreviousWhenNoGameDirAndFinalRenameFails()
            throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File missingStaging = new File(root, "game.incoming");
        File previousDir = new File(root, "game.previous");
        assertTrue(previousDir.mkdirs());
        assertTrue(new File(previousDir, "only_copy.xex").createNewFile());

        try {
            GameInstaller.replaceGameFolder(gameDir, missingStaging);
            fail("expected IOException when staging folder is missing");
        } catch (IOException expected) {
            // Expected because stagingDir does not exist.
        }

        assertFalse(gameDir.exists());
        assertTrue(new File(previousDir, "only_copy.xex").isFile());
    }

    @Test
    public void recoverPreviousRestoresWhenKilledBetweenRenames() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File previousDir = new File(root, "game.previous");
        assertTrue(previousDir.mkdirs());
        assertTrue(new File(previousDir, "default.xex").createNewFile());

        GameInstaller.recoverPrevious(gameDir);

        assertTrue(new File(gameDir, "default.xex").isFile());
        assertFalse(previousDir.exists());
    }

    @Test
    public void recoverPreviousDeletesOldCopyWhenKilledBeforeCleanup() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        File previousDir = new File(root, "game.previous");
        assertTrue(gameDir.mkdirs());
        assertTrue(new File(gameDir, "new.xex").createNewFile());
        assertTrue(previousDir.mkdirs());
        assertTrue(new File(previousDir, "old.xex").createNewFile());

        GameInstaller.recoverPrevious(gameDir);

        assertTrue(new File(gameDir, "new.xex").isFile());
        assertFalse(previousDir.exists());
    }

    @Test
    public void recoverPreviousDoesNothingWhenNoPreviousExists() throws IOException {
        File root = temporaryFolder.newFolder("data");
        File gameDir = new File(root, "game");
        assertTrue(gameDir.mkdirs());
        assertTrue(new File(gameDir, "default.xex").createNewFile());

        GameInstaller.recoverPrevious(gameDir);

        assertTrue(new File(gameDir, "default.xex").isFile());
    }
}
