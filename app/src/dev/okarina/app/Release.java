package dev.okarina.app;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.function.IntConsumer;

final class Release {
    private static final String TAG = "v[0-9]{1,9}\\.[0-9]{1,9}\\.[0-9]{1,9}";
    final String tag, digest, notes;
    final int size;

    Release(String tag, String digest, int size, String body) throws IOException {
        if (!tag.matches(TAG)
                || !digest.matches("sha256:[0-9a-f]{64}") || size <= 0 || size > 128 * 1024 * 1024)
            throw new IOException("Invalid release metadata");
        this.tag = tag;
        this.digest = digest.substring(7);
        this.size = size;
        int start = body.indexOf("## Notes");
        String text = start < 0 ? "" : body.substring(start + 8).split("\n## ", 2)[0]
                .replaceAll("\\s+", " ").trim();
        notes = text.length() <= 160 ? text : text.substring(0, 157) + "...";
    }

    static boolean isUpdate(String tag, String installed, boolean draft, boolean prerelease) {
        if (draft || prerelease) return false;
        if (!tag.matches(TAG) || !installed.matches(TAG)) return false;
        String[] a = tag.substring(1).split("\\."), b = installed.substring(1).split("\\.");
        for (int i = 0; i < 3; i++) {
            int diff = Integer.parseInt(a[i]) - Integer.parseInt(b[i]);
            if (diff != 0) return diff > 0;
        }
        return false;
    }

    void copy(InputStream in, OutputStream out, IntConsumer progress) throws IOException {
        MessageDigest sha;
        try {
            sha = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
        byte[] buffer = new byte[32768];
        int count = 0, last = -1;
        for (int n; (n = in.read(buffer)) != -1;) {
            count += n;
            if (count > size) throw new IOException("APK larger than advertised");
            sha.update(buffer, 0, n);
            out.write(buffer, 0, n);
            int percent = (int)(100L * count / size);
            if (last != percent) progress.accept(last = percent);
        }
        StringBuilder result = new StringBuilder();
        for (byte b : sha.digest()) result.append(Integer.toHexString(256 + (b & 255)), 1, 3);
        if (count != size || !digest.contentEquals(result)) throw new IOException("APK size or SHA-256 mismatch");
    }
}
