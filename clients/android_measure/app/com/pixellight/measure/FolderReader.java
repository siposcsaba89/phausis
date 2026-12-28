package com.pixellight.measure;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Reads a picked folder and changes nothing. */
class FolderReader {
    static final String STORAGE = "com.android.externalstorage.documents";
    private static final String RAW = ".*\\.(cr2|cr3|nef|arw|orf|ori|pef|raf|rw2|rwl|dng)";

    static class Entry {
        String id;
        String name;
        boolean folder;
        long size;
        long changed;

        boolean isRaw() {
            return !folder && name.toLowerCase(Locale.ROOT).matches(RAW);
        }
    }

    static List<Entry> list(ContentResolver resolver, Uri tree, String folder) throws IOException {
        String[] columns = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE,
            Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS};
        List<Entry> entries = new ArrayList<>();
        try (Cursor rows = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder), columns, null, null, null)) {
            if (rows == null)
                throw new IOException();
            while (rows.moveToNext()) {
                Entry entry = new Entry();
                entry.id = rows.getString(0);
                entry.name = rows.getString(1);
                entry.folder = Document.MIME_TYPE_DIR.equals(rows.getString(2));
                entry.size = rows.getLong(3);
                entry.changed = rows.getLong(4);
                rows.getInt(5);
                entries.add(entry);
            }
        }
        return entries;
    }

    /** The path that needs the permission for all files. */
    static File path(String document) {
        int colon = document.indexOf(':');
        String volume = document.substring(0, colon);
        File root = volume.equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", volume);
        return new File(root, document.substring(colon + 1));
    }

    static String kind(Context context, Uri tree) {
        if (!STORAGE.equals(tree.getAuthority()))
            return "más szolgáltató";
        String document = DocumentsContract.getTreeDocumentId(tree);
        String volume = document.substring(0, document.indexOf(':'));
        if (volume.equals("primary"))
            return TestFolder.allowedIn(tree) ? "belső tárhely" : "belső tárhely, kamera (DCIM)";
        String place = "kártya";
        for (UsbDevice device : context.getSystemService(UsbManager.class).getDeviceList().values())
            for (int i = 0; i < device.getInterfaceCount(); ++i)
                if (device.getInterface(i).getInterfaceClass() == UsbConstants.USB_CLASS_MASS_STORAGE)
                    place = "USB-meghajtó vagy kártyaolvasó";
        return place + ", fájlrendszer: " + fileSystem(volume);
    }

    private static String fileSystem(String volume) {
        try {
            for (String line : Files.readAllLines(new File("/proc/self/mounts").toPath())) {
                String[] words = line.split(" ");
                if (words[1].endsWith("/" + volume) && !words[2].equals("fuse") && !words[2].equals("sdcardfs"))
                    return words[2];
            }
        } catch (IOException e) {
            return "nem látható";
        }
        return "nem látható";
    }

    /** Nanoseconds to open, to read the first MB and to read all, then the bytes. A path, or the number of an open file. */
    static native long[] read(String path, int file);

    /** The names in an open folder in UTF-8, null when they cannot be read. */
    static native byte[][] names(int folder);
}
