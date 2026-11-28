package com.rered.faction2;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;

/**
 * log.txt as a content URI, so the share sheet can hand it to another app.
 *
 * Android has refused file:// URIs to other apps since Android 7, and the log
 * lives in the app's own directory, which nothing else can read. This serves
 * that one file, read-only, through a URI permission grant (the chooser intent
 * carries FLAG_GRANT_READ_URI_PERMISSION): no androidx FileProvider, no extra
 * dependency, and nothing else is reachable.
 */
public class LogProvider extends ContentProvider {
    static final String AUTHORITY = "com.rered.faction2.logs";

    static Uri uri() {
        return new Uri.Builder().scheme("content").authority(AUTHORITY).appendPath("log").build();
    }

    @Override
    public boolean onCreate() { return true; }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException("read-only");
        Context c = getContext();
        if (c == null) throw new FileNotFoundException("no context");
        return ParcelFileDescriptor.open(GamePaths.log(c), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) { return "text/plain"; }

    /** The name and size some share targets ask for before reading the stream. */
    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        Context c = getContext();
        if (c == null) return null;
        File log = GamePaths.log(c);
        MatrixCursor row = new MatrixCursor(
                new String[] { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE }, 1);
        row.addRow(new Object[] { log.getName(), log.length() });
        return row;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) { return null; }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
