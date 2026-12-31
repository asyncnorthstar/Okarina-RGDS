package dev.okarina.app;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

public final class ReleaseTest {
    private static final String DIGEST =
            "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static void copy(Release release, String value, boolean valid) {
        List<Integer> progress = new ArrayList<>();
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try {
            release.copy(new ByteArrayInputStream(value.getBytes(StandardCharsets.UTF_8)), out, progress::add);
            check(valid && progress.equals(List.of(100)) && out.toString().equals(value));
        } catch (IOException e) {
            check(!valid);
        }
    }

    public static void main(String[] args) throws Exception {
        check(Release.isUpdate("v0.0.10", "v0.0.9", false, false));
        check(Release.isUpdate("v0.1.0", "v0.0.10", false, false));
        check(Release.isUpdate("v1.0.0", "v0.99.99", false, false));
        check(!Release.isUpdate("v1.0.0", "v0.0.7", true, false));
        check(!Release.isUpdate("v1.0.0", "v0.0.7", false, true));
        for (String tag : List.of("v0.0.9", "v0.0.8", "v0.0.10/other", "v0.1", "v1.0.0-beta.1", "nightly"))
            check(!Release.isUpdate(tag, "v0.0.9", false, false));
        Release release = new Release("v0.0.10", DIGEST, 3, "## Downloads\nfile\n## Notes\n - Fixed\n## Other\n...");
        check(release.notes.equals("- Fixed"));
        copy(release, "abc", true);
        copy(release, "ab", false);
        copy(release, "abd", false);
        copy(release, "abcd", false);
        for (String digest : List.of("", "sha1:abc", DIGEST + "0")) {
            try {
                new Release("v0.0.10", digest, 3, "");
                throw new AssertionError();
            } catch (IOException expected) {
                // Refuse the asset before downloading it.
            }
        }
        System.out.println("PASS Android release selection and integrity");
    }
}
