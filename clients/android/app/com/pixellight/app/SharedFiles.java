package com.pixellight.app;

import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import android.util.Log;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * Lets other programs read the files that the user shares with them. An address has a random number and never a path. It is kept on the
 * disk, because the other program may read later, and it ends after a week or when the file has changed.
 */
public class SharedFiles extends ContentProvider {
    private static final String AUTHORITY = "com.pixellight.app.shared";
    private static final int MOST = 500;
    private static final long LIFE = 7L * 24 * 60 * 60 * 1000;
    /** Some drives round the time of a file. */
    private static final long SECONDS_APART = 2;

    private static class Entry {
        final long added;
        final long size;
        final long changed;
        final String path;

        Entry(long added, long size, long changed, String path) {
            this.added = added;
            this.size = size;
            this.changed = changed;
            this.path = path;
        }

        /** Null when it is missing, damaged or too old. */
        static Entry read(SharedPreferences store, String key) {
            try {
                String[] parts = store.getString(key, "").split("\n", 4);
                Entry entry = new Entry(Long.parseLong(parts[0]), Long.parseLong(parts[1]), Long.parseLong(parts[2]), parts[3]);
                return entry.isOld() ? null : entry;
            } catch (RuntimeException e) {
                return null;
            }
        }

        @Override
        public String toString() {
            return added + "\n" + size + "\n" + changed + "\n" + path;
        }

        String name() {
            return path.substring(path.lastIndexOf('/') + 1);
        }

        boolean isOld() {
            return Math.abs(System.currentTimeMillis() - added) > LIFE;
        }
    }

    /** For a dialog in which the user chooses the program. */
    static Intent share(Context context, String[] paths) throws IOException {
        if (paths.length == 0 || paths.length > MOST)
            throw new IOException(paths.length + " files cannot be shared");
        SharedPreferences store = store(context);
        SharedPreferences.Editor editor = store.edit();
        for (String key : store.getAll().keySet())
            if (Entry.read(store, key) == null)
                editor.remove(key);
        ArrayList<Uri> addresses = new ArrayList<>();
        ArrayList<String> types = new ArrayList<>();
        for (String path : paths) {
            Entry entry = look(context, path);
            String key = UUID.randomUUID().toString();
            editor.putString(key, entry.toString());
            addresses.add(new Uri.Builder().scheme("content").authority(AUTHORITY).appendPath(key).appendPath(entry.name()).build());
            types.add(typeOf(entry.name()));
        }
        if (!editor.commit())
            throw new IOException("The list of shared files cannot be written");
        Intent intent = new Intent(addresses.size() == 1 ? Intent.ACTION_SEND : Intent.ACTION_SEND_MULTIPLE);
        if (addresses.size() == 1)
            intent.putExtra(Intent.EXTRA_STREAM, addresses.get(0));
        else
            intent.putParcelableArrayListExtra(Intent.EXTRA_STREAM, addresses);
        String type = types.stream().allMatch(types.get(0)::equals) ? types.get(0) : "image/*";
        ClipData clip = new ClipData(null, new String[] {type}, new ClipData.Item(addresses.get(0)));
        for (Uri address : addresses.subList(1, addresses.size()))
            clip.addItem(new ClipData.Item(address));
        intent.setType(type).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION).setClipData(clip);
        return Intent.createChooser(intent, null);
    }

    private static SharedPreferences store(Context context) {
        return context.getSharedPreferences("shared_files", Context.MODE_PRIVATE);
    }

    private static String typeOf(String name) {
        return name.endsWith(".tif") ? "image/tiff" : "image/jpeg";
    }

    private static ParcelFileDescriptor open(Context context, String path) throws IOException {
        if (PickedFolders.isPicked(path))
            return new PickedFolders(context).openDocument(path);
        String real = new File(path).getCanonicalPath();
        if (!real.startsWith("/storage/"))
            throw new FileNotFoundException("Only files of the shared storage can be shared");
        return ParcelFileDescriptor.open(new File(real), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    private static Entry look(Context context, String path) throws IOException {
        try (ParcelFileDescriptor file = open(context, path)) {
            return look(file, path);
        }
    }

    private static Entry look(ParcelFileDescriptor file, String path) throws IOException {
        try {
            StructStat info = Os.fstat(file.getFileDescriptor());
            if (!OsConstants.S_ISREG(info.st_mode))
                throw new FileNotFoundException("Only files can be shared");
            return new Entry(System.currentTimeMillis(), info.st_size, info.st_mtime, path);
        } catch (ErrnoException e) {
            throw new IOException(e);
        }
    }

    /** Null for every address that was not given out exactly like this. */
    private Entry find(Uri address) {
        List<String> parts = address.getPathSegments();
        Entry entry = parts.size() == 2 ? Entry.read(store(getContext()), parts.get(0)) : null;
        return entry == null || !entry.name().equals(parts.get(1)) ? null : entry;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri address, String mode) throws FileNotFoundException {
        Entry entry = find(address);
        if (entry == null || !mode.equals("r"))
            throw new FileNotFoundException("Not shared");
        try {
            ParcelFileDescriptor file = open(getContext(), entry.path);
            Entry now = look(file, entry.path);
            if (now.size == entry.size && Math.abs(now.changed - entry.changed) <= SECONDS_APART)
                return file;
            file.close();
        } catch (IOException | RuntimeException e) {
            Log.w("PixelLight", "A shared file cannot be opened", e);
        }
        throw new FileNotFoundException("The file is gone or has changed");
    }

    @Override
    public String getType(Uri address) {
        Entry entry = find(address);
        return entry == null ? null : typeOf(entry.name());
    }

    @Override
    public Cursor query(Uri address, String[] columns, String selection, String[] arguments, String order) {
        Entry entry = find(address);
        if (entry == null)
            return null;
        MatrixCursor result = new MatrixCursor(columns == null ? new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE} : columns, 1);
        MatrixCursor.RowBuilder row = result.newRow();
        for (String column : result.getColumnNames())
            row.add(OpenableColumns.DISPLAY_NAME.equals(column) ? entry.name() : OpenableColumns.SIZE.equals(column) ? entry.size : null);
        return result;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Uri insert(Uri address, ContentValues values) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int update(Uri address, ContentValues values, String selection, String[] arguments) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int delete(Uri address, String selection, String[] arguments) {
        throw new UnsupportedOperationException();
    }
}
