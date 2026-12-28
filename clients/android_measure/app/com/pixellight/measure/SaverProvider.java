package com.pixellight.measure;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Process;
import java.io.IOException;

/** Saves in a process of its own, which ends itself at the wanted step, as if Android had killed the app there. */
public class SaverProvider extends ContentProvider {
    @Override
    public Bundle call(String method, String name, Bundle values) {
        int last = values.getInt("last");
        TestFolder.Steps steps = step -> {
            if (step == last) {
                Process.killProcess(Process.myPid());
                while (true)
                    android.os.SystemClock.sleep(1000);
            }
        };
        try {
            TestFolder folder = TestFolder.open(getContext().getContentResolver(), Uri.parse(values.getString("tree")), values.getString("mark"), false);
            if (method.equals("overwrite"))
                folder.overwrite(name, values.getByteArray("content"), steps);
            else
                SavingTrial.save(folder, name, values.getByteArray("content"), steps);
        } catch (IOException e) {
            throw new IllegalStateException();
        }
        return Bundle.EMPTY;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor query(Uri uri, String[] columns, String where, String[] values, String order) {
        return null;
    }

    @Override
    public String getType(Uri uri) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String where, String[] values) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String where, String[] arguments) {
        return 0;
    }
}
