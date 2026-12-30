package dev.okarina.app;

import java.io.IOException;
import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.attribute.FileTime;
import java.security.MessageDigest;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

public final class InstallationTest {
    private static void check(boolean ok, String why) {
        if (!ok) throw new AssertionError(why);
    }

    private static String hash(byte[] bytes) throws Exception {
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(bytes);
        return String.format("%064x", new BigInteger(1, digest));
    }

    private static void game(Path root) throws Exception {
        Path dir = Files.createDirectory(root.resolve("game"));
        byte[] code = {1, 2, 3}, data = new byte[600003];
        String[][] builds = {{"A", hash(code), hash(data)}, {"B", hash(data), hash(code)}};
        Path elf = Files.write(dir.resolve("code.elf"), code);
        Path rom = dir.resolve("romfs.bin");
        check(Installation.game(dir.toFile(), null, builds) == null, "missing RomFS");
        Files.write(rom, data);
        long[] bytes = {0};
        String region = Installation.game(dir.toFile(), n -> {
            check(n > bytes[0], "progress must increase across both files");
            bytes[0] = n;
        }, builds);
        check("A".equals(region) && bytes[0] == code.length + data.length, "legacy import without metadata");
        check(Installation.game(dir.toFile(), null) == null, "synthetic files are not a supported game");
        Files.write(elf, new byte[code.length]);
        check(Installation.game(dir.toFile(), null, builds) == null, "same-size edit in executable");
        Files.write(elf, code);

        FileTime time = Files.getLastModifiedTime(rom);
        data[data.length - 1]++;
        Files.setLastModifiedTime(Files.write(rom, data), time);
        check(Installation.game(dir.toFile(), null, builds) == null, "same-size edit in last block");
        Files.write(rom, code);
        check(Installation.game(dir.toFile(), null, builds) == null, "mixed regions");
        data[data.length - 1]--;
        Files.write(elf, data);
        Path card = Files.move(rom, root.resolve("sd-data"));
        Files.createSymbolicLink(rom, card);
        check("B".equals(Installation.game(dir.toFile(), null, builds)), "SD card link");
        try {
            check(Installation.game(dir.toFile(), n -> Thread.currentThread().interrupt(), builds) == null,
                    "interruption during a read");
            check(Thread.currentThread().isInterrupted(), "the worker still sees cancellation");
        } finally {
            Thread.interrupted();
        }
        check(Installation.game(dir.toFile(), n -> {
            if (n <= data.length) return;
            try {
                Files.setLastModifiedTime(elf, FileTime.fromMillis(0));
            } catch (IOException e) {
                throw new AssertionError(e);
            }
        }, builds) == null, "the executable changed during the RomFS read");
        Files.delete(card);
        check(Installation.game(dir.toFile(), null, builds) == null, "unmounted SD card");
    }

    private static void app(Path root) throws IOException {
        Path libs = Files.createDirectory(root.resolve("lib")), apk = root.resolve("app.apk");
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(apk))) {
            for (String name : new String[] {"AndroidManifest.xml", "classes.dex", "resources.arsc",
                                            "liboot3d.so", "libguest.so", "libguest64.so"}) {
                boolean lib = name.endsWith(".so");
                ZipEntry entry = new ZipEntry(lib ? "lib/arm64-v8a/" + name : name);
                byte[] bytes = ("fixture " + name).getBytes(StandardCharsets.UTF_8);
                if (lib) Files.write(libs.resolve(name), bytes);
                if (name.equals("classes.dex")) {
                    CRC32 crc = new CRC32();
                    crc.update(bytes);
                    entry.setCrc(crc.getValue());
                    entry.setMethod(ZipEntry.STORED);
                    entry.setSize(bytes.length);
                }
                zip.putNextEntry(entry);
                zip.write(bytes);
                zip.closeEntry();
            }
        }
        check(Installation.app(apk.toString(), libs.toString()), "intact app");
        Path guest = libs.resolve("libguest64.so");
        byte[] original = Files.readAllBytes(guest);
        Files.write(guest, new byte[original.length]);
        check(!Installation.app(apk.toString(), libs.toString()), "damaged extracted library");
        Files.delete(guest);
        check(!Installation.app(apk.toString(), libs.toString()), "missing guest");
        Files.write(guest, original);
        byte[] archive = Files.readAllBytes(apk);
        archive[new String(archive, StandardCharsets.ISO_8859_1).indexOf("fixture classes.dex")]++;
        Files.write(apk, archive);
        check(!Installation.app(apk.toString(), libs.toString()), "damaged APK contents");
        Files.write(apk, new byte[0]);
        check(!Installation.app(apk.toString(), libs.toString()), "unreadable APK directory");
    }

    private static void graphics(Path root) throws IOException {
        Path files = Files.createDirectory(root.resolve("files"));
        String[] keep = {"game/code.elf", "game/romfs.bin", "saves/savedata/save", "states/quick/state",
                "settings.txt", "vulkan.bin.backup", "card-id/vulkan.bin"};
        for (String name : keep) {
            Path file = files.resolve(name);
            Files.createDirectories(file.getParent());
            Files.writeString(file, name);
        }
        String[] caches = {"vulkan.bin", "vulkan.bin.tmp", "vulkan-driver.bin", "vulkan-driver.bin.tmp"};
        for (String name : caches) Files.writeString(files.resolve(name), "cache");
        Path alias = Files.createSymbolicLink(root.resolve("alias"), files);
        check(!Installation.resetGraphics(alias.toFile()) && Files.exists(files.resolve(caches[0])),
                "do not follow a linked cache directory");
        Path tmp = files.resolve("vulkan-driver.bin.tmp");
        Files.delete(tmp);
        Files.createSymbolicLink(tmp, files.resolve("saves/savedata/save"));
        check(Installation.resetGraphics(files.toFile()) && Installation.resetGraphics(files.toFile()),
                "clear the selected graphics cache, including interrupted writes");
        for (String name : caches)
            check(!Files.exists(files.resolve(name), LinkOption.NOFOLLOW_LINKS), "cache left " + name);
        for (String name : keep)
            check(Files.readString(files.resolve(name)).equals(name), "cache reset changed " + name);
        Files.createDirectory(tmp);
        check(!Installation.resetGraphics(files.toFile()) && Files.isDirectory(tmp), "never remove directories");
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 2) {
            check(Installation.app(args[0], args[1]), "standalone launcher APK");
        } else {
            Path root = Files.createTempDirectory(Path.of(args[0]).toAbsolutePath(), "installation");
            game(root);
            app(root);
            graphics(root);
        }
    }
}
