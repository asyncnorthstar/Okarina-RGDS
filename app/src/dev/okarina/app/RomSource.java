package dev.okarina.app;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.IOException;
import java.util.function.IntFunction;

// A document's display name is a label, never a path. Only a file from
// the shared folder can be offered for deletion after installation.
final class RomSource {
    final File file;
    final String name;
    final String identification;
    private final Uri document;
    private final IntFunction<String> versionOf;
    private final String version;

    static final class Changed extends IOException {}

    // Exactly one input is available. The file descriptor is borrowed
    // for the duration of read() and is -1 for a folder import.
    interface Reader {
        String read(String path, int fd);
    }

    RomSource(File file) {
        this.file = file;
        name = file.getName();
        document = null;
        identification = null;
        versionOf = null;
        version = null;
    }

    private RomSource(Uri uri, String name, String identification,
                      IntFunction<String> versionOf, String version) {
        file = null;
        document = uri;
        this.name = name;
        this.identification = identification;
        this.versionOf = versionOf;
        this.version = version;
    }

    static RomSource inspect(ContentResolver resolver, Uri uri, CancellationSignal cancel,
                             IntFunction<String> versionOf, IntFunction<String> identify) throws IOException {
        if (uri == null || !ContentResolver.SCHEME_CONTENT.equals(uri.getScheme()))
            throw new IOException("Missing document");
        String name = displayName(resolver, uri, cancel);
        if (GameImport.roms(new String[] {name}).isEmpty())
            return new RomSource(uri, name, "not_card", versionOf, "");
        return withDescriptor(resolver, uri, cancel, fd -> {
            String version = versionOf.apply(fd);
            if (version.isEmpty()) throw new IOException("Cannot identify the selected file");
            String id = identify.apply(fd);
            if (!version.equals(versionOf.apply(fd))) throw new Changed();
            return new RomSource(uri, name, id, versionOf, version);
        });
    }

    String read(ContentResolver resolver, CancellationSignal cancel, Reader action)
            throws IOException {
        if (file != null) return action.read(file.getPath(), -1);
        if (!name.equals(displayName(resolver, document, cancel))) throw new Changed();
        // A URI can point to a different file under the same name after
        // confirmation. Compare the open file, never a path from the provider.
        return withDescriptor(resolver, document, cancel, fd -> {
            if (version.isEmpty() || !version.equals(versionOf.apply(fd))) throw new Changed();
            String result = action.read(null, fd);
            if (!version.equals(versionOf.apply(fd))) throw new Changed();
            return result;
        });
    }

    private static String displayName(ContentResolver resolver, Uri uri, CancellationSignal cancel)
            throws IOException {
        try (Cursor cursor = resolver.query(uri, new String[] {OpenableColumns.DISPLAY_NAME},
                null, null, null, cancel)) {
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                String name = column < 0 ? null : cursor.getString(column);
                if (name != null && !name.isEmpty() && !name.contains("/") && name.indexOf('\0') < 0)
                    return name;
            }
        }
        throw new IOException("Missing document name");
    }

    private interface DescriptorReader<T> {
        T read(int fd) throws IOException;
    }

    // On RG DS, Android allowed reads on the selected descriptor but denied
    // reopening its /proc/self/fd path. Lend it to romcore for one call.
    private static <T> T withDescriptor(ContentResolver resolver, Uri uri, CancellationSignal cancel,
                                        DescriptorReader<T> action) throws IOException {
        try (ParcelFileDescriptor fd = resolver.openFileDescriptor(uri, "r", cancel)) {
            if (fd == null || fd.getStatSize() < 0) throw new IOException("Need a local file");
            cancel.throwIfCanceled();
            return action.read(fd.getFd());
        }
    }
}
