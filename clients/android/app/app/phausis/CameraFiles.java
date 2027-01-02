package app.phausis;

import android.content.ContentProviderClient;
import android.content.ContentResolver;
import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.graphics.Point;
import android.net.Uri;
import android.os.Bundle;
import android.os.DeadObjectException;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.Settings;
import android.system.OsConstants;
import android.util.Base64;
import android.util.Log;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * The files of a camera on the cable, or of another app that offers folders, which the user has picked for the import. Only reads.
 * C++ calls it from any thread through clients/picked/src/camera_places.cpp and gets an error of errno. The permission ends with
 * the app, and Android gives a camera other ids when it is connected again.
 */
public class CameraFiles {
    private static final String TOP = "/camera/";
    private static final String TAG = "Phausis";
    private static final int SAFE = Base64.URL_SAFE | Base64.NO_PADDING | Base64.NO_WRAP;
    private static final Point THUMBNAIL = new Point(320, 320);
    private static final String[] COLUMNS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
        Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS};

    private final ContentResolver resolver;
    private ContentProviderClient client;
    private String authority;

    public CameraFiles(Context context) {
        resolver = context.getContentResolver();
    }

    public native void connect();

    /** For a camera on Wi-Fi, which remembers the devices its owner allowed. */
    public String deviceName() {
        return Settings.Secure.getString(resolver, Settings.Secure.ANDROID_ID);
    }

    /** The name for the user and the camera. */
    String pathOf(Uri tree) {
        String name = null;
        try (Cursor row = query(rootOf(tree), new String[] {Document.COLUMN_DISPLAY_NAME})) {
            if (row != null && row.moveToFirst())
                name = row.getString(0);
        } catch (RemoteException | FileNotFoundException | RuntimeException e) {
            Log.w(TAG, "The picked camera does not tell its name", e);
        }
        name = name == null ? "" : name.replace('/', '_').trim();
        return TOP + (name.isEmpty() || name.startsWith(".") ? "Camera" : name) + "/" +
            Base64.encodeToString(tree.toString().getBytes(StandardCharsets.UTF_8), SAFE);
    }

    private static Uri treeOf(String camera) {
        return Uri.parse(new String(Base64.decode(camera, SAFE), StandardCharsets.UTF_8));
    }

    private static Uri rootOf(Uri tree) {
        return DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
    }

    /**
     * One for the app that has the files, kept as long as they are used: without it Android could end that app in the middle of a
     * file, and with a stable one the end of that app would also end this one.
     */
    private synchronized ContentProviderClient clientOf(Uri uri) throws FileNotFoundException {
        if (client != null && uri.getAuthority().equals(authority))
            return client;
        forgetClient();
        client = resolver.acquireUnstableContentProviderClient(uri);
        authority = uri.getAuthority();
        if (client == null)
            throw new FileNotFoundException("No app has the files of " + authority);
        return client;
    }

    private synchronized void forgetClient() {
        if (client != null)
            client.close();
        client = null;
    }

    private Cursor query(Uri uri, String[] columns) throws RemoteException, FileNotFoundException {
        try {
            return clientOf(uri).query(uri, columns, null, null, null);
        } catch (DeadObjectException e) {
            forgetClient();
            throw e;
        }
    }

    /** Asks for the content, because Android still knows the camera itself after the cable was pulled out. A busy one is there. */
    public boolean isThere(String camera) {
        Uri tree = treeOf(camera);
        Uri content = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
        try (Cursor rows = query(content, new String[] {Document.COLUMN_DOCUMENT_ID})) {
            return rows != null;
        } catch (RemoteException | FileNotFoundException | RuntimeException e) {
            return false;
        }
    }

    /**
     * The ids, the names, and for each: 1 for a folder, the size, the time. Or null, null, an error and a number: while it still loads the
     * error is 0, and the number says how many are known already.
     */
    public Object[] list(String camera, String folder) {
        try {
            Uri tree = treeOf(camera);
            String id = folder.isEmpty() ? DocumentsContract.getTreeDocumentId(tree) : folder;
            try (Cursor rows = query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), COLUMNS)) {
                if (rows == null)
                    return failed(OsConstants.EIO, 0);
                Bundle extras = rows.getExtras();
                if (extras != null && extras.getBoolean(DocumentsContract.EXTRA_LOADING))
                    return failed(0, rows.getCount());
                if (extras != null && extras.getString(DocumentsContract.EXTRA_ERROR) != null)
                    return failed(OsConstants.EIO, 0);
                return read(rows);
            }
        } catch (SecurityException e) {
            return failed(OsConstants.EACCES, 0);
        } catch (RemoteException | FileNotFoundException | RuntimeException e) {
            Log.w(TAG, "The camera does not list a folder", e);
            return failed(OsConstants.EIO, 0);
        }
    }

    private static Object[] failed(int error, int known) {
        return new Object[] {null, null, new long[] {error, known}};
    }

    private static Object[] read(Cursor rows) {
        List<String> ids = new ArrayList<>();
        List<String> names = new ArrayList<>();
        long[] numbers = new long[rows.getCount() * 3];
        while (rows.moveToNext()) {
            if (rows.getString(0) == null || rows.getString(1) == null || (rows.getInt(5) & Document.FLAG_VIRTUAL_DOCUMENT) != 0)
                continue;
            int place = ids.size() * 3;
            ids.add(rows.getString(0));
            names.add(rows.getString(1));
            numbers[place] = Document.MIME_TYPE_DIR.equals(rows.getString(2)) ? 1 : 0;
            numbers[place + 1] = rows.getLong(3);
            numbers[place + 2] = rows.getLong(4);
        }
        return new Object[] {ids.toArray(new String[0]), names.toArray(new String[0]), Arrays.copyOf(numbers, ids.size() * 3)};
    }

    /** A file that the caller closes, or an error below zero. */
    public int open(String camera, String id, boolean isThumbnail) {
        try {
            Uri file = DocumentsContract.buildDocumentUriUsingTree(treeOf(camera), id);
            ParcelFileDescriptor opened = isThumbnail ? openThumbnail(file) : clientOf(file).openFile(file, "r");
            return opened == null ? -OsConstants.EIO : opened.detachFd();
        } catch (SecurityException e) {
            return -OsConstants.EACCES;
        } catch (RemoteException | FileNotFoundException | RuntimeException e) {
            if (e instanceof DeadObjectException)
                forgetClient();
            Log.w(TAG, "The camera does not give a file", e);
            return -OsConstants.EIO;
        }
    }

    /** Only one that is a file of its own, because the caller reads it from its start to its end. */
    private ParcelFileDescriptor openThumbnail(Uri file) throws RemoteException, FileNotFoundException {
        Bundle options = new Bundle();
        options.putParcelable(ContentResolver.EXTRA_SIZE, THUMBNAIL);
        AssetFileDescriptor thumbnail = clientOf(file).openTypedAssetFileDescriptor(file, "image/*", options);
        if (thumbnail == null)
            return null;
        if (thumbnail.getStartOffset() == 0 && thumbnail.getDeclaredLength() == AssetFileDescriptor.UNKNOWN_LENGTH)
            return thumbnail.getParcelFileDescriptor();
        try {
            thumbnail.close();
        } catch (IOException e) {
            Log.w(TAG, "A thumbnail cannot be closed", e);
        }
        return null;
    }
}
