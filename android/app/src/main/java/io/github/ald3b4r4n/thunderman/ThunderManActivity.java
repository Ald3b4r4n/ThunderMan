// ThunderMan - Android activity: SDL's activity plus file access for the disc image
package io.github.ald3b4r4n.thunderman;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;

import org.libsdl.app.SDLActivity;

public class ThunderManActivity extends SDLActivity {

    // SDL is linked into the program itself (libmain.so).
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    // Called from C++ (src/frontend/android.cpp).

    public static String storageRoot() {
        return Environment.getExternalStorageDirectory().getAbsolutePath();
    }

    public static boolean hasFileAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        final Activity a = mSingleton;
        return a != null && a.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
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
