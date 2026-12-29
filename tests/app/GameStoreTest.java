package dev.okarina.app;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.FileTime;
import java.nio.file.attribute.PosixFilePermissions;

public final class GameStoreTest {
    public static void main(String[] args) throws IOException {
        Path root = Files.createTempDirectory(Path.of(args[0]), "game-store");
        GameStore store = new GameStore(root.toFile());
        Path live = root.resolve("game"), old = root.resolve("game.previous");
        Path next = store.staging.toPath();
        Files.createDirectory(next);
        Files.writeString(next.resolve("stamp"), "one");
        store.publish();
        Files.createDirectory(next);
        Files.writeString(next.resolve("romfs.bin.part"), "unfinished");
        try {
            store.publish();
            throw new AssertionError("an unfinished import replaced the live game");
        } catch (IOException expected) {
            if (!Files.readString(live.resolve("stamp")).equals("one")) throw expected;
        }
        Files.move(live, old);
        store.recover();
        if (!Files.readString(live.resolve("stamp")).equals("one"))
            throw new AssertionError("interrupted rename lost the live game");
        Files.delete(next.resolve("romfs.bin.part"));
        Files.writeString(next.resolve("stamp"), "two");
        store.publish();
        if (Files.exists(old) || !Files.readString(live.resolve("stamp")).equals("two"))
            throw new AssertionError("replacement did not finish");
        Files.createDirectory(old);
        Files.writeString(old.resolve("stamp"), "one");
        store.recover();
        if (Files.exists(old) || !Files.readString(live.resolve("stamp")).equals("two"))
            throw new AssertionError("cleanup after publication failed");

        Path card = Files.createDirectory(root.resolve("card"));
        Path runtime = Files.createDirectory(root.resolve("card-private"));
        GameStore sd = new GameStore(runtime.toFile(), card.toFile());
        Path staged = Files.createDirectory(sd.staging.toPath());
        Path first = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(first, "one");
        Files.writeString(staged.resolve("code.elf"), "private");
        Files.writeString(staged.resolve("stamp"), "one");
        sd.publish();
        Path data = runtime.resolve("game/romfs.bin");
        if (!Files.isSameFile(data, first) || !first.startsWith(card))
            throw new AssertionError("the installed data is not on the card");
        Files.createDirectory(staged);
        Path second = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(second, "incomplete");
        Files.move(runtime.resolve("game"), runtime.resolve("game.previous"));
        sd.recover();
        if (!Files.readString(data).equals("one")) throw new AssertionError("lost old card data");
        Files.writeString(sd.prepareData().toPath().resolve("romfs.bin"), "two");
        Files.writeString(staged.resolve("stamp"), "two");
        sd.publish();
        if (Files.exists(first) || !Files.isSameFile(data, second) || !Files.readString(data).equals("two"))
            throw new AssertionError("card replacement failed");
        if (!Files.readString(live.resolve("stamp")).equals("two"))
            throw new AssertionError("card installation changed internal game");

        Path rom = root.resolve("source.3ds");
        Files.writeString(rom, "original");
        GameStore.Original source = GameStore.Original.capture(rom.toFile());
        if (source == null || source.size() != 8 || !Files.readString(rom).equals("original"))
            throw new AssertionError("capturing the original must preserve it");
        Path replacement = Files.writeString(root.resolve("new.3ds"), "original");
        Files.setLastModifiedTime(replacement, Files.getLastModifiedTime(rom));
        Files.move(replacement, rom, java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        Files.createDirectory(staged);
        Path rejected = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(rejected, "staged");
        Files.writeString(staged.resolve("code.elf"), "pending");
        Files.writeString(staged.resolve("stamp"), "pending");
        if (sd.publish(source) || Files.exists(rejected) || Files.exists(staged.resolve("code.elf"))
                || Files.exists(staged.resolve("stamp")) || !Files.readString(data).equals("two"))
            throw new AssertionError("a replacement before publication changed the installed game");
        if (source.deleteIfUnchanged() || !Files.readString(rom).equals("original"))
            throw new AssertionError("removed another file with the same size and timestamp");
        source = GameStore.Original.capture(rom.toFile());
        FileTime stamp = Files.getLastModifiedTime(rom);
        Files.writeString(rom, "modified");
        Files.setLastModifiedTime(rom, stamp);
        if (source.deleteIfUnchanged() || !Files.readString(rom).equals("modified"))
            throw new AssertionError("removed an in-place edit with unchanged size and timestamp");
        source = GameStore.Original.capture(rom.toFile());
        // The installation check runs after the last block was hashed.
        // Force a distinct ctime even on a filesystem with coarse timestamps.
        Object change = Files.getAttribute(rom, "unix:ctime");
        if (source.deleteIfUnchanged(() -> {
            long deadline = System.nanoTime() + 2_000_000_000L;
            Files.writeString(rom, "newbytes");
            Files.setLastModifiedTime(rom, stamp);
            while (change.equals(Files.getAttribute(rom, "unix:ctime"))) {
                if (System.nanoTime() > deadline) throw new AssertionError("ctime did not advance");
                java.util.concurrent.locks.LockSupport.parkNanos(10_000_000L);
                Files.setLastModifiedTime(rom, stamp);
            }
            return true;
        }) || !Files.readString(rom).equals("newbytes"))
            throw new AssertionError("removed a ROM edited after its last block was read");
        source = GameStore.Original.capture(rom.toFile());
        Files.writeString(rom, "edited");
        if (source.deleteIfUnchanged() || !Files.exists(rom))
            throw new AssertionError("removed a modified ROM");
        Path link = Files.createSymbolicLink(root.resolve("alias.3ds"), rom);
        if (GameStore.Original.capture(link.toFile()) != null)
            throw new AssertionError("offered to delete a symbolic link");
        source = GameStore.Original.capture(rom.toFile());
        Thread.currentThread().interrupt();
        try {
            if (source.deleteIfUnchanged() || !Files.exists(rom))
                throw new AssertionError("removed a ROM after interruption");
        } finally {
            Thread.interrupted();
        }
        var permissions = Files.getPosixFilePermissions(rom);
        try {
            Files.setPosixFilePermissions(rom, PosixFilePermissions.fromString("---------"));
            // Root can still read a mode-000 file.
            if (!Files.isReadable(rom) && (source.deleteIfUnchanged() || !Files.exists(rom)
                    || GameStore.Original.capture(rom.toFile()) != null))
                throw new AssertionError("accepted an unreadable ROM");
        } finally {
            Files.setPosixFilePermissions(rom, permissions);
        }
        if (!source.deleteIfUnchanged() || Files.exists(rom) || source.deleteIfUnchanged()
                || !Files.readString(data).equals("two"))
            throw new AssertionError("expected only the selected source to be removed once");
    }
}
