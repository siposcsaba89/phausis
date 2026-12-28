package com.pixellight.app;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.util.Log;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.SynchronousQueue;
import org.libsdl.app.SDLActivity;

/** The functions without a use here are called by system/android_calls.cpp. */
public class MainActivity extends SDLActivity {
    private static final int CHOOSE = 7001;
    private static final String DOCUMENTS = "com.android.externalstorage.documents";

    private boolean hidesBars;
    private volatile CountDownLatch returned;
    private final SynchronousQueue<String[]> chosen = new SynchronousQueue<>();

    @Override
    protected String[] getLibraries() {
        return new String[] {"pixellight"};
    }

    @Override
    protected String[] getArguments() {
        String[] arguments = getIntent().getStringArrayExtra("arguments");
        return arguments == null ? new String[0] : arguments;
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        darkenBars();
        if (mLayout == null)
            return;
        mLayout.setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
    }

    /** Repeated whenever the window comes back, because the maker of the device may have changed them meanwhile. */
    private void darkenBars() {
        Window window = getWindow();
        int ground = getColor(R.color.ground);
        window.setBackgroundDrawable(new ColorDrawable(ground));
        window.setNavigationBarColor(ground);
        window.setStatusBarColor(ground);
        if (mLayout != null)
            mLayout.setBackgroundColor(ground);
        window.setNavigationBarContrastEnforced(false);
        window.setStatusBarContrastEnforced(false);
        WindowInsetsController bars = window.getInsetsController();
        if (bars == null)
            return;
        bars.setSystemBarsAppearance(0,
            WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS | WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
        bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        if (hidesBars)
            bars.hide(WindowInsets.Type.systemBars());
        else
            bars.show(WindowInsets.Type.systemBars());
    }

    public void hideBars() {
        setBars(true);
    }

    public void showBars() {
        setBars(false);
    }

    private void setBars(boolean areHidden) {
        runOnUiThread(() -> {
            hidesBars = areHidden;
            darkenBars();
        });
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus)
            darkenBars();
    }

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        darkenBars();
    }

    @Override
    protected void main() {
        try {
            new ProgramFiles(this).prepare();
            super.main();
        } catch (IOException | PackageManager.NameNotFoundException e) {
            Log.e("PixelLight", "The files of the program cannot be copied", e);
        }
        finishAndRemoveTask();
        System.exit(0);
    }

    @Override
    public void onBackPressed() {
        moveTaskToBack(true);
    }

    @Override
    protected void onResume() {
        super.onResume();
        darkenBars();
        if (returned != null)
            returned.countDown();
    }

    public boolean hasFileAccess() {
        return Environment.isExternalStorageManager();
    }

    public void askForFileAccess(String title, String text, String open, String later) throws InterruptedException {
        CountDownLatch answered = new CountDownLatch(1);
        runOnUiThread(() -> new AlertDialog.Builder(this).setTitle(title).setMessage(text).setCancelable(false)
            .setPositiveButton(open, (dialog, button) -> {
                returned = answered;
                openFileAccess();
            })
            .setNegativeButton(later, (dialog, button) -> answered.countDown())
            .show());
        answered.await();
        returned = null;
    }

    private void openFileAccess() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.fromParts("package", getPackageName(), null)));
        } catch (ActivityNotFoundException e) {
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }

    /** Path and name of each. */
    public String[] drives() {
        ArrayList<String> drives = new ArrayList<>();
        for (StorageVolume volume : getSystemService(StorageManager.class).getStorageVolumes()) {
            if (volume.getDirectory() == null)
                continue;
            drives.add(volume.getDirectory().getPath());
            drives.add(volume.getDescription(this));
        }
        return drives.toArray(new String[0]);
    }

    public String chooseFolder(String start) throws InterruptedException {
        return choose(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), start);
    }

    public String chooseFile(String start) throws InterruptedException {
        return choose(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), start);
    }

    /** Waits for the user. Null when nothing was chosen, empty when it has no path. */
    private String choose(Intent intent, String start) throws InterruptedException {
        String root = Environment.getExternalStorageDirectory().getPath() + "/";
        if (start.startsWith(root))
            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                DocumentsContract.buildDocumentUri(DOCUMENTS, "primary:" + start.substring(root.length())));
        runOnUiThread(() -> {
            try {
                startActivityForResult(intent, CHOOSE);
            } catch (ActivityNotFoundException e) {
                answer("");
            }
        });
        return chosen.take()[0];
    }

    private void answer(String path) {
        new Thread(() -> {
            try {
                chosen.put(new String[] {path});
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }).start();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != CHOOSE) {
            super.onActivityResult(request, result, data);
            return;
        }
        Uri uri = result == RESULT_OK && data != null ? data.getData() : null;
        answer(uri == null ? null : pathOf(uri));
    }

    private static String pathOf(Uri uri) {
        String id = DocumentsContract.isTreeUri(uri) ? DocumentsContract.getTreeDocumentId(uri) : DocumentsContract.getDocumentId(uri);
        if (id.startsWith("raw:"))
            return id.substring(4);
        int colon = id.indexOf(':');
        if (!DOCUMENTS.equals(uri.getAuthority()) || colon < 0)
            return "";
        String volume = id.substring(0, colon);
        File root = volume.equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", volume);
        return new File(root, id.substring(colon + 1)).getPath();
    }
}
