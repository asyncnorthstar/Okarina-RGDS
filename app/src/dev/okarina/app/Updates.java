package dev.okarina.app;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.util.Arrays;
import java.util.function.IntConsumer;
import javax.net.ssl.HttpsURLConnection;

final class Updates {
    private static final String REPO = "asyncnorthstar/Okarina-RGDS";

    private static HttpsURLConnection connect(String address, int timeout) throws IOException {
        URL url = new URL(address);
        for (int i = 0; i < 6; i++) {
            if (!"https".equals(url.getProtocol())) throw new IOException("Expected HTTPS");
            HttpsURLConnection connection = (HttpsURLConnection) url.openConnection();
            connection.setInstanceFollowRedirects(false);
            connection.setConnectTimeout(timeout);
            connection.setReadTimeout(timeout);
            connection.setRequestProperty("User-Agent", "Okarina-RGDS");
            try {
                int status = connection.getResponseCode();
                if (status == 200) return connection;
                String next = connection.getHeaderField("Location");
                if (status < 300 || status >= 400 || next == null) throw new IOException("HTTP " + status);
                url = new URL(url, next);
            } catch (IOException e) {
                connection.disconnect();
                throw e;
            }
            connection.disconnect();
        }
        throw new IOException("Too many redirects");
    }

    static Release check(String current) throws Exception {
        HttpsURLConnection api = connect("https://api.github.com/repos/" + REPO + "/releases?per_page=30", 6000);
        ByteArrayOutputStream data = new ByteArrayOutputStream();
        try (InputStream in = api.getInputStream()) {
            byte[] buf = new byte[16384];
            for (int n; (n = in.read(buf)) != -1;) {
                if (data.size() + n > 2 * 1024 * 1024) throw new IOException("Release list too large");
                data.write(buf, 0, n);
            }
        } finally {
            api.disconnect();
        }
        JSONArray releases = new JSONArray(data.toString("UTF-8"));
        Release best = null;
        for (int i = 0; i < releases.length(); i++) {
            JSONObject item = releases.getJSONObject(i);
            String tag = item.getString("tag_name");
            if (!Release.isUpdate(tag, best == null ? current : best.tag,
                    item.optBoolean("draft", true), item.optBoolean("prerelease", true))) continue;
            JSONArray assets = item.getJSONArray("assets");
            for (int j = 0; j < assets.length(); j++) {
                JSONObject asset = assets.getJSONObject(j);
                if (!"Okarina.apk".equals(asset.getString("name"))) continue;
                if (!"uploaded".equals(asset.getString("state")) || (best != null && best.tag.equals(tag)))
                    throw new IOException("Invalid APK asset");
                best = new Release(tag, asset.getString("digest"), Math.toIntExact(asset.getLong("size")),
                        item.optString("body"));
            }
        }
        return best;
    }

    @SuppressWarnings("deprecation")
    private static long code(PackageInfo info) {
        return Build.VERSION.SDK_INT >= 28 ? info.getLongVersionCode() : info.versionCode;
    }

    @SuppressWarnings("deprecation")
    static void download(Context context, Release release, IntConsumer progress) throws Exception {
        File dir = context.getCacheDir();
        File file = File.createTempFile("update-", ".apk", dir);
        try {
            HttpsURLConnection apk = connect("https://github.com/" + REPO + "/releases/download/"
                    + release.tag + "/Okarina.apk", 15000);
            try (InputStream in = apk.getInputStream(); FileOutputStream out = new FileOutputStream(file)) {
                release.copy(in, out, progress);
            } finally {
                apk.disconnect();
            }
            PackageManager pm = context.getPackageManager();
            PackageInfo own = pm.getPackageInfo(context.getPackageName(), PackageManager.GET_SIGNATURES);
            PackageInfo next = pm.getPackageArchiveInfo(file.getPath(), PackageManager.GET_SIGNATURES);
            if (next == null || !own.packageName.equals(next.packageName)
                    || !release.tag.equals("v" + next.versionName) || code(next) <= code(own))
                throw new IOException("Wrong APK identity or version");
            if (next.signatures == null || next.signatures.length == 0
                    || !Arrays.equals(own.signatures, next.signatures))
                throw new SecurityException("Different APK signing certificate");
            if (!file.renameTo(new File(dir, "Okarina.apk"))) throw new IOException("Cannot publish APK");
        } finally {
            file.delete();
        }
    }
}
