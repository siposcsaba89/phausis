package com.pixellight.measure;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Bundle;
import android.os.Debug;
import android.os.PowerManager;
import android.os.SystemClock;
import android.view.WindowManager;
import android.widget.TextView;
import com.pixellight.app.PickedFolders;
import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.PrintWriter;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Date;

public class MeasureActivity extends Activity {
    private TextView text;
    private File data;
    private volatile boolean finished = false;
    private FolderPage page;

    static {
        System.loadLibrary("measure");
    }

    private native void run(String folder, String commands);

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        final String commands = getIntent().getStringExtra("commands");
        if (commands == null) {
            page = new FolderPage(this);
            return;
        }
        text = new TextView(this);
        text.setTextSize(20);
        text.setPadding(60, 160, 60, 60);
        setContentView(text);
        data = getFilesDir();
        final int pause = getIntent().getIntExtra("sample", 0);
        if (pause > 0)
            new Thread(() -> sample(pause)).start();
        new Thread(() -> {
            try {
                writeExits();
                copyAssets("program");
                new PickedFolders(this).connect();
                run(data.getPath(), commands);
            } catch (IOException e) {
                show("failed: " + e);
            }
            finished = true;
        }).start();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (page != null)
            page.picked(request, result, data);
    }

    public void show(String line) {
        runOnUiThread(() -> text.setText("PixelLight measures. Please leave this open.\n\n" + line));
    }

    private void copyAssets(String path) throws IOException {
        String[] names = getAssets().list(path);
        if (names.length > 0) {
            new File(data, path).mkdirs();
            for (String name : names)
                copyAssets(path + "/" + name);
            return;
        }
        try (InputStream from = getAssets().open(path)) {
            Files.copy(from, new File(data, path).toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
    }

    /** How the system has ended this app before. */
    private void writeExits() throws IOException {
        try (PrintWriter file = new PrintWriter(new FileWriter(new File(data, "exits.txt")))) {
            for (ApplicationExitInfo exit : getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 20))
                file.println(new Date(exit.getTimestamp()) + " " + exit);
        }
    }

    /** Memory of this app and the state of the tablet, in MB and degrees. */
    private void sample(int pause) {
        try (PrintWriter file = new PrintWriter(new FileWriter(new File(data, "samples.csv"), true))) {
            file.println("ms,pss,graphics,native,swap,available,low,thermal,battery_percent,battery_degrees,battery_uA");
            while (!finished) {
                Debug.MemoryInfo memory = new Debug.MemoryInfo();
                Debug.getMemoryInfo(memory);
                ActivityManager.MemoryInfo system = new ActivityManager.MemoryInfo();
                getSystemService(ActivityManager.class).getMemoryInfo(system);
                Intent battery = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
                file.println(System.currentTimeMillis() + "," + megabytes(memory, "summary.total-pss") + ","
                    + megabytes(memory, "summary.graphics") + "," + megabytes(memory, "summary.native-heap") + ","
                    + megabytes(memory, "summary.total-swap") + "," + (system.availMem >> 20) + "," + system.lowMemory + ","
                    + getSystemService(PowerManager.class).getCurrentThermalStatus() + ","
                    + battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) + ","
                    + battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) / 10.0 + ","
                    + getSystemService(BatteryManager.class).getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW));
                file.flush();
                SystemClock.sleep(pause);
            }
        } catch (IOException e) {
            show("failed: " + e);
        }
    }

    private static long megabytes(Debug.MemoryInfo memory, String name) {
        return Long.parseLong(memory.getMemoryStat(name)) >> 10;
    }
}
