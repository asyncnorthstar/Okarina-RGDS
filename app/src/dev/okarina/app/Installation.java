package dev.okarina.app;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.attribute.BasicFileAttributes;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Enumeration;
import java.util.Objects;
import java.util.function.LongConsumer;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

// Explicit launcher checks run on a worker. Normal startup only reads the import stamp.
final class Installation {
    private Installation() {
    }

    // SHA-256 of code.elf and romfs.bin from romtool import on the owner's
    // three verified builds (2026-12-30). These also identify older imports
    // without a source label or a checksum for the contents of romfs.bin.
    private static final String[][] BUILDS = {
        {"USA", "7fa586b8400c4f919e2104156d5df19851cdd77ab6b162fb3ecdcc9841f3653d",
                "0e7da7cae4067c723b6c2b79177602bec2a55da77b9e609a8943aa043bc1d9e0"},
        {"EUR", "b84ca798be7235173f0d84ec96e8752b5dff844ef42b5460a65b7ca79126e195",
                "738a5eea37187f95d5da60026747145bdc1f6a6f4447ce245f3bc3d1687094c4"},
        {"JPN", "14ac2679f83418f2a328e23e8e0dcea26b92281d76ac6ba643fb4ae1edb22c8d",
                "5f12a20ac8e83aa7b70282415ef4606cc37b4ed3c73c743ba2b2b4e12936cfe9"},
    };

    static String game(File dir, LongConsumer done) {
        return game(dir, done, BUILDS);
    }

    static String game(File dir, LongConsumer done, String[][] builds) {
        // GameStore uses a private symbolic link for the active SD card slot.
        Path elf = dir.toPath().resolve("code.elf"), rom = dir.toPath().resolve("romfs.bin");
        try {
            BasicFileAttributes code = Files.readAttributes(elf, BasicFileAttributes.class,
                    LinkOption.NOFOLLOW_LINKS);
            BasicFileAttributes data = Files.readAttributes(rom, BasicFileAttributes.class);
            if (!code.isRegularFile() || !data.isRegularFile()) return null;
            String first = sha256(elf, code.size(), 0, done);
            String second = sha256(rom, data.size(), code.size(), done);
            if (Thread.currentThread().isInterrupted() || Files.isSymbolicLink(elf)
                    || !unchanged(elf, code) || !unchanged(rom, data)) return null;
            for (String[] build : builds)
                if (first.equals(build[1]) && second.equals(build[2])) return build[0];
        } catch (IOException | SecurityException ignored) {
            // Includes removal of the selected card during the read.
        }
        return null;
    }

    private static boolean unchanged(Path file, BasicFileAttributes before) throws IOException {
        BasicFileAttributes now = Files.readAttributes(file, BasicFileAttributes.class);
        return now.isRegularFile() && Objects.equals(before.fileKey(), now.fileKey())
                && before.size() == now.size() && before.lastModifiedTime().equals(now.lastModifiedTime());
    }

    private static String sha256(Path file, long size, long offset, LongConsumer done) throws IOException {
        MessageDigest sha;
        try {
            sha = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
        byte[] buffer = new byte[256 * 1024];
        try (InputStream in = Files.newInputStream(file)) {
            long count = 0;
            while (count < size) {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                int n = in.read(buffer, 0, (int) Math.min(buffer.length, size - count));
                if (n <= 0) throw new IOException("Short game file");
                sha.update(buffer, 0, n);
                count += n;
                if (done != null) done.accept(offset + count);
            }
            if (in.read() != -1) throw new IOException("Game file grew during verification");
        }
        StringBuilder result = new StringBuilder();
        for (byte b : sha.digest()) result.append(Integer.toHexString(256 + (b & 255)), 1, 3);
        return result.toString();
    }

    // Android verifies the signature at install time. Check for storage
    // damage in the APK and in the native files Android extracted from it.
    static boolean app(String apk, String libs) {
        byte[] buffer = new byte[128 * 1024];
        try (ZipFile zip = new ZipFile(apk)) {
            for (String name : new String[] {"AndroidManifest.xml", "classes.dex", "resources.arsc"}) {
                ZipEntry entry = zip.getEntry(name);
                if (entry == null || entry.getSize() <= 0) return false;
            }
            for (Enumeration<? extends ZipEntry> entries = zip.entries(); entries.hasMoreElements();) {
                ZipEntry entry = entries.nextElement();
                if (entry.isDirectory()) continue;
                try (InputStream in = zip.getInputStream(entry)) {
                    if (!matches(in, entry, buffer)) return false;
                }
            }
            for (String name : new String[] {"liboot3d.so", "libguest.so", "libguest64.so"}) {
                ZipEntry entry = zip.getEntry("lib/arm64-v8a/" + name);
                Path file = new File(libs, name).toPath();
                if (entry == null || entry.getSize() <= 0
                        || !Files.isRegularFile(file, LinkOption.NOFOLLOW_LINKS)) return false;
                try (InputStream in = Files.newInputStream(file)) {
                    if (!matches(in, entry, buffer)) return false;
                }
            }
            return !Thread.currentThread().isInterrupted();
        } catch (IOException | SecurityException ignored) {
            return false;
        }
    }

    private static boolean matches(InputStream in, ZipEntry entry, byte[] buffer) throws IOException {
        CRC32 crc = new CRC32();
        long size = 0;
        for (int n; (n = in.read(buffer)) != -1;) {
            size += n;
            if (Thread.currentThread().isInterrupted() || size > entry.getSize()) return false;
            crc.update(buffer, 0, n);
        }
        return size == entry.getSize() && crc.getValue() == entry.getCrc();
    }

    // Only the two snapshots and interrupted writes in play-cache.h.
    static boolean resetGraphics(File files) {
        Path dir = files.toPath();
        try {
            if (!Files.isDirectory(dir, LinkOption.NOFOLLOW_LINKS)) return false;
            for (String name : new String[] {"vulkan.bin", "vulkan.bin.tmp",
                                            "vulkan-driver.bin", "vulkan-driver.bin.tmp"}) {
                Path cache = dir.resolve(name);
                if (Thread.currentThread().isInterrupted()
                        || Files.isDirectory(cache, LinkOption.NOFOLLOW_LINKS)) return false;
                Files.deleteIfExists(cache);  // Unlinks a symbolic link itself, never its target.
            }
            return true;
        } catch (IOException | SecurityException ignored) {
            return false;
        }
    }
}
