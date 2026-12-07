// ThunderMan - Android activity: SDL's activity plus file access for the disc image
package io.github.ald3b4r4n.thunderman;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.provider.Settings;

import org.libsdl.app.SDLActivity;

public class ThunderManActivity extends SDLActivity {

    // SDL is linked into the program itself (libmain.so).
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected void onResume() {
        super.onResume();
        Updater.resumed(this);
    }

    // Called from C++ (src/frontend/android.cpp).

    // In-app updates (Updater.java): check GitHub, then download and install.
    public static void updateCheck(boolean manual) {
        final Activity a = mSingleton;
        if (a != null) Updater.check(a, manual);
    }

    public static String updateStatus() {
        return Updater.status();
    }

    public static void updateInstall() {
        final Activity a = mSingleton;
        if (a != null) Updater.install(a);
    }

    public static String storageRoot() {
        return Environment.getExternalStorageDirectory().getAbsolutePath();
    }

    public static boolean hasFileAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        final Activity a = mSingleton;
        return a != null && a.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private static Vibrator sVibrator;

    // A short click for the touch controls (called on the SDL thread).
    public static void hapticTick() {
        try {
            Vibrator v = sVibrator;
            if (v == null) {
                final Activity a = mSingleton;
                if (a == null) return;
                if (Build.VERSION.SDK_INT >= 31) {
                    VibratorManager vm = (VibratorManager) a.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
                    if (vm != null) v = vm.getDefaultVibrator();
                } else {
                    v = (Vibrator) a.getSystemService(Context.VIBRATOR_SERVICE);
                }
                if (v == null || !v.hasVibrator()) return;
                sVibrator = v;
            }
            if (Build.VERSION.SDK_INT >= 29) v.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_CLICK));
            else v.vibrate(VibrationEffect.createOneShot(15, VibrationEffect.DEFAULT_AMPLITUDE));
        } catch (Exception e) {
            // no vibrator, or not allowed: stay quiet
        }
    }

    public static void requestFileAccess() {
        final Activity a = mSingleton;
        if (a == null) return;
        a.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= 30) {
                try {
                    a.startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                               Uri.parse("package:" + a.getPackageName())));
                } catch (Exception e) {
                    a.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                }
            } else {
                a.requestPermissions(new String[] { Manifest.permission.READ_EXTERNAL_STORAGE,
                                                    Manifest.permission.WRITE_EXTERNAL_STORAGE }, 0x7417);
            }
        });
    }
}
