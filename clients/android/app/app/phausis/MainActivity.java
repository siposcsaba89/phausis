package app.phausis;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.drawable.ColorDrawable;
import android.media.MediaScannerConnection;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.util.Log;
import android.view.KeyEvent;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.SynchronousQueue;
import org.libsdl.app.SDLActivity;

/** The functions without a use here are called by system/android_calls.cpp. */
public class MainActivity extends SDLActivity {
    private static final int CHOOSE = 7001;

    private PickedFolders folders;
    private CameraFiles cameras;
    private volatile boolean isSource;
    private boolean hidesBars;
    private volatile CountDownLatch returned;
    private final SynchronousQueue<String[]> chosen = new SynchronousQueue<>();

    @Override
    protected String[] getLibraries() {
        return new String[] {"phausis"};
    }

    @Override
    protected String[] getArguments() {
        boolean isDebuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        String[] arguments = isDebuggable ? getIntent().getStringArrayExtra("arguments") : null;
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
            folders = new PickedFolders(this);
            folders.connect();
            cameras = new CameraFiles(this);
            cameras.connect();
            super.main();
        } catch (IOException | PackageManager.NameNotFoundException e) {
            Log.e("Phausis", "The files of the program cannot be copied", e);
        }
        finishAndRemoveTask();
        System.exit(0);
    }

    @Override
    public void onBackPressed() {
        onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        onNativeKeyUp(KeyEvent.KEYCODE_BACK);
    }

    public void goToBackground() {
        runOnUiThread(() -> moveTaskToBack(true));
    }

    @Override
    protected void onStart() {
        super.onStart();
        WorkService.appears(this);
    }

    @Override
    protected void onPause() {
        WorkService.isLeaving();
        super.onPause();
    }

    @Override
    protected void onStop() {
        WorkService.disappears();
        super.onStop();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        if (request == WorkService.ASK_FOR_NOTIFICATIONS)
            WorkService.showAgain(this);
        else
            super.onRequestPermissionsResult(request, permissions, results);
    }

    public void showWork(String job, String title, String text, String cancel, String channel, String percent) {
        WorkService.tell(this, Long.parseLong(job), title, text, cancel, channel, Integer.parseInt(percent));
    }

    public void endWork() {
        WorkService.end(this);
    }

    public boolean showManual(String[] language) {
        return ManualActivity.show(this, language[0]);
    }

    public boolean share(String[] files) {
        try {
            startActivity(SharedFiles.share(this, files));
            return true;
        } catch (IOException | RuntimeException e) {
            Log.w("Phausis", "The files cannot be shared", e);
            return false;
        }
    }

    public boolean announcePictures(String[] files) {
        String[] paths = Arrays.stream(files).filter(file -> !PickedFolders.isPicked(file)).toArray(String[]::new);
        if (paths.length > 0)
            MediaScannerConnection.scanFile(this, paths, null, null);
        return true;
    }

    @Override
    protected void onResume() {
        super.onResume();
        darkenBars();
        if (returned != null)
            returned.countDown();
    }

    public boolean hasPhotos() {
        return Environment.isExternalStorageManager() || !folders.roots().isEmpty();
    }

    /** The picked folder. Null when there is none, perhaps because the user has allowed all files instead. */
    public String askForPhotos(String title, String text, String pick, String all, String later) throws InterruptedException {
        ArrayBlockingQueue<Integer> answer = new ArrayBlockingQueue<>(1);
        DialogInterface.OnClickListener take = (dialog, button) -> answer.offer(button);
        runOnUiThread(() -> new AlertDialog.Builder(this).setTitle(title).setMessage(text).setCancelable(false)
            .setPositiveButton(pick, take).setNeutralButton(all, take).setNegativeButton(later, take).show());
        int button = answer.take();
        if (button == DialogInterface.BUTTON_POSITIVE)
            return chooseFolder("");
        if (button == DialogInterface.BUTTON_NEUTRAL) {
            CountDownLatch back = new CountDownLatch(1);
            returned = back;
            runOnUiThread(this::openFileAccess);
            back.await();
            returned = null;
        }
        return null;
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
        List<String> roots = folders.roots();
        if (Environment.isExternalStorageManager() || roots.isEmpty())
            for (StorageVolume volume : getSystemService(StorageManager.class).getStorageVolumes()) {
                if (volume.getDirectory() == null)
                    continue;
                drives.add(volume.getDirectory().getPath());
                drives.add(volume.getDescription(this));
            }
        for (String root : roots) {
            drives.add(root);
            drives.add(folders.label(root));
        }
        return drives.toArray(new String[0]);
    }

    public String chooseFolder(String start) throws InterruptedException {
        return choose(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), start);
    }

    /** Like chooseFolder(), but for a camera or another app the path of CameraFiles. */
    public String chooseSource(String start) throws InterruptedException {
        isSource = true;
        try {
            String answer = choose(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), start);
            return answer != null && answer.startsWith("content://") ? cameras.pathOf(Uri.parse(answer)) : answer;
        } finally {
            isSource = false;
        }
    }

    public String chooseFile(String start) throws InterruptedException {
        return choose(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), start);
    }

    /** Waits for the user. Null when nothing was chosen, empty when it has no path. */
    private String choose(Intent intent, String start) throws InterruptedException {
        String root = Environment.getExternalStorageDirectory().getPath() + "/";
        String id = PickedFolders.isPicked(start) ? PickedFolders.idOf(start) :
            start.startsWith(root) ? "primary:" + start.substring(root.length()) :
            isSource ? null : "primary:"; // otherwise it could open at the camera, where nothing can be saved
        if (id != null)
            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri(PickedFolders.PROVIDER, id));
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
        if (isSource && uri != null && !PickedFolders.PROVIDER.equals(uri.getAuthority()))
            answer(uri.toString());
        else if (uri == null || Environment.isExternalStorageManager())
            answer(uri == null ? null : pathOf(uri));
        else if (DocumentsContract.isTreeUri(uri))
            answer(keep(uri));
        else
            answer(folders.pathInside(uri) != null ? folders.pathInside(uri) : pathOf(uri));
    }

    private String keep(Uri tree) {
        try {
            String path = folders.keep(tree);
            return path == null ? "" : path;
        } catch (SecurityException e) {
            Log.w("Phausis", "The permission for a picked folder cannot be kept", e);
            return "";
        }
    }

    private static String pathOf(Uri uri) {
        String id = DocumentsContract.isTreeUri(uri) ? DocumentsContract.getTreeDocumentId(uri) : DocumentsContract.getDocumentId(uri);
        if (id.startsWith("raw:"))
            return id.substring(4);
        int colon = id.indexOf(':');
        if (!PickedFolders.PROVIDER.equals(uri.getAuthority()) || colon < 0)
            return "";
        String volume = id.substring(0, colon);
        File root = volume.equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", volume);
        return new File(root, id.substring(colon + 1)).getPath();
    }
}
