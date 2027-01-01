// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, Santiago Quiroz Upegui and the gow2-recomp contributors
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import android.os.Build;
import android.util.Log;

import com.santiquiroz.gow2recomp.setup.GpuDriverInstaller;

/** Warns before the game starts with a phone driver that is known to crash it. */
final class DriverNotice {
    private static final String TAG = "gow2";
    private static final String PREFERENCES = "driver_notice";
    private static final String KEY_ACCEPTED = "accepted";

    private DriverNotice() {
    }

    static boolean isNeeded(Context context) {
        String socModel = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ? Build.SOC_MODEL : "";
        if (!PhoneDriver.mayHaveAdreno650(socModel, Build.HARDWARE)
                || preferences(context).getBoolean(KEY_ACCEPTED, false)
                || GpuDriverInstaller.installed(context.getFilesDir()) != null) {
            return false;
        }
        String[] driver = phoneDriver();
        return driver != null && PhoneDriver.crashesTheGame(driver[0], driver[1]);
    }

    static void show(Activity activity, Runnable chooseDriver, Runnable howToGetIt, Runnable playAnyway) {
        new AlertDialog.Builder(activity)
                .setTitle(R.string.driver_notice_title)
                .setMessage(R.string.driver_notice_text)
                .setPositiveButton(R.string.driver_notice_choose, (dialog, which) -> chooseDriver.run())
                .setNeutralButton(R.string.driver_notice_get, (dialog, which) -> {
                    howToGetIt.run();
                    show(activity, chooseDriver, howToGetIt, playAnyway);
                })
                .setNegativeButton(R.string.edition_notice_continue, (dialog, which) -> {
                    preferences(activity).edit().putBoolean(KEY_ACCEPTED, true).apply();
                    playAnyway.run();
                })
                .setCancelable(false)
                .show();
    }

    /** GL_RENDERER and GL_VERSION of the phone's own driver, read without a window; null when that fails. */
    private static String[] phoneDriver() {
        EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        int[] version = new int[2];
        if (display == EGL14.EGL_NO_DISPLAY || !EGL14.eglInitialize(display, version, 0, version, 1)) {
            return null;
        }
        EGLContext context = EGL14.EGL_NO_CONTEXT;
        EGLSurface surface = EGL14.EGL_NO_SURFACE;
        try {
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            int[] wanted = {EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                    EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE};
            if (!EGL14.eglChooseConfig(display, wanted, 0, configs, 0, 1, count, 0) || count[0] == 0) {
                return null;
            }
            context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT,
                    new int[] {EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE}, 0);
            surface = EGL14.eglCreatePbufferSurface(display, configs[0],
                    new int[] {EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE}, 0);
            if (context == EGL14.EGL_NO_CONTEXT || surface == EGL14.EGL_NO_SURFACE
                    || !EGL14.eglMakeCurrent(display, surface, surface, context)) {
                return null;
            }
            String[] names = {GLES20.glGetString(GLES20.GL_RENDERER), GLES20.glGetString(GLES20.GL_VERSION)};
            Log.i(TAG, "phone driver: " + names[0] + ", " + names[1]);
            return names;
        } finally {
            // The display stays initialised: the app's own windows use the same one.
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
            if (surface != EGL14.EGL_NO_SURFACE) {
                EGL14.eglDestroySurface(display, surface);
            }
            if (context != EGL14.EGL_NO_CONTEXT) {
                EGL14.eglDestroyContext(display, context);
            }
        }
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
